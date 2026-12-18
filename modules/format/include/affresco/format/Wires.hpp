#pragma once

/// @file
/// format::Wires: the catalogue of what a wire between two parts can do. The person draws a line from one part to
/// another (the Toolbox's Wire); the catalogue offers the behaviours the two parts' shapes and kinds allow ("filter":
/// a text input narrows a list), and the one chosen lands as an ordinary revision of the document: describeWire()
/// says what that revision writes, in a JSON document's terms and in a program's. Each behaviour registers itself,
/// as roles do (Shapes::registerRole()); the format registers "filter".

#include "affresco/format/Shapes.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

/// What a wire between two parts can do, as the person is offered it.
struct WireOffer {
	std::string behaviour{}; ///< Its name, a plain English word the revision is made from ("filter").
	std::string label{};     ///< What the menu shows ("Filter the list").
};

/// One end of a wire: the part it starts or ends at.
struct WireEnd {
	const Shape* shape = nullptr; ///< The collection the part shows (Runtime::shapeOf()), or nullptr if it shows none.
	std::string_view kind{};      ///< The part's node type as written (`textarea`, `list`, `row`, ...).
};

/// Tells whether a behaviour applies to a wire from one part to another.
using WireMatcher = std::function<bool(const WireEnd& from, const WireEnd& to)>;

/// The behaviours wires can have: those the format registers, and any the application does. Belongs to one runtime
/// (Runtime::wires()). Main thread only.
class Wires {
public:
	/// Knows the format's behaviours: "filter", from a text input (`textarea`) to a collection of records whose items
	/// have a title, a description or tags to match (filterMatches()).
	Wires();

	/// Adds a behaviour, or gives a known one another offer and matcher in place of its own.
	/// @param offer Its name and what the menu shows.
	/// @param matches Tells whether it applies to a wire; an empty one never does.
	void registerWire(WireOffer offer, WireMatcher matches);

	/// What a wire from one part to another can do.
	/// @param from The shape of the collection the wire starts at, or nullptr if that part shows none.
	/// @param to The shape of the collection the wire ends at, or nullptr if that part shows none.
	/// @param fromKind The starting part's node type as written.
	/// @param toKind The ending part's node type as written.
	/// @return The behaviours that apply, in the order they were registered; empty if none does.
	[[nodiscard]] std::vector<WireOffer> offers(const Shape* from, const Shape* to, std::string_view fromKind,
	                                            std::string_view toKind) const;

private:
	std::vector<std::pair<WireOffer, WireMatcher>> behaviours_; ///< Offer and matcher, in the order registered.
};

/// Tells whether a "filter" wire applies: from a text input (`textarea`) to a collection of records with a title, a
/// description or tags, the roles a `filter` matches (SCREEN_FORMAT.md, "Every type").
/// @param from The starting part.
/// @param to The ending part.
/// @return true if the text can narrow the list.
[[nodiscard]] bool filterMatches(const WireEnd& from, const WireEnd& to);

/// One key a wire's revision writes on a part, in both notations.
struct WireKey {
	std::string address{}; ///< The part, as the gesture names it (Gesture::addresses: "#id" or a JSON Pointer).
	std::string key{};     ///< The node key ("bind", "filter").
	json value{};          ///< Its value in a JSON document ("state.search", "{{state.search}}").
	std::string form{};    ///< Its value in a program, as a form (`"state.search"`, `~state.search`).
};

/// What a wire's revision writes (describeWire()): one revision, in a JSON document or in a program.
struct WireRevision {
	/// The state it adds for the input to write ("search"), empty if the input writes one already: at
	/// `/state/<name>` in a JSON document, and as a definition `(defstate <name> "")` (stateForm) in a program.
	std::string state{};
	std::string stateForm{};     ///< The program's definition of state, `(defstate <name> "")`; empty for none.
	std::vector<WireKey> keys{}; ///< The keys it sets, in order: the input's `bind` if it adds the state, the list's.
	std::string message{};       ///< The revision's message ("Sculpt: wired #search to #cards (filter)").
};

/// The most bytes a state name describeWire() makes may have.
inline constexpr std::size_t maxWireStateName = 32;

/// Says what the revision of a wire writes. For "filter": if the input writes no state, a new state whose name comes
/// from the input's id (letters and digits only, at most maxWireStateName bytes, numbered until neither the state of
/// @p document nor @p liveState has it) and the input's `bind` to it; then the list's `filter`, bound to the input's
/// state. Nothing is changed: the caller lands it (Screen::sculpt()).
/// @param document The document as built (its nodes and `state`); read only.
/// @param from The input's address: "#id" or a JSON Pointer to its node.
/// @param to The list's address: "#id" or a JSON Pointer to its node (Collection::address).
/// @param behaviour What the wire does: "filter".
/// @param liveState The live state (a revision's `/state/...` writes there), whose names are taken too; null for
/// none.
/// @return The revision, or why there is none, in a sentence for the person: an unknown behaviour, a part that
/// isn't there, an input that writes no plain state path, or the same part at both ends.
[[nodiscard]] std::variant<WireRevision, std::string> describeWire(const json& document, std::string_view from,
                                                                   std::string_view to, std::string_view behaviour,
                                                                   const json& liveState = json());

/// A wire's revision as compact edits on a JSON document (SCREEN_FORMAT.md, "Revisions"): `set` of the new state,
/// then of each key.
/// @param revision What describeWire() gave.
/// @return `{"message", "set": {...}}`.
[[nodiscard]] json jsonEdits(const WireRevision& revision);

/// A wire a person drew from one panel to another (Runtime::wireAt()): the parts at its ends, as a gesture names them
/// (Gesture::addresses), and what it can do.
struct WireAt {
	std::string from{};              ///< The starting part: "#id", or a JSON Pointer to its node.
	std::string to{};                ///< The ending part: the collection it shows (Collection::address), or as from.
	std::vector<WireOffer> offers{}; ///< What it can do (Wires::offers()); empty if nothing.
};

/// A wire seen on the screen: a list whose `filter` reads the state a text input writes. Panels are the window's:
/// valid until the next update.
struct WireLink {
	const Panel* from = nullptr; ///< The input's panel.
	const Panel* to = nullptr;   ///< The list's panel (the repeat's parent, or the list, table or tree).
	std::string behaviour{};     ///< What it does ("filter").
};

} // namespace affresco::format
