/// @file
/// The edits of Sculpt gestures (SculptEdits.hpp): finding each part where it is written, and the JSON document's half,
/// compact RFC 6902 operations on its nodes. A program's half is SculptProgram.cpp.

#include "SculptEdits.hpp"

#include "Picks.hpp"
#include "SculptProgram.hpp"

#include <algorithm>
#include <optional>
#include <string>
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

} // namespace affresco::format
