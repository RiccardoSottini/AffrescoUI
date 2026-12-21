/// @file
/// The edits of Sculpt and Wire gestures (SculptEdits.hpp): finding each part where it is written, and the JSON
/// document's half, compact RFC 6902 operations on its nodes. A program's half is SculptProgram.cpp.

#include "SculptEdits.hpp"

#include "Picks.hpp"
#include "SculptProgram.hpp"
#include "affresco/format/Wires.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::string_view programPrefix = "/program/"; ///< How a definition's address starts.
constexpr std::size_t maxQuotedAddress = 64;            ///< The most bytes of an address a message quotes.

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

/// An address as a revision's message quotes it: cut at maxQuotedAddress bytes, as format::describeWire() does.
/// @param address The address.
/// @return It, or its start and "...".
std::string quotedAddress(std::string_view address) {
	return address.size() <= maxQuotedAddress ? std::string(address)
	                                          : std::string(address.substr(0, maxQuotedAddress)) + "...";
}

/// The repeat whose rows a list shows: the repeat named, or, when it holds repeats, the nearest of them (the host
/// names a list grouped by an outer repeat's rows, such as cards by column, where the outer one is written).
/// @param documents The document.
/// @param address The list: "#id" or a JSON Pointer.
/// @return The address to filter: the inner repeat's JSON Pointer, or the address as given.
std::string rowsRepeat(const SculptDocuments& documents, std::string_view address) {
	std::optional<std::string> pointer = std::string(address);
	if(address.starts_with('#')) pointer = nodePointer(*documents.built, address.substr(1));
	if(!pointer) return std::string(address);
	const json* node = objectAt(*documents.built, *pointer);
	if(!node || !node->contains("repeat")) return std::string(address);
	std::vector<std::pair<std::string, const json*>> level{{*pointer, node}};
	while(!level.empty()) { // breadth first: the nearest repeat inside
		std::vector<std::pair<std::string, const json*>> next;
		for(const auto& [at, holder] : level) {
			const auto children = holder->find("children");
			if(children == holder->end() || !children->is_array()) continue;
			for(std::size_t i = 0; i < children->size(); ++i) {
				const json& child = (*children)[i];
				if(!child.is_object()) continue;
				const std::string childAt = at + "/children/" + std::to_string(i);
				if(child.contains("repeat")) return childAt;
				next.emplace_back(childAt, &child);
			}
		}
		level = std::move(next);
	}
	return std::string(address);
}

/// The node a repeat is the only child of, for a filter a program can't write on the repeat itself (made by a
/// `(repeat ...)` call, whose form is the rows', not the list's): the parent's `filter` narrows the rows the repeat
/// makes there.
/// @param documents The document.
/// @param address The repeat's node: "#id" or a JSON Pointer.
/// @return The parent's JSON Pointer, or std::nullopt if the node is no repeat or has siblings.
std::optional<std::string> repeatsParent(const SculptDocuments& documents, std::string_view address) {
	std::optional<std::string> pointer = std::string(address);
	if(address.starts_with('#')) pointer = nodePointer(*documents.built, address.substr(1));
	if(!pointer) return std::nullopt;
	const json* node = objectAt(*documents.built, *pointer);
	if(!node || !node->contains("repeat")) return std::nullopt;
	const std::size_t slash = pointer->rfind('/');
	const std::string children = pointer->substr(0, slash);
	if(!children.ends_with("/children")) return std::nullopt;
	std::string parent = children.substr(0, children.rfind('/'));
	const json* holder = objectAt(*documents.built, parent);
	const auto kids = holder ? holder->find("children") : json::const_iterator();
	if(!holder || kids == holder->end() || !kids->is_array() || kids->size() != 1) return std::nullopt;
	return parent;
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
	Key    ///< Sets a key of its own (a wire's `bind` or `filter`): any node, a repeat's included.
};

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

/// Where a wire's filter goes for the list a gesture names: the nearest repeat inside it, or for a program, the node
/// that repeat is the only child of (a call's repeat has the rows' form, not the list's).
/// @param documents The document.
/// @param to The list's address, as the gesture gives it.
/// @return The address to locate.
std::string wiredRows(const SculptDocuments& documents, std::string_view to) {
	std::string rows = rowsRepeat(documents, to);
	if(documents.source->contains("program"))
		if(std::optional<std::string> parent = repeatsParent(documents, rows)) rows = std::move(*parent);
	return rows;
}

/// The patch a filter wire writes: its new state value, if any, then its keys.
/// @param built The built document.
/// @param wire What the format says the wire writes (describeWire()).
/// @return The JSON Patch.
json wirePatch(const json& built, const WireRevision& wire) {
	json patch = json::array();
	if(!wire.state.empty() && !built.value("state", json()).is_object())
		patch.push_back({{"op", "add"}, {"path", "/state"}, {"value", json::object()}});
	if(!wire.state.empty()) patch.push_back({{"op", "add"}, {"path", "/state/" + wire.state}, {"value", ""}});
	for(const WireKey& key : wire.keys)
		patch.push_back({{"op", "add"}, {"path", key.address + "/" + key.key}, {"value", key.value}});
	return patch;
}

} // namespace

std::variant<Part, SculptPlan> keyPart(const SculptDocuments& documents, std::string_view address,
                                       const std::string& gesture) {
	Located located = locate(documents, address, gesture, Reach::Key);
	if(!located) return std::move(located.error());
	return std::move(*located);
}

SculptPlan planMove(const SculptDocuments& documents, std::string_view address, std::size_t toIndex) {
	const std::string gesture = "Move this part to place " + std::to_string(toIndex + 1) + " among its siblings";
	const Located located = locate(documents, address, gesture);
	if(!located) return located.error();
	const Part& part = *located;
	const std::size_t places = part.siblings->size();
	if(toIndex >= places)
		return refusal("A " + parentKind(documents, part) + " of " + std::to_string(places) + " has no place " +
		               std::to_string(toIndex + 1) + ".");
	if(toIndex == part.index) return refusal(nameOf(*part.node) + " is already there.");
	std::string text = "moved " + nameOf(*part.node) + " to place " + std::to_string(toIndex + 1) + " of its " +
	                   parentKind(documents, part);
	const std::string children = part.pointer.substr(0, part.pointer.rfind('/'));
	json patch =
	    json::array({{{"op", "move"}, {"from", part.pointer}, {"path", children + "/" + std::to_string(toIndex)}}});
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = std::move(text)};
	if(documents.source->contains("program")) return programMove(documents, part, toIndex, std::move(plan));
	return plan;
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

SculptPlan planFilterWire(const SculptDocuments& documents, std::string_view from, std::string_view to,
                          const WireOffered& offered) {
	const std::string gesture =
	    "Narrow the list " + std::string(to) + " to the items that contain what " + std::string(from) + " holds";
	const Located text = locate(documents, from, gesture, Reach::Key);
	if(!text) return text.error();
	const Located list = locate(documents, wiredRows(documents, to), gesture, Reach::Key);
	if(!list) return list.error();
	if(text->pointer == list->pointer) return refusal("A wire joins two different parts.");
	if(!offered || !offered(*text->node, *list->node))
		return refusal("A wire filters a list by a text input, and these aren't one.");
	// What the wire writes is the format's (Wires.hpp), on the parts found here: by their pointers, found once.
	auto described = describeWire(*documents.built, text->pointer, list->pointer, "filter",
	                              documents.liveState ? *documents.liveState : json());
	if(const auto* why = std::get_if<std::string>(&described)) return refusal(*why);
	const WireRevision& wire = std::get<WireRevision>(described);
	const WireKey& filter = wire.keys.back();
	if(list->node->value("filter", json()) == filter.value) return refusal("They are wired so already.");
	SculptPlan plan{.step = SculptStep::Edit,
	                .patch = wirePatch(*documents.built, wire),
	                .text = "wired " + quotedAddress(from) + " to " + quotedAddress(to) + " (filter)"};
	if(!documents.source->contains("program")) return plan;
	const std::string binding = filter.form.substr(1); // `~state.search`: what the text writes
	const WireChange change{.text = &*text,
	                        .list = &*list,
	                        .state = wire.state,
	                        .binding = binding,
	                        .filter = filter.value.get<std::string>()};
	return programWire(documents, change, std::move(plan));
}

} // namespace affresco::format
