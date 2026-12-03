/// @file
/// @brief What composition reads and rewrites of a document's values (CompositionValues.hpp).

#include "CompositionValues.hpp"

#include "affresco/format/NodeIds.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <format>

namespace affresco::format::composing {

namespace {

/// @brief Tells whether a character can be part of a name in an expression, so a match next to it is no whole name.
/// @param c The character.
/// @return true for a letter, a digit, '_' or '.'.
bool nameCharacter(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
}

/// @brief Replaces every whole `app.<name>` in a text, building the result in one pass.
/// @param text The text.
/// @param name The export's name ("editor.text").
/// @param expression What it stands for.
/// @param room How many bytes the replacements may still add, lowered by what they add.
/// @return The text, changed, or std::nullopt if the replacements would add more than `room`.
std::optional<std::string> replaceName(std::string text, const std::string& name, const std::string& expression,
                                       std::size_t& room) {
	const std::string target = "app." + name;
	const std::size_t added = expression.size() > target.size() ? expression.size() - target.size() : 0;
	std::string result;
	std::size_t copied = 0;
	for(std::size_t at = text.find(target); at != std::string::npos; at = text.find(target, at)) {
		const std::size_t end = at + target.size();
		if((at > 0 && nameCharacter(text[at - 1])) ||
		   (end < text.size() && nameCharacter(text[end]) && text[end] != '.') ||
		   (end < text.size() && text[end] == '.' && end + 1 < text.size() && !nameCharacter(text[end + 1]))) {
			at = end;
			continue;
		}
		if(added > room) return std::nullopt;
		room -= added;
		result.append(text, copied, at - copied).append(expression);
		copied = at = end;
	}
	if(copied == 0) return text;
	result.append(text, copied);
	return result;
}

/// @brief Tells whether a text can be written out as JSON: it is UTF-8 (json::dump() refuses it otherwise).
/// @param text The text.
/// @return true if it can.
bool writable(const std::string& text) {
	if(std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80U; })) return true;
	try {
		static_cast<void>(json(text).dump()); // the same check as writing the whole value out
		return true;
	} catch(const json::type_error&) {
		return false;
	}
}

/// @brief Tells whether every text of a value, its keys too, can be written out as JSON.
/// @param value The value.
/// @return true if they can.
bool textsWritable(const json& value) {
	if(value.is_string()) return writable(value.get_ref<const std::string&>());
	if(value.is_object()) {
		const auto items = value.items();
		return std::ranges::all_of(
		    items, [](const auto& member) { return writable(member.key()) && textsWritable(member.value()); });
	}
	return !value.is_array() || std::ranges::all_of(value, textsWritable);
}

/// @brief Tells whether a value holds only what JSON writes out and reads back as it is (no binary, nothing
/// discarded), so that sameWritten() compares it.
/// @param value The value.
/// @return true if it does.
bool comparable(const json& value) {
	if(value.is_binary() || value.is_discarded()) return false;
	return !value.is_structured() || std::ranges::all_of(value, comparable);
}

/// @brief A scalar as JSON reads it back once written out: a number that isn't finite is null, an integer that isn't
/// negative is unsigned.
/// @param value The scalar.
/// @return It so.
nlohmann::json readBack(const json& value) {
	if(value.is_number_float()) {
		const double number = value.get<double>();
		return std::isfinite(number) ? nlohmann::json(number) : nlohmann::json();
	}
	if(value.is_number_integer() && !value.is_number_unsigned() && value.get<std::int64_t>() >= 0)
		return nlohmann::json(static_cast<std::uint64_t>(value.get<std::int64_t>()));
	if(value.is_number_unsigned()) return nlohmann::json(value.get<std::uint64_t>());
	if(value.is_number_integer()) return nlohmann::json(value.get<std::int64_t>());
	if(value.is_string()) return nlohmann::json(value.get_ref<const std::string&>());
	if(value.is_boolean()) return nlohmann::json(value.get<bool>());
	return nlohmann::json();
}

bool sameWritten(const json& a, const json& b);

/// @brief Tells whether two objects have the same members, each sameWritten(), whatever their order.
/// @param a One.
/// @param b The other.
/// @return true if they have.
bool sameMembers(const json& a, const json& b) {
	if(a.size() != b.size()) return false;
	const auto members = a.items();
	return std::ranges::all_of(members, [&b](const auto& member) {
		const auto other = b.find(member.key());
		return other != b.end() && sameWritten(member.value(), *other);
	});
}

/// @brief Tells whether two arrays have the same items, each sameWritten(), in order.
/// @param a One.
/// @param b The other.
/// @return true if they have.
bool sameItems(const json& a, const json& b) {
	if(a.size() != b.size()) return false;
	for(std::size_t index = 0; index < a.size(); ++index)
		if(!sameWritten(a[index], b[index])) return false;
	return true;
}

/// @brief Tells whether two values, each written out as JSON and read back, are equal: what sameValue() tells,
/// without writing them out.
/// @param a One.
/// @param b The other.
/// @return true if they are.
bool sameWritten(const json& a, const json& b) {
	if(a.is_object() || b.is_object()) return a.is_object() && b.is_object() && sameMembers(a, b);
	if(a.is_array() || b.is_array()) return a.is_array() && b.is_array() && sameItems(a, b);
	return readBack(a) == readBack(b);
}

} // namespace

std::string pointerKey(std::string_view key) {
	std::string text;
	for(const char c : key) text += c == '~' ? "~0" : c == '/' ? "~1" : std::string(1, c);
	return text;
}

std::optional<std::string> soleExpression(const std::string& value) {
	const auto first = value.find_first_not_of(" \t\n");
	const auto last = value.find_last_not_of(" \t\n");
	if(first == std::string::npos || value.compare(first, 2, "{{") != 0 || last < first + 3 ||
	   value.compare(last - 1, 2, "}}") != 0)
		return std::nullopt;
	std::string inner = value.substr(first + 2, last - 1 - (first + 2));
	if(inner.contains("{{") || inner.contains("}}")) return std::nullopt;
	return inner;
}

bool replaceExports(json& value, const std::vector<std::pair<std::string, std::string>>& exports, std::size_t& room,
                    int depth) {
	if(depth > maxNesting) return true;
	if(value.is_structured()) {
		for(auto& item : value)
			if(!replaceExports(item, exports, room, depth + 1)) return false;
		return true;
	}
	if(!value.is_string() || !value.get_ref<const std::string&>().contains("app.")) return true;
	std::optional<std::string> text = value.get<std::string>();
	const bool expression = text->contains("{{");
	for(const auto& [name, replacement] : exports) {
		text = replaceName(std::move(*text), name, expression ? "(" + replacement + ")" : replacement, room);
		if(!text) return false;
	}
	value = std::move(*text);
	return true;
}

void resolveImports(json& value, const std::map<std::string, std::string, std::less<>>& aliases, int depth) {
	if(depth > maxNesting || !value.is_structured()) return;
	if(value.is_object())
		if(const auto use = value.find("use"); use != value.end() && use->is_string()) {
			const std::string& name = use->get_ref<const std::string&>();
			if(const auto dot = name.find('.'); dot != std::string::npos)
				if(const auto alias = aliases.find(std::string_view(name).substr(0, dot)); alias != aliases.end())
					*use = alias->second + name.substr(dot);
		}
	for(auto& item : value) resolveImports(item, aliases, depth + 1);
}

void idsIn(const json& node, std::vector<std::string>& ids, int depth) {
	if(depth > maxNesting || !node.is_object()) return;
	if(const auto id = node.find("id"); id != node.end() && id->is_string()) ids.push_back(id->get<std::string>());
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(const auto& child : *children) idsIn(child, ids, depth + 1);
}

void pointsIn(const json& node, const std::string& pointer, std::map<std::string, std::string, std::less<>>& points,
              std::vector<std::string>& problems, int depth) {
	if(depth > maxNesting || !node.is_object()) return;
	if(const auto point = node.find("point");
	   point != node.end() && point->is_string() && !points.emplace(point->get<std::string>(), pointer).second)
		problems.push_back(std::format("{}.point: the contribution point '{}' is declared twice", placeOf(pointer),
		                               point->get<std::string>()));
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(std::size_t index = 0; index < children->size(); ++index)
			pointsIn((*children)[index], std::format("{}/children/{}", pointer, index), points, problems, depth + 1);
}

void dropPoints(json& node, int depth) {
	if(depth > maxNesting || !node.is_object()) return;
	node.erase("point");
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(auto& child : *children) dropPoints(child, depth + 1);
}

std::optional<std::string> keyStartingWith(const json& object, const std::string& prefix) {
	if(!object.is_object()) return std::nullopt;
	for(const auto& [key, value] : object.items())
		if(key.starts_with(prefix)) return key;
	return std::nullopt;
}

bool sameValue(const json& a, const json& b) {
	// What a text gives, written out and read back, compared by sameWritten(): neither is written out
	if(!textsWritable(a)) static_cast<void>(a.dump()); // throws the error writing it out gives
	if(!textsWritable(b)) static_cast<void>(b.dump());
	if(!comparable(a) || !comparable(b)) return nlohmann::json::parse(a.dump()) == nlohmann::json::parse(b.dump());
	return sameWritten(a, b);
}

const BuiltFeature& cachedBuild(const std::string& feature, const json& provides) {
	struct Built {
		std::string feature; ///< The feature.
		json program;        ///< Its program.
		BuiltFeature built;  ///< What it built.
	};
	constexpr std::size_t kept = 16;
	thread_local std::deque<Built> cache;
	const json& program = provides.at("program");
	for(const Built& entry : cache)
		if(entry.feature == feature && entry.program == program) return entry.built;
	if(cache.size() == kept) cache.pop_front();
	cache.push_back({feature, program, builtFeature(feature, provides)});
	return cache.back().built;
}

} // namespace affresco::format::composing
