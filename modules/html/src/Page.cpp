/// @file
/// html: what changed between two pages, applying it, and writing it for the applier.

#include "affresco/html/Page.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::html {

namespace {

using json = nlohmann::json; ///< What is written.

/// The changes found so far: removals apart, as they go first.
struct Changes {
	std::vector<Patch> removals; ///< Elements that are gone.
	std::vector<Patch> others;   ///< The rest, in order.
};

/// Adds the patches that turn some values into others.
/// @tparam Key Attribute or Style.
/// @param id The element.
/// @param before The values it has.
/// @param after The values it gets.
/// @param make Makes a patch of a key, without its value.
/// @param patches Where they go.
template <typename Key, typename Make>
void compareValues(std::uint64_t id, const Values<Key>& before, const Values<Key>& after, const Make& make,
                   std::vector<Patch>& patches) {
	if(before == after) return;
	const auto add = [&](Key key, const std::string* value) {
		Patch patch = make(key);
		patch.id = id;
		patch.gone = value == nullptr;
		if(value) patch.value = *value;
		patches.push_back(std::move(patch));
	};
	for(const auto& [key, value] : before.entries())
		if(!after.find(key)) add(key, nullptr);
	for(const auto& [key, value] : after.entries())
		if(const std::string* had = before.find(key); !had || *had != value) add(key, &value);
}

/// The places, in a list of numbers, of a longest run that only grows: the children that needn't move.
/// @param numbers The numbers, all different; those equal to @p none are left out.
/// @param none What a number that isn't one is.
/// @return For each place, whether it is in the run.
std::vector<bool> longestGrowing(const std::vector<std::size_t>& numbers, std::size_t none) {
	std::vector<std::size_t> tails; // tails[n]: the place where the best run of n + 1 numbers ends
	std::vector<std::size_t> previous(numbers.size(), none);
	for(std::size_t i = 0; i < numbers.size(); ++i) {
		if(numbers[i] == none) continue;
		const auto at =
		    std::ranges::lower_bound(tails, numbers[i], {}, [&](std::size_t place) { return numbers[place]; });
		if(at != tails.begin()) previous[i] = *std::prev(at);
		if(at == tails.end()) tails.push_back(i);
		else *at = i;
	}
	std::vector<bool> kept(numbers.size(), false);
	for(std::size_t i = tails.empty() ? none : tails.back(); i != none; i = previous[i]) kept[i] = true;
	return kept;
}

/// Adds the patches that turn an element into another of the same id and tag.
/// @param before The element.
/// @param after The element wanted.
/// @param changes Where they go.
void compare(const Element& before, const Element& after, Changes& changes); // NOLINT(misc-no-recursion): the tree

/// Where each child wanted was.
/// @param had The children there were.
/// @param wanted The children wanted.
/// @param none What stands for one that is new, or of another tag.
/// @return Their places among those there were.
std::vector<std::size_t> placesBefore(const std::vector<Element>& had, const std::vector<Element>& wanted,
                                      std::size_t none) {
	std::unordered_map<std::uint64_t, std::size_t> places;
	for(std::size_t i = 0; i < had.size(); ++i) places.emplace(had[i].id, i);
	std::vector<std::size_t> from(wanted.size(), none);
	for(std::size_t i = 0; i < wanted.size(); ++i)
		if(const auto at = places.find(wanted[i].id); at != places.end() && had[at->second].tag == wanted[i].tag)
			from[i] = at->second;
	return from;
}

/// Adds the patches that turn an element's children into another's.
/// @param before The element.
/// @param after The element wanted.
/// @param changes Where they go.
void compareChildren(const Element& before, const Element& after, Changes& changes) { // NOLINT(misc-no-recursion)
	constexpr std::size_t none = static_cast<std::size_t>(-1);
	const std::vector<Element>& had = before.children;
	const std::vector<Element>& wanted = after.children;
	// Most changes keep the children they had, in their order: then there is nothing to look up
	const bool same = std::ranges::equal(
	    had, wanted, [](const Element& a, const Element& b) { return a.id == b.id && a.tag == b.tag; });
	if(same) {
		for(std::size_t i = 0; i < had.size(); ++i) compare(had[i], wanted[i], changes);
		return;
	}
	const std::vector<std::size_t> from = placesBefore(had, wanted, none);
	std::vector<bool> stays(had.size(), false);
	for(const std::size_t at : from)
		if(at != none) stays[at] = true;
	for(std::size_t i = 0; i < had.size(); ++i)
		if(!stays[i]) changes.removals.push_back({.kind = Patch::Kind::Remove, .id = had[i].id});
	const std::vector<bool> still = longestGrowing(from, none);
	std::uint64_t before_ = 0; // from the last to the first, so what each goes before is already in place
	for(std::size_t i = wanted.size(); i-- > 0;) {
		Patch patch{.kind = Patch::Kind::Move, .id = wanted[i].id, .parent = after.id, .before = before_};
		before_ = wanted[i].id;
		if(from[i] == none) {
			patch.kind = Patch::Kind::Add;
			patch.element = wanted[i];
			changes.others.push_back(std::move(patch));
			continue;
		}
		if(!still[i]) changes.others.push_back(std::move(patch));
		compare(had[from[i]], wanted[i], changes);
	}
}

void compare(const Element& before, const Element& after, Changes& changes) { // NOLINT(misc-no-recursion): the tree
	compareValues(
	    after.id, before.attributes, after.attributes,
	    [](Attribute key) { return Patch{.kind = Patch::Kind::Attribute, .attribute = key}; }, changes.others);
	compareValues(
	    after.id, before.styles, after.styles,
	    [](Style key) { return Patch{.kind = Patch::Kind::Style, .style = key}; }, changes.others);
	// An element has a text or children: the text goes before the children come
	if(before.text != after.text)
		changes.others.push_back({.kind = Patch::Kind::Text, .id = after.id, .value = after.text});
	compareChildren(before, after, changes);
}

/// Finds an element's parent and its place in it.
/// @param within Where to look.
/// @param id The element's id.
/// @return The parent and the place; nullptr if it isn't there.
std::pair<Element*, std::size_t> find(Element& within, std::uint64_t id) { // NOLINT(misc-no-recursion): the tree
	for(std::size_t i = 0; i < within.children.size(); ++i) {
		if(within.children[i].id == id) return {&within, i};
		if(const auto found = find(within.children[i], id); found.first) return found;
	}
	return {nullptr, 0};
}

/// The element with an id.
/// @param page The page.
/// @param id The id.
/// @return It.
/// @throws std::invalid_argument If there is none.
Element& elementOf(Page& page, std::uint64_t id) {
	if(page.root.id == id) return page.root;
	const auto [parent, place] = find(page.root, id);
	if(!parent) throw std::invalid_argument("no element " + std::to_string(id));
	return parent->children[place];
}

/// Takes an element out of its parent.
/// @param page The page.
/// @param id The element's id.
/// @return It.
/// @throws std::invalid_argument If there is none.
Element take(Page& page, std::uint64_t id) {
	const auto [parent, place] = find(page.root, id);
	if(!parent) throw std::invalid_argument("no element " + std::to_string(id));
	Element taken = std::move(parent->children[place]);
	parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(place));
	return taken;
}

/// Puts an element in a parent.
/// @param page The page.
/// @param patch Where: its parent and what it goes before.
/// @param element The element.
/// @throws std::invalid_argument If the parent, or what it goes before, isn't there.
void put(Page& page, const Patch& patch, Element element) {
	std::vector<Element>& children = elementOf(page, patch.parent).children;
	const auto before = patch.before == 0 ? children.end() : std::ranges::find(children, patch.before, &Element::id);
	if(patch.before != 0 && before == children.end())
		throw std::invalid_argument("no element " + std::to_string(patch.before));
	children.insert(before, std::move(element));
}

/// Changes one of an element's values.
/// @param values The values.
/// @param key The key.
/// @param patch The change.
template <typename Key> void change(Values<Key>& values, Key key, const Patch& patch) {
	if(patch.gone) values.erase(key);
	else values.set(key, patch.value);
}

/// Values as a JSON object, by name.
/// @param values The values.
/// @return The object.
template <typename Key> json named(const Values<Key>& values) {
	json out = json::object();
	for(const auto& [key, value] : values.entries()) out.emplace(std::string(name(key)), value);
	return out;
}

/// JSON as a text. One in it that isn't UTF-8 becomes U+FFFD, never an error.
/// @param value The JSON.
/// @return The text.
std::string written(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

/// An element as JSON: its id, its tag, its attributes, its styles, and its text or its children.
/// @param element The element.
/// @return The array.
json encoded(const Element& element) { // NOLINT(misc-no-recursion): the tree
	json content = element.text;
	if(!element.children.empty()) {
		content = json::array();
		for(const Element& child : element.children) content.push_back(encoded(child));
	}
	json out = json::array();
	out.push_back(element.id);
	out.push_back(std::string(name(element.tag)));
	out.push_back(named(element.attributes));
	out.push_back(named(element.styles));
	out.push_back(std::move(content));
	return out;
}

/// A change as JSON (encode()).
/// @param patch The change.
/// @return The array.
json encoded(const Patch& patch) {
	json out = json::array();
	const auto add = [&out](auto&&... values) { (out.push_back(std::forward<decltype(values)>(values)), ...); };
	const json value = patch.gone ? json(nullptr) : json(patch.value);
	switch(patch.kind) {
	case Patch::Kind::Remove:
		add("remove", patch.id);
		break;
	case Patch::Kind::Add:
		add("add", patch.parent, patch.before, encoded(patch.element));
		break;
	case Patch::Kind::Move:
		add("move", patch.parent, patch.id, patch.before);
		break;
	case Patch::Kind::Text:
		add("text", patch.id, patch.value);
		break;
	case Patch::Kind::Attribute:
		add("attribute", patch.id, std::string(name(patch.attribute)), value);
		break;
	case Patch::Kind::Style:
		add("style", patch.id, std::string(name(patch.style)), value);
		break;
	case Patch::Kind::Focus:
		add("focus", patch.id);
		break;
	}
	return out;
}

} // namespace

std::vector<Patch> difference(const Page& before, const Page& after) {
	Changes changes;
	compare(before.root, after.root, changes);
	std::vector<Patch> patches = std::move(changes.removals);
	std::ranges::move(changes.others, std::back_inserter(patches));
	if(before.focus != after.focus) patches.push_back({.kind = Patch::Kind::Focus, .id = after.focus});
	return patches;
}

void apply(Page& page, const std::vector<Patch>& patches) {
	for(const Patch& patch : patches) {
		switch(patch.kind) {
		case Patch::Kind::Remove:
			take(page, patch.id);
			break;
		case Patch::Kind::Add:
			if(find(page.root, patch.id).first)
				throw std::invalid_argument("element " + std::to_string(patch.id) + " is there already");
			put(page, patch, patch.element);
			break;
		case Patch::Kind::Move:
			put(page, patch, take(page, patch.id));
			break;
		case Patch::Kind::Text:
			elementOf(page, patch.id).text = patch.value;
			break;
		case Patch::Kind::Attribute:
			change(elementOf(page, patch.id).attributes, patch.attribute, patch);
			break;
		case Patch::Kind::Style:
			change(elementOf(page, patch.id).styles, patch.style, patch);
			break;
		case Patch::Kind::Focus:
			page.focus = patch.id;
			break;
		}
	}
}

std::string encode(const std::vector<Patch>& patches) {
	json out = json::array();
	for(const Patch& patch : patches) out.push_back(encoded(patch));
	return written(out);
}

std::string encode(const Element& element) { return written(encoded(element)); }

bool isWebAddress(std::string_view address) {
	constexpr std::size_t longest = 2048;
	if(address.size() > longest) return false;
	const std::size_t scheme = address.starts_with("https://") ? 8 : address.starts_with("http://") ? 7 : 0;
	if(scheme == 0) return false;
	const auto plain = [](char c) { return static_cast<unsigned char>(c) > 0x20 && c != 0x7F && c != '\\'; };
	if(!std::ranges::all_of(address, plain)) return false;
	const std::string_view host = address.substr(scheme, address.find_first_of("/?#", scheme) - scheme);
	return !host.empty() && !host.starts_with(':') && !host.contains('@');
}

} // namespace affresco::html
