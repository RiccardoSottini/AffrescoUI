/// @file
/// @brief format::patchUnder: json::diff's patch, walked only down to the places that changed.

#include "RunPatch.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

using Keys = std::vector<std::string>; ///< A place's keys, unescaped.

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the counter itself
std::atomic<std::size_t> givenUnder{0}; ///< See testing::patchesUnder().

/// @brief What a place is.
enum class PlaceKind {
	State, ///< A place of the state.
	Other, ///< A place that isn't of the state ("/~v/...", "/~g/..."): no JSON Pointer of the state starts so.
	Bad    ///< One that can't be read: the whole state, or a pointer that isn't one.
};

/// @brief A key of a JSON Pointer, unescaped ("~1" is "/", "~0" is "~").
/// @param raw The key as the pointer holds it.
/// @return It, or std::nullopt if a "~" in it is followed by neither "0" nor "1".
std::optional<std::string> unescaped(std::string_view raw) {
	std::string key;
	key.reserve(raw.size());
	for(std::size_t i = 0; i < raw.size(); ++i) {
		if(raw[i] != '~') {
			key += raw[i];
			continue;
		}
		if(i + 1 == raw.size() || (raw[i + 1] != '0' && raw[i + 1] != '1')) return std::nullopt;
		key += raw[++i] == '0' ? '~' : '/';
	}
	return key;
}

/// @brief Splits a JSON Pointer into its keys, unescaped ("~1" is "/", "~0" is "~").
/// @param pointer The pointer.
/// @param keys Where its keys go.
/// @return What the place is; its keys are given only for a place of the state.
PlaceKind keysOf(std::string_view pointer, Keys& keys) {
	if(pointer.empty() || pointer.front() != '/') return PlaceKind::Bad;
	if(pointer.size() > 2 && pointer[1] == '~' && pointer[2] != '0' && pointer[2] != '1') return PlaceKind::Other;
	std::size_t at = 1;
	for(;;) {
		const std::size_t end = pointer.find('/', at);
		const std::string_view raw = pointer.substr(at, end == std::string_view::npos ? end : end - at);
		std::optional<std::string> key = unescaped(raw);
		if(!key) return PlaceKind::Bad;
		keys.push_back(*std::move(key));
		if(end == std::string_view::npos) return PlaceKind::State;
		at = end + 1;
	}
}

/// @brief Adds a key to a JSON Pointer, escaped as json::diff escapes it.
/// @param path The pointer.
/// @param key The key.
void appendKey(std::string& path, std::string_view key) {
	path += '/';
	for(const char c : key) {
		if(c == '~') path += "~0";
		else if(c == '/') path += "~1";
		else path += c;
	}
}

/// @brief An array index written as json::diff writes one: digits, no leading zero.
/// @param key The key.
/// @param size The array's size.
/// @return The index, or std::nullopt if the key isn't one below the size.
std::optional<std::size_t> indexOf(std::string_view key, std::size_t size) {
	if(key.empty() || key.size() > 18 || (key.size() > 1 && key.front() == '0')) return std::nullopt;
	std::size_t index = 0;
	for(const char c : key) {
		if(c < '0' || c > '9') return std::nullopt;
		index = index * 10U + static_cast<std::size_t>(c - '0');
	}
	return index < size ? std::optional<std::size_t>(index) : std::nullopt;
}

/// @brief Walks two values down to the places marked, adding json::diff's operations there, in json::diff's order.
class Walk {
public:
	/// @brief Starts a walk.
	/// @param marks The places' keys; outlive this object.
	explicit Walk(const std::vector<Keys>& marks) : marks_(marks) {}

	/// @brief Walks a value.
	/// @param before It before.
	/// @param after It after.
	/// @param depth How many keys down it is.
	/// @param under The marks at or below it, by index in marks.
	/// @return false if something outside the marks differs.
	bool walk(const json& before, const json& after, std::size_t depth, const std::vector<std::size_t>& under) {
		if(std::ranges::any_of(under, [&](std::size_t mark) { return marks_[mark].size() == depth; })) {
			json found = json::diff(before, after, path_);
			for(json& operation : found) patch_.push_back(std::move(operation));
			return true;
		}
		if(before.type() != after.type()) return false; // it changed above the places marked
		Groups groups;
		for(const std::size_t mark : under) groups[marks_[mark][depth]].marks.push_back(mark);
		if(before.is_object()) return walkObject(before, after, depth, groups);
		if(before.is_array()) return walkArray(before, after, depth, groups);
		return before == after; // a place inside a value that has no keys: it changed only if the value did
	}

	/// @brief The patch walked so far.
	/// @return It.
	[[nodiscard]] json take() noexcept { return std::move(patch_); }

private:
	/// @brief The marks below a value under one of its keys.
	struct Group {
		std::vector<std::size_t> marks; ///< The marks, by index in marks_.
		bool had = false;               ///< Whether the value had the key before.
	};
	using Groups = std::map<std::string_view, Group>; ///< The marks below a value, by key.

	/// @brief Walks the keys of an object marked as json::diff does: those it had first, in its order before, then
	/// those it gains, in its order after; keys not marked are passed over.
	/// @param before It before.
	/// @param after It after.
	/// @param depth How many keys down it is.
	/// @param groups The marks below it, by key.
	/// @return false if something outside the marks differs.
	bool walkObject(const json& before, const json& after, std::size_t depth, Groups& groups) {
		const std::size_t length = path_.size();
		std::size_t left = groups.size();
		for(auto had = before.begin(); had != before.end() && left > 0; ++had) {
			const auto group = groups.find(had.key());
			if(group == groups.end()) continue;
			group->second.had = true;
			--left;
			appendKey(path_, had.key());
			bool known = true;
			if(const auto has = after.find(had.key()); has != after.end())
				known = walk(*had, *has, depth + 1, group->second.marks);
			else patch_.push_back({{"op", "remove"}, {"path", path_}});
			path_.resize(length);
			if(!known) return false;
		}
		for(auto has = after.begin(); has != after.end() && left > 0; ++has) {
			const auto group = groups.find(has.key());
			if(group == groups.end() || group->second.had) continue;
			--left;
			appendKey(path_, has.key());
			patch_.push_back({{"op", "add"}, {"path", path_}, {"value", *has}});
			path_.resize(length);
		}
		return true;
	}

	/// @brief Walks the items of a list marked, by index; a list whose length changed was marked itself, or something
	/// outside the marks changed.
	/// @param before It before.
	/// @param after It after.
	/// @param depth How many keys down it is.
	/// @param groups The marks below it, by key.
	/// @return false if something outside the marks differs, or a key isn't an index of it.
	bool walkArray(const json& before, const json& after, std::size_t depth, const Groups& groups) {
		if(before.size() != after.size()) return false;
		std::vector<std::pair<std::size_t, const std::vector<std::size_t>*>> items;
		items.reserve(groups.size());
		for(const auto& [key, group] : groups) {
			const std::optional<std::size_t> index = indexOf(key, before.size());
			if(!index) return false;
			items.emplace_back(*index, &group.marks);
		}
		std::ranges::sort(items, {}, &std::pair<std::size_t, const std::vector<std::size_t>*>::first);
		const std::size_t length = path_.size();
		return std::ranges::all_of(items, [&](const auto& item) {
			path_ += '/';
			path_ += std::to_string(item.first);
			const bool known = walk(before[item.first], after[item.first], depth + 1, *item.second);
			path_.resize(length);
			return known;
		});
	}

	const std::vector<Keys>& marks_; ///< The places' keys.
	std::string path_;               ///< The pointer of the value walked.
	json patch_ = json::array();     ///< The operations found.
};

} // namespace

std::optional<json> patchUnder(const json& before, const json& after, std::span<const std::string> places) {
	std::vector<Keys> marks;
	marks.reserve(places.size());
	for(const std::string& place : places) {
		Keys keys;
		const PlaceKind kind = keysOf(place, keys);
		if(kind == PlaceKind::Bad) return std::nullopt;
		if(kind == PlaceKind::State) marks.push_back(std::move(keys));
	}
	std::vector<std::size_t> all(marks.size());
	for(std::size_t mark = 0; mark < marks.size(); ++mark) all[mark] = mark;
	Walk walk(marks);
	if(!walk.walk(before, after, 0, all)) return std::nullopt;
	givenUnder.fetch_add(1, std::memory_order_relaxed);
	return walk.take();
}

std::size_t testing::patchesUnder() noexcept { return givenUnder.load(std::memory_order_relaxed); }

} // namespace affresco::format
