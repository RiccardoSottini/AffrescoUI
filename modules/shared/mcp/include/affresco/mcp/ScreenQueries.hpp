#pragma once

/// @file
/// Reading a screen document the way an agent needs it: the outline, one node by address, what changed since the last
/// read, a search, and the format guide one topic at a time. The bridge to a running app (affrescoui mcp) and the
/// assistant inside the host (modules/intelligence) both read a screen with these.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>

namespace affresco::mcp {

/// The node tree, one line per node: its address ("#id"), type, text, bind, onClick, repeat and when. The whole outline
/// starts with the state's types, the models, the assets and the forms, when the screen declares them ("forms: mini
/// when {{window.width <= 380}} · shown: full"), then a program's definitions, one line each ("/program/<file>/<name>
/// <form>"): what a revision changes, since what they build can't be edited. Its trees are root, the forms' nodes,
/// screens, templates, overlays and components' nodes; a form's parts repeat the full form's ids, so inside a form an
/// address is its JSON Pointer
/// ("/forms/mini/node/children/0", which revisions take as it is), and an outline at a form ("/forms/mini") is its
/// tree's. A collection (getDocument's `collections`: the lists the host infers the shapes of) ends its node's line
/// with what it holds: "· 20 records by c (Todo, Done): title, due (date)", and " · seen as Calendar by due" while the
/// person sees it through a lens. The whole outline lists the collections no printed line carries under "collections:",
/// after its header.
/// @param document The screen document.
/// @param at A node's address ("#id") or a JSON Pointer to start at, or "" for every tree.
/// @param depth How many levels below to show (-1: all); a cut node says how many it hides ("+12").
/// @param collections getDocument's `collections`, or null for none.
/// @param form getDocument's `form`: the form shown ("full" for the root), or "" when unknown.
/// @return The outline.
/// @throws std::runtime_error If @p at names nothing.
[[nodiscard]] std::string outline(const json& document, const std::string& at = {}, int depth = -1,
                                  const json& collections = {}, const std::string& form = {});

/// The outline to read first when a screen may be large: the whole outline when it is at most
/// @p most characters, else a line saying how to read the rest, the state's types by name only, and the outline to
/// the deepest depth from 1 that fits, or depth 0 with the components' trees on one line ("components: card +12").
/// Nothing is lost: every node is inside a line's "+N", one outline() at its address away, and every collection's
/// line is on a printed node or under "collections:".
/// @param document The screen document.
/// @param most The most characters (UTF-8 code points), its last new line aside, when depth 0 fits.
/// @param collections getDocument's `collections`, or null for none.
/// @param form getDocument's `form`, or "" when unknown.
/// @return The outline, each line ending with a new line.
[[nodiscard]] std::string outlineMap(const json& document, std::size_t most, const json& collections = {},
                                     const std::string& form = {});

/// A value in a document, and where it is.
struct Place {
	std::string pointer;         ///< Its JSON Pointer.
	const json* value = nullptr; ///< It, inside the document.
};

/// Finds what an address names: "#id", "#id/rest", a JSON Pointer, or inside a form "/forms/<name>/node#id" (and
/// "#id/rest").
/// @param document The screen document; the place is good while it lives unchanged.
/// @param at The address.
/// @return The place.
/// @throws std::runtime_error If it names nothing.
[[nodiscard]] Place locate(const json& document, const std::string& at);

/// A node with what is deeper than @p depth levels below it replaced by its children's addresses.
/// @param node The node; anything else is given back as it is.
/// @param address Its address.
/// @param depth Levels of children to keep whole.
/// @return The node.
[[nodiscard]] json pruned(const json& node, const std::string& address, int depth);

/// What changed in a document since it was read: a JSON Patch, its paths written from node ids ("#title/text"), as
/// edits are.
/// @param seen The document then.
/// @param document The document now.
/// @return The patch: an empty list if nothing changed.
[[nodiscard]] json changesSince(const json& seen, const json& document);

/// The value at "#id", "#id/rest", a JSON Pointer, or inside a form "/forms/<name>/node#id" (and "#id/rest"), with
/// what is deeper than @p depth levels replaced by its children's addresses.
/// @param document The screen document.
/// @param at The address.
/// @param depth Levels of children to keep whole (-1: all).
/// @return The value.
/// @throws std::runtime_error If it names nothing.
[[nodiscard]] json nodeAt(const json& document, const std::string& at, int depth = -1);

/// The nodes matching every criterion given, one line each as in the outline, with the parent's address. A
/// program's definitions match too, by form (@p type "defn") and by anything in their text, when no property is asked.
/// @param document The screen document.
/// @param type A node type or component name, or "".
/// @param text Text the node shows (any case), or "".
/// @param property A property it has, or "".
/// @param value That property's value, or a null value for any.
/// @param limit The most lines.
/// @return "N found" and the lines.
[[nodiscard]] std::string findNodes(const json& document, const std::string& type, const std::string& text,
                                    const std::string& property, const json& value, int limit = 20);

/// A part of the format guide (SCREEN_FORMAT.md): without a topic, its
/// introduction and the topics' list; a topic (a heading, any case, or a word of one) gives that section, a "##" one
/// naming its "###" topics when they would make it longer than 6,000 characters, and a section still longer comes in
/// pages ("title (2)" and on); "all" gives the whole guide.
/// @param guide The guide's text.
/// @param topic The topic, "all", or "".
/// @return The part, or nullopt if no heading matches.
[[nodiscard]] std::optional<std::string> formatGuide(const std::string& guide, const std::string& topic = {});

/// Reads the format guide a host ships: SCREEN_FORMAT.md in a folder (a release's assets) or beside it (the
/// examples' folder of the source tree).
/// @param folder The folder.
/// @return Its text, or "" if it isn't found.
[[nodiscard]] std::string readFormatGuide(const std::filesystem::path& folder);

/// Minified JSON, invalid UTF-8 replaced: what the model is sent.
/// @param value The value.
/// @return The text.
[[nodiscard]] std::string compact(const json& value);

} // namespace affresco::mcp
