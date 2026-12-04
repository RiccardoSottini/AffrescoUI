/// @file
/// @brief What a build keeps of each definition (BuildRecord), so that the build of a later version runs only the
/// definitions that changed and those that use them (Program::rebuild()), and gives the tree a build in full gives.
#pragma once

#include "machine/Machine.hpp"
#include "program/TreeParts.hpp"

#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>

#include <cstdint>
#include <version>
#ifdef __cpp_lib_flat_map
#include <flat_map>
#else
#include <map>
#endif
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

/// @brief What a build kept of one definition: its entry, what its code uses, and what it gave.
struct DefinitionBuilt {
	std::string name;                     ///< Its address, its entry's name.
	std::string kind;                     ///< Its form's word: `defn`, `defstate`...
	std::string file;                     ///< Its entry's file.
	std::string text;                     ///< Its entry's text.
	std::string author;                   ///< Its entry's author.
	std::vector<std::string> uses;        ///< What its code uses by name (Program::namesUsed()).
	std::vector<std::string> words;       ///< The other entries its text names: what it compiles to may depend on them.
	std::optional<CallsByName> named;     ///< What it calls with a text written out first, if anything.
	std::vector<Gift> gifts;              ///< What it gave the tree, in order.
	std::optional<Extension> extension;   ///< Itself, if it is a hook or advice.
	std::vector<UndefinedName> undefined; ///< The names it uses that nothing defined.
	std::vector<UndefinedName> truth;     ///< Its truth tests (Program::truthTests()).
};

#ifdef __cpp_lib_flat_map
using NameIndex = std::flat_map<std::string_view, std::size_t, std::less<>>;      ///< Places by name (sorted arrays).
using NameUsers = std::flat_multimap<std::string_view, std::size_t, std::less<>>; ///< Users by name (sorted arrays).
#else
using NameIndex = std::map<std::string_view, std::size_t, std::less<>>;      ///< Places by name (no `<flat_map>` here).
using NameUsers = std::multimap<std::string_view, std::size_t, std::less<>>; ///< Users by name (no `<flat_map>` here).
#endif

/// @brief What a build kept of each definition, in the order the build ran them (macros, then the rest, each in the
/// order of their entries).
struct BuildRecord {
	std::vector<std::shared_ptr<const DefinitionBuilt>> definitions; ///< Each definition's.
	/// @brief Each one's place in definitions, by its name: the names are the definitions' own, which the record keeps.
	NameIndex index;
	/// @brief By name, the definitions that use it, each name's in their order; the names are the definitions' own.
	NameUsers users;
	bool inPart = false; ///< A later build may start from it: see Program::rebuild() for when one may not.
	/// @brief The program's files' `ns` forms, as file and text, in order (Program::namespaceForms()): a later build
	/// starts from it only when its own are the same, as names then resolve as they did.
	std::vector<std::pair<std::string, std::string>> namespaces;
	bool extensions = false;    ///< The program has hooks or advice.
	Budget spent;               ///< What the build spent, at most: a build in part adds what it spent to its base's.
	std::size_t macroSpent = 0; ///< What macro expansion spent, at most, likewise.
	std::size_t compiled = 0;   ///< The definitions the build loaded and compiled.
	bool whole = true;          ///< It ran every definition.
	/// @brief For a build in part: the tree's places, as JSON pointers, that the definitions it ran gave, before or
	/// after.
	std::vector<std::string> touched;
	std::uint64_t serial = 0; ///< Which build it is, for changedPlaces().
	std::uint64_t from = 0;   ///< The build it started from, or 0.
};

/// @brief The definition's record, as a build keeps it: its uses, and what it gives the tree, put into the parts too.
/// @param machine The machine, its definitions worked out.
/// @param definition The definition.
/// @param parts Gets what it gives, or nullptr.
/// @return The record; its entry's text, file and author are the caller's to fill.
/// @throws Problem If it can't be built.
[[nodiscard]] DefinitionBuilt recordDefinition(Machine& machine, const Definition& definition, BuiltParts* parts);

/// @brief Sorts what a build found by the definition it is in, in the order found.
/// @param found What it found.
/// @param index Each definition's place, by its name.
/// @param into Gets each item.
/// @param truth Into each definition's truth tests; else its undefined names.
/// @return false if it found one in no definition.
[[nodiscard]] bool sortByDefinition(const std::vector<UndefinedName>& found,
                                    const std::map<std::string, std::size_t, std::less<>>& index,
                                    std::vector<DefinitionBuilt>& into, bool truth);

/// @brief Puts what a build found in the order of the definitions it is in, each one's in the order found: a build
/// compiles a function a view calls when the view runs, before its turn, and a build in part compiles fewer, so only
/// this order is the same in both.
/// @param machine The build's machine.
/// @param found What it found.
void sortByDefinitionOrder(const Machine& machine, std::vector<UndefinedName>& found);

/// @brief The tree's places a definition gave, as JSON pointers: `/section/member`, or `/key` (`/root`).
/// @param definition The definition.
/// @param places Gets them.
void addPlacesGiven(const DefinitionBuilt& definition, std::vector<std::string>& places);

/// @brief A number no other build has: a record's serial.
/// @return It.
[[nodiscard]] std::uint64_t nextBuildSerial();

/// @brief Counts builds in this thread, for the tests: see rebuildStatistics().
/// @param whole It ran every definition.
/// @param compiled The definitions it compiled.
void countBuild(bool whole, std::size_t compiled);

/// @brief The word that starts a form's text: `defn` for `(defn f ...)`.
/// @param text The text.
/// @return It, or "" if the text doesn't start with a form that has one.
std::string headOf(std::string_view text);

/// @brief Whether a change of a definition of this kind may change what any other means: a macro, a hook, an advice,
/// and what isn't a definition.
/// @param kind Its form's word.
/// @return true if so.
bool reachesAnywhere(std::string_view kind);

/// @brief Marks the entries whose text names one of some names, which no record's words hold: a name that came, in the
/// earlier version's record, or one that went, in the later's (entryWords() keeps only the entries of its version).
/// @param entries The entries.
/// @param words The names.
/// @param marked Each entry's mark, set for those that name one.
/// @param found Gets the names of those it marked.
void markNaming(const std::vector<Entry>& entries, const std::set<std::string, std::less<>>& words,
                std::vector<bool>& marked, std::vector<std::string>& found);

/// @brief Whether an entry is as it was: the same text, from the same file and author.
/// @tparam Earlier What has the earlier version's entry: an Entry, or a DefinitionBuilt of the record.
/// @param old It, or nullptr if the earlier version had none.
/// @param entry The entry.
/// @return Whether it is.
template <typename Earlier> bool unchangedEntry(const Earlier* old, const Entry& entry) {
	return old && old->text == entry.text && old->file == entry.file && old->author == entry.author;
}

/// @brief Counts a build changed in place, for the tests: see rebuildStatistics().
/// @param definedAgain The definitions it defined again.
void countRedefinition(std::size_t definedAgain);

} // namespace affresco::lisp
