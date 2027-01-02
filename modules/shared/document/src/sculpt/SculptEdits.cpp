/// @file
/// The edits of Sculpt gestures (SculptEdits.hpp): finding each part where it is written, and the JSON document's half,
/// compact RFC 6902 operations on its nodes. A program's half is SculptProgram.cpp.

#include "SculptEdits.hpp"

#include "Composition.hpp"
#include "SculptProgram.hpp"

#include <affresco/document/NodeIds.hpp>
#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::string_view programPrefix = "/program/"; ///< How a definition's address starts.

/// A plan that does nothing, and says why.
/// @param why The reason, a sentence for the person.
/// @return The plan.
SculptPlan refusal(std::string why) { return {.step = SculptStep::Refuse, .text = std::move(why)}; }

/// A plan that asks the assistant.
/// @param request The gesture in a sentence.
/// @param parts The addresses it is about.
/// @return The plan.
SculptPlan request(std::string request, std::vector<std::string> parts) {
	return {.step = SculptStep::Ask, .text = std::move(request), .parts = std::move(parts)};
}

/// Whether a text is a non-empty run of decimal digits.
/// @param text The text.
/// @return true if so.
bool digitsOnly(std::string_view text) {
	return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

/// The node a JSON Pointer names, if it is an object.
/// @param document The document.
/// @param pointer The pointer.
/// @return It, or nullptr if the pointer is malformed or names no object.
const json* objectAt(const json& document, const std::string& pointer) {
	try {
		const json::json_pointer at{pointer};
		if(!document.contains(at)) return nullptr;
		const json& node = document.at(at);
		return node.is_object() ? &node : nullptr;
	} catch(const json::exception&) {
		return nullptr;
	}
}

/// What a part is called in a message: its id, else its type.
/// @param node The part's node.
/// @return The name.
std::string nameOf(const json& node) {
	const std::string id = node.value("id", std::string());
	return id.empty() ? node.value("type", std::string("part")) : id;
}

/// The plan that ends a gesture, returned where a part was looked for (Found).
struct Ended {
	SculptPlan plan; ///< The refusal or the request.
};

/// Ends a gesture with a plan, where a Found is returned.
/// @param plan The refusal or the request.
/// @return It, for a Found.
Ended ended(SculptPlan plan) { return Ended{std::move(plan)}; }

/// What was looked for, or the plan that ends the gesture instead. It does what std::expected would, which clang 18
/// can't build with libstdc++.
template <class T> class Found {
public:
	/// What was found.
	/// @param value It.
	Found(T value) : value_(std::move(value)) {} // NOLINT(*-explicit-constructor): returned as the value itself
	/// The plan that ends the gesture.
	/// @param ended It.
	Found(Ended ended) : value_(std::move(ended.plan)) {} // NOLINT(*-explicit-constructor): as std::unexpected
	/// Whether it was found.
	explicit operator bool() const noexcept { return std::holds_alternative<T>(value_); }
	/// What was found (only when it was).
	/// @return It.
	T& operator*() { return std::get<T>(value_); }
	/// What was found (only when it was).
	/// @return It.
	const T& operator*() const { return std::get<T>(value_); }
	/// What was found's members (only when it was).
	/// @return It.
	const T* operator->() const { return &std::get<T>(value_); }
	/// The plan that ends the gesture (only when nothing was found).
	/// @return It.
	SculptPlan& error() { return std::get<SculptPlan>(value_); }
	/// The plan that ends the gesture (only when nothing was found).
	/// @return It.
	const SculptPlan& error() const { return std::get<SculptPlan>(value_); }

private:
	std::variant<T, SculptPlan> value_; ///< What was found, or the plan.
};

/// A part's place in the built document, when it is written where an edit can reach it; else the refusal or the
/// request that ends the gesture.
using Located = Found<Part>;

/// What a gesture does to the part it finds (locate()).
enum class Reach : std::uint8_t {
	Place, ///< Moves or tucks it among its siblings: it must be one of a parent's children, and not a repeat's.
	Key    ///< Sets a key of its own (a style's): any node, a repeat's included.
};

/// Why "#id" can't name one part of a JSON document: the id is written on another node the screen shows with the one
/// found, and the gesture may be on that other one. A program writes the nodes of a view used twice from one text, so
/// its repeated ids are one part (SculptProgram.cpp edits that text).
/// @param documents The document.
/// @param id The id, without '#'.
/// @param pointer The node "#id" finds (nodePointer()).
/// @return The refusal's reason, or std::nullopt when the id names one node.
std::optional<std::string> writtenTwice(const SculptDocuments& documents, std::string_view id,
                                        const std::string& pointer) {
	if(documents.source->contains("program")) return std::nullopt;
	for(const DuplicateId& duplicate : duplicateIds(*documents.built))
		if(duplicate.id == id && std::ranges::find(duplicate.pointers, pointer) != duplicate.pointers.end())
			return "The id " + duplicate.id + " is written on " + std::to_string(duplicate.pointers.size()) +
			       " parts: give each its own id, then sculpt it.";
	return std::nullopt;
}

/// Finds a part's node, its parent's children and, in a program, the form that writes it.
/// @param documents The document.
/// @param address "#id" or a JSON Pointer to a node.
/// @param gesture The gesture, for a request ("move this part to place 2").
/// @param reach What the gesture does to it: Reach::Key needs no siblings, and edits a repeat's node as written.
/// @return The part (with no siblings for Reach::Key off a parent's children), or the plan that ends the gesture.
Located locate(const SculptDocuments& documents, std::string_view address, const std::string& gesture,
               Reach reach = Reach::Place) {
	const std::string at(address);
	if(at.empty() || at.size() > maxSculptAddress) return ended(refusal("The gesture names no part."));
	if(at.starts_with(programPrefix))
		return ended(refusal("The gesture names a definition, not a part: name the part by its id."));
	std::string pointer = at;
	if(at.starts_with('#')) {
		std::optional<std::string> found = nodePointer(*documents.built, std::string_view(at).substr(1));
		if(!found)
			return ended(request(gesture + " (" + at + ", built by the app, not written in the document)", {at}));
		if(std::optional<std::string> twice = writtenTwice(documents, std::string_view(at).substr(1), *found))
			return ended(refusal(std::move(*twice)));
		pointer = std::move(*found);
	}
	const json* node = objectAt(*documents.built, pointer);
	if(!node) return ended(refusal("No part is written at " + at + "."));
	Part part{.address = at, .pointer = pointer, .node = node};
	const std::size_t slash = pointer.rfind('/');
	const std::string parent = pointer.substr(0, slash);
	if(digitsOnly(std::string_view(pointer).substr(slash + 1)) && parent.ends_with("/children")) {
		part.siblings = &documents.built->at(json::json_pointer(parent));
		part.index = std::stoull(pointer.substr(slash + 1));
	} else if(reach == Reach::Place) {
		return ended(
		    refusal("The part " + nameOf(*node) + " isn't among the children of a row, a column, a grid or a stack."));
	}
	if(reach == Reach::Place && node->contains("repeat"))
		return ended(request(gesture + " (" + at + ", whose items a repeat makes from a list)", {at}));
	if(documents.source->contains("program")) {
		if(const std::optional<std::string> notLiteral = findForm(*documents.source, part); notLiteral.has_value())
			return ended(request(gesture + " (" + at + ", " + *notLiteral + ")", {at}));
	}
	return part;
}

/// What a person calls a part's parent: its type, as they see it ("row").
/// @param documents The document.
/// @param part The part.
/// @return The parent's type, or "parent".
std::string parentKind(const SculptDocuments& documents, const Part& part) {
	const std::string children = part.pointer.substr(0, part.pointer.rfind('/'));
	const json* parent = objectAt(*documents.built, children.substr(0, children.rfind('/')));
	return parent ? parent->value("type", std::string("parent")) : std::string("parent");
}

/// The JSON operations that tuck or bring back one part, if it changes.
/// @param part The part.
/// @param tucked Whether to tuck it.
/// @return The operation, or nullptr if the part is already so.
json tuckOperation(const Part& part, bool tucked) {
	const auto written = part.node->find("tucked");
	const bool now = written != part.node->end() && written->is_boolean() && written->get<bool>();
	if(tucked) return now ? json() : json{{"op", "add"}, {"path", part.pointer + "/tucked"}, {"value", true}};
	return written == part.node->end() ? json() : json{{"op", "remove"}, {"path", part.pointer + "/tucked"}};
}

/// The parts a tuck names, each once, in the order given.
/// @param documents The document.
/// @param addresses The addresses.
/// @param gesture The gesture's request, for a part that isn't literal.
/// @return The parts, or the plan that ends the gesture.
Found<std::vector<Part>> tuckParts(const SculptDocuments& documents, std::span<const std::string> addresses,
                                   const std::string& gesture) {
	std::vector<Part> parts;
	for(const std::string& address : addresses) {
		Located located = locate(documents, address, gesture);
		if(!located) return ended(std::move(located.error()));
		if(std::ranges::none_of(parts, [&](const Part& seen) { return seen.pointer == located->pointer; }))
			parts.push_back(std::move(*located));
	}
	return parts;
}

/// A tuck's request for the assistant, when a part isn't written literally.
/// @param count How many parts it names.
/// @param tucked Whether it tucks them, or brings them back.
/// @return The request.
std::string_view tuckRequest(std::size_t count, bool tucked) {
	if(count == 1)
		return tucked ? "Tuck this part away into its parent's More drawer"
		              : "Bring this part back from its parent's More drawer";
	return tucked ? "Tuck these parts away into their parents' More drawers"
	              : "Bring these parts back from their parents' More drawers";
}

/// The node an address names in the document as built: "#id" or a JSON Pointer.
/// @param built The document as built.
/// @param address The address.
/// @return Its pointer, or std::nullopt if it names no object.
std::optional<std::string> pointerOf(const json& built, std::string_view address) {
	if(address.empty() || address.size() > maxSculptAddress || address.starts_with(programPrefix)) return std::nullopt;
	std::string pointer(address);
	if(address.starts_with('#')) {
		std::optional<std::string> found = nodePointer(built, address.substr(1));
		if(!found) return std::nullopt;
		pointer = std::move(*found);
	}
	return objectAt(built, pointer) ? std::optional<std::string>(std::move(pointer)) : std::nullopt;
}

/// The pointer to a part's parent's children: "/root/children/2" gives "/root/children".
/// @param part The part, among its siblings.
/// @return The pointer.
std::string childrenOf(const Part& part) { return part.pointer.substr(0, part.pointer.rfind('/')); }

/// The pointer to a part's parent node.
/// @param part The part, among its siblings.
/// @return The pointer.
std::string parentOf(const Part& part) {
	const std::string children = childrenOf(part);
	return children.substr(0, children.rfind('/'));
}

/// Whether one pointer is another or inside it.
/// @param pointer The pointer.
/// @param outer The other.
/// @return true if so.
bool within(std::string_view pointer, std::string_view outer) {
	return pointer == outer ||
	       (pointer.starts_with(outer) && pointer.size() > outer.size() && pointer[outer.size()] == '/');
}

/// Where a node goes after a part is taken from its siblings: a later sibling, or a node inside one, is a place
/// earlier (RFC 6902 reads a `move`'s path once its `from` is removed).
/// @param pointer The node's pointer before.
/// @param part The part taken.
/// @return Its pointer after.
std::string afterTaking(const std::string& pointer, const Part& part) {
	const std::string children = childrenOf(part) + "/";
	if(!pointer.starts_with(children)) return pointer;
	const std::size_t end = std::min(pointer.find('/', children.size()), pointer.size());
	const std::string index = pointer.substr(children.size(), end - children.size());
	if(!digitsOnly(index) || std::stoull(index) <= part.index) return pointer;
	return children + std::to_string(std::stoull(index) - 1U) + pointer.substr(end);
}

/// Whether a node comes after another in the document, a place counted as a number: removing it first never moves
/// the other.
/// @param a A node's pointer.
/// @param b Another's, neither inside the other.
/// @return true if @p a comes after @p b.
bool comesLater(std::string_view a, std::string_view b) {
	while(!a.empty() && !b.empty()) {
		const std::size_t aEnd = std::min(a.find('/', 1), a.size());
		const std::size_t bEnd = std::min(b.find('/', 1), b.size());
		const std::string_view aToken = a.substr(1, aEnd - 1);
		const std::string_view bToken = b.substr(1, bEnd - 1);
		if(aToken != bToken) {
			if(digitsOnly(aToken) && digitsOnly(bToken))
				return aToken.size() != bToken.size() ? aToken.size() > bToken.size() : aToken > bToken;
			return aToken > bToken;
		}
		a.remove_prefix(aEnd);
		b.remove_prefix(bEnd);
	}
	return a.size() > b.size();
}

/// The node types whose children are laid out in a line or a grid, not by their own offsets.
constexpr std::array<std::string_view, 4> flowTypes{"row", "column", "stack", "grid"};

/// Whether a node takes children a person may drop into it: a container, or a node that already has some.
/// @param node The node.
/// @return true if so.
bool holdsParts(const json& node) {
	const std::string type = node.value("type", std::string("panel"));
	return type == "panel" || std::ranges::find(flowTypes, type) != flowTypes.end() ||
	       (node.contains("children") && node.at("children").is_array());
}

/// Whether a node places its children by their own offsets (`x`, `y`, `anchors`): a panel's.
/// @param node The node.
/// @return true if so.
bool placesByOffsets(const json& node) { return node.value("type", std::string("panel")) == "panel"; }

/// The ids of a node and of the nodes inside it.
/// @param node The node.
/// @param ids Gets them.
void idsWithin(const json& node, std::vector<std::string>& ids) {
	if(node.is_object()) {
		if(const auto id = node.find("id");
		   id != node.end() && id->is_string() && !id->get_ref<const std::string&>().empty())
			ids.push_back(id->get<std::string>());
		for(const auto& [key, value] : node.items())
			if(key != "repeat") idsWithin(value, ids);
	} else if(node.is_array()) {
		for(const json& item : node) idsWithin(item, ids);
	}
}

/// Whether a character can be part of an id.
/// @param c The character.
/// @return true if so.
bool idCharacter(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

/// Whether a text names a node: "#id" or "nodes.id", the id whole.
/// @param text The text.
/// @param id The node's id.
/// @return true if so.
bool namesNode(std::string_view text, std::string_view id) {
	for(const std::string_view lead : {std::string_view("#"), std::string_view("nodes.")}) {
		for(std::size_t at = text.find(lead); at != std::string_view::npos; at = text.find(lead, at + 1)) {
			const std::size_t start = at + lead.size();
			const bool after = start + id.size() >= text.size() || !idCharacter(text[start + id.size()]);
			const bool before = lead == "#" || at == 0 || !idCharacter(text[at - 1]);
			if(before && after && text.substr(start, id.size()) == id) return true;
		}
	}
	return false;
}

/// Where a document still names one of some nodes, outside the parts that go.
/// @param value The value walked.
/// @param pointer Its pointer.
/// @param ids The nodes' ids.
/// @param going The pointers of the parts that go: what is inside them is left out.
/// @param id Set to the id named.
/// @return The pointer of the text that names it, or std::nullopt if none does.
std::optional<std::string> namedAt(const json& value, const std::string& pointer, const std::vector<std::string>& ids,
                                   const std::vector<std::string>& going, std::string& id) {
	if(std::ranges::find(going, pointer) != going.end()) return std::nullopt;
	if(value.is_string()) {
		const std::string& text = value.get_ref<const std::string&>();
		for(const std::string& candidate : ids)
			if(text.size() > candidate.size() && namesNode(text, candidate)) {
				id = candidate;
				return pointer;
			}
		return std::nullopt;
	}
	if(value.is_object()) {
		for(const auto& [key, item] : value.items()) {
			if(pointer.empty() && key == "program") continue; // the texts, which build what is walked
			if(std::optional<std::string> found =
			       namedAt(item, (json::json_pointer(pointer) / key).to_string(), ids, going, id))
				return found;
		}
	} else if(value.is_array()) {
		for(std::size_t index = 0; index < value.size(); ++index)
			if(std::optional<std::string> found =
			       namedAt(value[index], pointer + "/" + std::to_string(index), ids, going, id))
				return found;
	}
	return std::nullopt;
}

/// A length as a document writes it: a number of pixels, "Npx" or "N%".
struct Length {
	double value = 0.0;    ///< Its number.
	bool percent = false;  ///< Whether it is a percentage of the parent's.
	bool suffixed = false; ///< Whether it is written "Npx".
};

/// Reads a length a person may resize or move: a number, "Npx" or "N%"; nothing else (a token, an expression).
/// @param value The value.
/// @return It, or std::nullopt.
std::optional<Length> lengthOf(const json& value) {
	if(value.is_number()) return Length{.value = value.get<double>()};
	if(!value.is_string()) return std::nullopt;
	std::string_view text = value.get_ref<const std::string&>();
	Length length;
	if(text.ends_with('%')) {
		length.percent = true;
		text.remove_suffix(1);
	} else if(text.ends_with("px")) {
		length.suffixed = true;
		text.remove_suffix(2);
	} else {
		return std::nullopt;
	}
	if(text.empty() || !std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || c == '.'; }))
		return std::nullopt;
	try {
		length.value = std::stod(std::string(text));
	} catch(const std::exception&) {
		return std::nullopt;
	}
	return length;
}

/// A length in pixels written as another is: as many pixels, or a percentage of the parent's.
/// @param pixels The length, in pixels.
/// @param as How it is written now.
/// @param parent The parent's length, for a percentage.
/// @return The value: a whole number of pixels, or a percentage to a tenth.
json written(double pixels, const Length& as, double parent) {
	if(as.percent) {
		const double percent = parent > 0.0 ? std::round(pixels / parent * 1000.0) / 10.0 : as.value;
		std::string text = std::to_string(percent);
		text.erase(text.find_last_not_of('0') + 1U);
		if(text.ends_with('.')) text.pop_back();
		return text + "%";
	}
	const auto whole = static_cast<std::int64_t>(std::llround(pixels));
	if(as.suffixed) return std::to_string(whole) + "px";
	return whole;
}

/// A value as a message says it: a number as it is, a text without quotes.
/// @param value The value.
/// @return The words.
std::string spoken(const json& value) { return value.is_string() ? value.get<std::string>() : value.dump(); }

/// Whether a node gives its own size along an axis: a length under its key, not grown, fitted to its content or
/// stretched between two anchors.
/// @param node The node.
/// @param key "width" or "height".
/// @return true if so.
bool ownSize(const json& node, std::string_view key) {
	const auto size = node.find(key);
	if(size == node.end() || !lengthOf(*size) || node.contains("grow")) return false;
	if(const auto fit = node.find("fitContent");
	   fit != node.end() && (*fit == true || (fit->is_string() && fit->get_ref<const std::string&>() == key)))
		return false;
	const auto anchors = node.find("anchors");
	if(anchors == node.end() || !anchors->is_object()) return true;
	const auto [from, to] = key == "width" ? std::pair("left", "right") : std::pair("top", "bottom");
	return !anchors->contains(from) || !anchors->contains(to);
}

/// Whether a part's size along an axis is the document's to write: a length its own key gives, not one its parent's
/// layout or its anchors stretch it to, nor its content's.
/// @param built The document as built.
/// @param part The part.
/// @param key "width" or "height".
/// @return true if so.
bool sizable(const json& built, const Part& part, std::string_view key) {
	const json& node = *part.node;
	if(!ownSize(node, key)) return false;
	if(part.siblings == nullptr) return true;
	const json* parent = objectAt(built, parentOf(part));
	const std::string stretch = parent ? parent->value("alignItems", std::string()) : std::string();
	const std::string type = parent ? parent->value("type", std::string()) : std::string();
	const bool acrossLine =
	    (type == "row" && key == "height") || ((type == "column" || type == "stack") && key == "width");
	return !acrossLine || stretch != "stretch" || node.contains("alignSelf");
}

/// Plans moving a part into another node: an RFC 6902 `move` there (the node keeps its id), or its form written into
/// the node's in a program.
/// @param documents The document.
/// @param part The part.
/// @param target The node's pointer in the document as built, not the part's parent.
/// @param toIndex Its place among the node's children.
/// @return The plan, a request, or a refusal.
SculptPlan planMoveInto(const SculptDocuments& documents, const Part& part, const std::string& target,
                        std::size_t toIndex) {
	const json& into = *objectAt(*documents.built, target);
	const std::string name = nameOf(into);
	if(within(target, part.pointer)) return refusal(nameOf(*part.node) + " can't go inside itself.");
	if(!holdsParts(into))
		return refusal("A " + into.value("type", std::string("part")) +
		               " holds no parts: drop it into a row, a column, a grid or a stack.");
	if(into.contains("repeat")) return refusal(name + " makes its rows from a list: drop the part beside it.");
	const auto children = into.find("children");
	const bool listed = children != into.end() && children->is_array();
	const std::size_t places = listed ? children->size() : 0U;
	if(toIndex > places)
		return refusal("The " + name + " has " + std::to_string(places) + " parts: it has no place " +
		               std::to_string(toIndex + 1) + ".");
	json patch = json::array();
	if(!listed) patch.push_back({{"op", "add"}, {"path", target + "/children"}, {"value", json::array()}});
	patch.push_back({{"op", "move"},
	                 {"from", part.pointer},
	                 {"path", afterTaking(target, part) + "/children/" + std::to_string(toIndex)}});
	std::string text = "moved " + nameOf(*part.node) + " into the " + name + ", place " + std::to_string(toIndex + 1);
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)};
	if(!documents.source->contains("program")) return plan;
	const std::string id = into.value("id", std::string());
	const Part container{.address = id.empty() ? target : "#" + id,
	                     .pointer = target,
	                     .node = &into,
	                     .siblings = listed ? &*children : nullptr};
	return programMoveInto(documents, part, container, toIndex, std::move(plan));
}

/// A plan whose operations each set one key of one part, as it lands: the patch in JSON, the keywords written on
/// the part's form in a program.
/// @param documents The document.
/// @param part The part.
/// @param plan The JSON plan, each operation's path the part's pointer and a key.
/// @return The plan.
SculptPlan keywordsPlan(const SculptDocuments& documents, const Part& part, SculptPlan plan) {
	if(!documents.source->contains("program")) return plan;
	std::vector<KeywordValue> values;
	for(const json& op : plan.patch) {
		const std::string path = op.at("path").get<std::string>();
		values.push_back(
		    {.part = &part, .value = lisp::keywordValueText(op.at("value")), .key = path.substr(path.rfind('/') + 1)});
	}
	return programKeyword(documents, values, {}, std::move(plan));
}

/// The parts a removal takes out itself: those not inside another of them, which goes with it.
/// @param parts The parts.
/// @return The outermost, in the order given.
std::vector<const Part*> outermost(const std::vector<Part>& parts) {
	std::vector<const Part*> taken;
	for(const Part& part : parts)
		if(std::ranges::none_of(
		       parts, [&](const Part& other) { return &other != &part && within(part.pointer, other.pointer); }))
			taken.push_back(&part);
	return taken;
}

/// One axis of a placement: the offset key, the anchors at its two ends, and where the part goes.
struct PlaceAxis {
	std::string_view offset; ///< "x" or "y".
	std::string_view near;   ///< "left" or "top".
	std::string_view far;    ///< "right" or "bottom".
	double start = 0.0;      ///< The part's new start along it, in pixels from the container's.
	double size = 0.0;       ///< The part's size along it, in pixels.
	double room = 0.0;       ///< The container's size along it, in pixels.
};

/// What a placement writes, built one axis at a time.
struct Placing {
	const Part* part = nullptr;    ///< The part.
	json anchors = json::object(); ///< Its anchors, changed.
	json patch = json::array();    ///< The offsets' operations.
	bool anchorsChanged = false;   ///< Whether an anchor changed.
};

/// The length an anchor gives, when it is one.
/// @param anchors A node's anchors.
/// @param edge The anchor's edge ("left").
/// @return It, or std::nullopt for no such anchor or one tied to another part.
std::optional<Length> anchorLength(const json& anchors, std::string_view edge) {
	return anchors.contains(edge) ? lengthOf(anchors.at(edge)) : std::nullopt;
}

/// Places a part along one axis: its anchors there in their units if it has any, else its offset.
/// @param placing What the placement writes so far, added to.
/// @param axis The axis.
/// @return Why the document can't say it so, or nothing.
std::optional<std::string> placeAxis(Placing& placing, const PlaceAxis& axis) {
	json& anchors = placing.anchors;
	for(const std::string_view edge : {axis.near, axis.far})
		if(anchors.contains(edge) && !lengthOf(anchors.at(edge)))
			return "its " + std::string(edge) + " anchor ties it to another part";
	const std::optional<Length> nearAs = anchorLength(anchors, axis.near);
	const std::optional<Length> farAs = anchorLength(anchors, axis.far);
	if(nearAs) anchors[std::string(axis.near)] = written(axis.start, *nearAs, axis.room);
	if(farAs) anchors[std::string(axis.far)] = written(axis.room - axis.start - axis.size, *farAs, axis.room);
	if(nearAs || farAs) {
		placing.anchorsChanged = true;
		return std::nullopt;
	}
	const json& node = *placing.part->node;
	const auto current = node.find(axis.offset);
	const std::optional<Length> as = current != node.end() ? lengthOf(*current) : Length{};
	if(!as) return "its " + std::string(axis.offset) + " is worked out";
	const json value = written(axis.start, *as, axis.room);
	if(current == node.end() || *current != value)
		placing.patch.push_back(
		    {{"op", "add"}, {"path", placing.part->pointer + "/" + std::string(axis.offset)}, {"value", value}});
	return std::nullopt;
}

} // namespace

std::variant<Part, SculptPlan> keyPart(const SculptDocuments& documents, std::string_view address,
                                       const std::string& gesture) {
	Located located = locate(documents, address, gesture, Reach::Key);
	if(!located) return std::move(located.error());
	return std::move(*located);
}

SculptPlan planMove(const SculptDocuments& documents, std::string_view address, std::size_t toIndex,
                    std::string_view into) {
	const std::string gesture = "Move this part to place " + std::to_string(toIndex + 1) + " among its siblings";
	const Located located = locate(documents, address, gesture);
	if(!located) return located.error();
	const Part& part = *located;
	const std::optional<std::string> target = into.empty() ? std::nullopt : pointerOf(*documents.built, into);
	if(!into.empty() && !target) return refusal("No part is written at " + std::string(into) + ".");
	if(target && into.starts_with('#'))
		if(std::optional<std::string> twice = writtenTwice(documents, into.substr(1), *target)) return refusal(*twice);
	if(target && *target != parentOf(part)) return planMoveInto(documents, part, *target, toIndex);
	const std::size_t places = part.siblings->size();
	if(places < 2U) return refusal(nameOf(*part.node) + " is alone in its " + parentKind(documents, part) + ".");
	if(toIndex >= places)
		return refusal("A " + parentKind(documents, part) + " of " + std::to_string(places) + " has no place " +
		               std::to_string(toIndex + 1) + ".");
	if(toIndex == part.index) return refusal(nameOf(*part.node) + " is already there.");
	std::string text = "moved " + nameOf(*part.node) + " to place " + std::to_string(toIndex + 1) + " of its " +
	                   parentKind(documents, part);
	json patch = json::array(
	    {{{"op", "move"}, {"from", part.pointer}, {"path", childrenOf(part) + "/" + std::to_string(toIndex)}}});
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)};
	if(documents.source->contains("program")) return programMove(documents, part, toIndex, std::move(plan));
	return plan;
}

SculptPlan planRemove(const SculptDocuments& documents, std::span<const std::string> addresses) {
	if(addresses.empty() || addresses.size() > maxSculptParts)
		return refusal("A gesture removes from 1 to " + std::to_string(maxSculptParts) + " parts.");
	for(const std::string& address : addresses) {
		const std::optional<std::string> pointer = pointerOf(*documents.built, address);
		if(pointer == "/root") return refusal("The top part can't be removed: it is the app itself.");
	}
	const Found<std::vector<Part>> found =
	    tuckParts(documents, addresses, addresses.size() == 1 ? "Remove this part" : "Remove these parts");
	if(!found) return found.error();
	std::vector<const Part*> parts = outermost(*found);
	std::vector<std::string> ids;
	std::vector<std::string> going;
	for(const Part* part : parts) {
		idsWithin(*part->node, ids);
		going.push_back(part->pointer);
	}
	std::string named;
	if(const std::optional<std::string> at = namedAt(*documents.built, "", ids, going, named))
		return refusal(named + " is still named at " + *at + ": change that first, then remove it.");
	std::ranges::sort(parts, [](const Part* a, const Part* b) { return comesLater(a->pointer, b->pointer); });
	std::string text = "removed ";
	json patch = json::array();
	for(const Part* part : parts) patch.push_back({{"op", "remove"}, {"path", part->pointer}}); // the last first
	for(auto part = parts.rbegin(); part != parts.rend(); ++part) // named as the document has them
		text += (part == parts.rbegin() ? "" : ", ") + nameOf(*(*part)->node);
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)};
	if(documents.source->contains("program")) return programRemove(documents, parts, std::move(plan));
	return plan;
}

SculptPlan planResize(const SculptDocuments& documents, std::string_view address, const SculptBox& box, bool width,
                      bool height) {
	const Located located = locate(documents, address, "Resize this part", Reach::Key);
	if(!located) return located.error();
	const Part& part = *located;
	json patch = json::array();
	std::vector<std::string> sizes;
	for(const auto& [key, wanted, pixels, parent] :
	    {std::tuple(std::string("width"), width, box.width, box.parentWidth),
	     std::tuple(std::string("height"), height, box.height, box.parentHeight)}) {
		if(!wanted) continue;
		const std::optional<Length> length =
		    sizable(*documents.built, part, key) ? lengthOf(part.node->at(key)) : std::nullopt;
		if(!length) {
			std::string why = "The " + key;
			why += " of " + nameOf(*part.node);
			why += " comes from its layout or its content: it has no " + key;
			return refusal(why + " of its own to write.");
		}
		const json value = written(std::max(pixels, 1.0), *length, parent);
		sizes.push_back(spoken(value));
		if(value != part.node->at(key))
			patch.push_back({{"op", "replace"}, {"path", part.pointer + "/" + key}, {"value", value}});
	}
	if(sizes.empty()) return refusal("The gesture changes no size.");
	if(patch.empty()) return refusal(nameOf(*part.node) + " is that size already.");
	std::string text =
	    "resized " + nameOf(*part.node) + " to " + sizes.front() + (sizes.size() > 1 ? " by " + sizes.back() : "");
	return keywordsPlan(documents, part,
	                    {.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)});
}

SculptPlan planPlace(const SculptDocuments& documents, std::string_view address, const SculptBox& box) {
	const Located located = locate(documents, address, "Place this part where it was dropped");
	if(!located) return located.error();
	const Part& part = *located;
	const json* parent = objectAt(*documents.built, parentOf(part));
	if(!parent || !placesByOffsets(*parent))
		return refusal("A " + parentKind(documents, part) + " lays its parts out in order: drop it between them.");
	const json& node = *part.node;
	json anchors = node.contains("anchors") ? node.at("anchors") : json::object();
	if(!anchors.is_object())
		return request("Place this part where it was dropped (" + part.address + ", its anchors written as text)",
		               {part.address});
	Placing placing{.part = &part, .anchors = std::move(anchors)};
	for(const PlaceAxis& axis : {PlaceAxis{.offset = "x",
	                                       .near = "left",
	                                       .far = "right",
	                                       .start = box.left,
	                                       .size = box.width,
	                                       .room = box.parentWidth},
	                             PlaceAxis{.offset = "y",
	                                       .near = "top",
	                                       .far = "bottom",
	                                       .start = box.top,
	                                       .size = box.height,
	                                       .room = box.parentHeight}})
		if(const std::optional<std::string> why = placeAxis(placing, axis))
			return request("Place this part where it was dropped (" + part.address + ", " + *why + ")", {part.address});
	json patch = std::move(placing.patch);
	if(placing.anchorsChanged && placing.anchors != node.at("anchors"))
		patch.push_back({{"op", "replace"}, {"path", part.pointer + "/anchors"}, {"value", placing.anchors}});
	if(patch.empty()) return refusal(nameOf(node) + " is already there.");
	std::string text = "placed " + nameOf(node) + " at " + std::to_string(std::llround(box.left)) + ", " +
	                   std::to_string(std::llround(box.top));
	return keywordsPlan(documents, part,
	                    {.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)});
}

SculptReach sculptReach(const json& built, std::string_view address) {
	const std::optional<std::string> pointer = pointerOf(built, address);
	if(!pointer) return {};
	Part part{.address = std::string(address), .pointer = *pointer, .node = objectAt(built, *pointer)};
	const std::size_t slash = pointer->rfind('/');
	const std::string children = pointer->substr(0, slash);
	const bool child = digitsOnly(std::string_view(*pointer).substr(slash + 1)) && children.ends_with("/children");
	if(child) {
		part.siblings = &built.at(json::json_pointer(children));
		part.index = std::stoull(pointer->substr(slash + 1));
	}
	const json* parent = child ? objectAt(built, parentOf(part)) : nullptr;
	if(!part.node) return {};
	return {.name = nameOf(*part.node),
	        .kind = part.node->value("type", std::string("panel")),
	        .holds = holdsParts(*part.node) && !part.node->contains("repeat"),
	        .width = sizable(built, part, "width"),
	        .height = sizable(built, part, "height"),
	        .placed = parent != nullptr && placesByOffsets(*parent) && !part.node->contains("repeat")};
}

SculptPlan planTuck(const SculptDocuments& documents, std::span<const std::string> addresses, bool tucked) {
	if(addresses.empty() || addresses.size() > maxSculptParts)
		return refusal("A gesture tucks from 1 to " + std::to_string(maxSculptParts) + " parts.");
	const Found<std::vector<Part>> parts =
	    tuckParts(documents, addresses, std::string(tuckRequest(addresses.size(), tucked)));
	if(!parts) return parts.error();
	std::vector<const Part*> changing;
	for(const Part& part : *parts)
		if(!tuckOperation(part, tucked).is_null()) changing.push_back(&part);
	if(changing.empty()) return refusal(tucked ? "It is tucked away already." : "Nothing there is tucked away.");
	std::string text = tucked ? "tucked " : "untucked ";
	for(const Part* part : changing) text += (part == changing.front() ? "" : ", ") + nameOf(*part->node);
	json patch = json::array();
	for(const Part* part : changing) patch.push_back(tuckOperation(*part, tucked));
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)};
	if(documents.source->contains("program")) return programTuck(documents, changing, tucked, std::move(plan));
	return plan;
}

} // namespace affresco::format
