#pragma once

/// @file
/// The one table of def-forms: the words a program's top level is written with (`defscreen`, `defstate`, `defn`).
/// It is here, below the language, because the notation's reader and writer need to know these words too; every other
/// module goes through `affresco/lisp/DefForms.hpp`, the language's own door to it.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace affresco::notation {

/// What a program makes when it is built.
enum class DocumentKind : std::uint8_t {
	Screen,        ///< An interface: what a client shows.
	Server,        ///< A server: what it keeps, answers and does.
	Infrastructure ///< Where a server runs.
};

/// Kinds of document, any number of them.
class DocumentKinds {
public:
	/// None.
	constexpr DocumentKinds() noexcept = default;
	/// One: a kind is a set of one. @param kind It.
	// NOLINTNEXTLINE(google-explicit-constructor,misc-explicit-constructor,cppcoreguidelines-explicit-constructor)
	constexpr DocumentKinds(DocumentKind kind) noexcept
	    : bits_(static_cast<std::uint8_t>(1U << static_cast<unsigned>(kind))) {}
	/// Tells whether a kind is among them. @param kind It. @return true if it is.
	[[nodiscard]] constexpr bool contains(DocumentKind kind) const noexcept { return meets(DocumentKinds(kind)); }
	/// Tells whether another set shares a kind with this one. @param other It. @return true if it does.
	[[nodiscard]] constexpr bool meets(DocumentKinds other) const noexcept { return (bits_ & other.bits_) != 0; }
	/// The kinds of two sets. @param left One. @param right The other. @return Both.
	friend constexpr DocumentKinds operator|(DocumentKinds left, DocumentKinds right) noexcept {
		left.bits_ = static_cast<std::uint8_t>(left.bits_ | right.bits_);
		return left;
	}

private:
	std::uint8_t bits_ = 0; ///< A bit for each.
};

/// Every kind of document: the words that mean the same in all of them (`defn`).
inline constexpr DocumentKinds everyDocument =
    DocumentKinds(DocumentKind::Screen) | DocumentKind::Server | DocumentKind::Infrastructure;

/// How a definition's address is read from its form.
enum class DefAddress : std::uint8_t {
	Name, ///< The name it takes, after its prefix if it has one: `save`, `state.query`.
	Key,  ///< The form's head and the key it takes: `defkey ctrl+k`.
	Words ///< The form's head and the words it joins: `add-hook after-save tidy`.
};

/// What a form defines that code runs or reads.
enum class DefRuns : std::uint8_t {
	Nothing,  ///< Nothing: it only builds a part of the document, or joins what others define.
	Function, ///< A function, which code calls.
	View,     ///< A function that builds a part of a view.
	Macro,    ///< A macro.
	Value     ///< A value, which code reads.
};

/// What a form takes after its name. The docstring comes first, but in a form with DefTakes::valueFirst; then the
/// options, then the arguments' vector and the body.
struct DefTakes {
	bool doc = true;         ///< A docstring, which may be left out.
	bool valueFirst = false; ///< A value right after the name, before the docstring: `(defstate query "" "...")`.
	bool value = false;      ///< One value, last: `(defstyle card {...})`.
	bool options = false;    ///< `:key value` pairs, any, which its part of the document keeps.
	bool arguments = false;  ///< A vector of arguments, then the body of a function.
	bool data = false;       ///< What comes after the name is data, as a screen's nodes are, where only `~` runs.
};

/// How a definition of a feature is named, so that it can't take another's name.
enum class DefFeatureName : std::uint8_t {
	Dashed,  ///< `<feature>-<word>`.
	Dotted,  ///< `<feature>.<word>`.
	Feature, ///< `<feature>`, and nothing more.
	Written  ///< As the form wants it: a key, the words a hook joins.
};

/// What an editor shows a defined name as.
enum class DefColour : std::uint8_t {
	Function, ///< A function's name.
	Macro,    ///< A macro's name.
	Variable, ///< A name something reads.
	Type      ///< The name of a kind of thing: a component, a model.
};

/// One word a program's top level is written with.
///
/// The texts and spans of one must last as long as the program: a module keeps its forms in a constant table.
struct DefForm {
	std::string_view name;                          ///< The word: "defstate".
	std::string_view owner;                         ///< The module that gives it: "lisp".
	std::string_view sentence;                      ///< What it defines, in one sentence a person can read.
	DocumentKinds documents = DocumentKind::Screen; ///< The kinds of document it goes in.
	std::string_view
	    section{}; ///< The section of the document it builds a member of ("state"); "" for none, or several.
	std::string_view prefix{}; ///< What comes before the name in its address, without the dot ("state"); "" for none.
	bool dotted = false;       ///< Whether its name may have dots, which group it: `(defcomponent lens.board ...)`.
	DefAddress address = DefAddress::Name;             ///< How its address is read.
	DefRuns runs = DefRuns::Nothing;                   ///< What it defines that code runs or reads.
	DefTakes takes = {};                               ///< What it takes after the name.
	std::span<const std::string_view> conditions = {}; ///< Of its options, those worked out by the running document, as
	                                                   ///< a `~form` is: `:when (= it.table viewer.table)`.
	std::size_t leastItems = 3;                        ///< The fewest items of a whole form, its head among them.
	bool namesDocument = false; ///< A program that holds one is a document of that kind (`defserver`), and its options
	                            ///< are the document's own top level.
	DefFeatureName inFeature = DefFeatureName::Dashed; ///< How a feature names one.
	std::string_view notInFeature{};                   ///< Why a feature can't hold one, or "" if it can.
	std::size_t indent = 2;                            ///< How far the lines after its first go in.
	DefColour colour = DefColour::Variable;            ///< What an editor shows its name as.
};

/// The def-form a word is, in any kind of document. Safe on any thread; it allocates nothing.
/// @param word The word.
/// @return It, for good; the first registered if several kinds of document have one of that name; nullptr if the word
/// is none.
[[nodiscard]] const DefForm* defForm(std::string_view word) noexcept;

/// The def-form a word is in one kind of document. Safe on any thread; it allocates nothing.
/// @param word The word.
/// @param document The kind of document.
/// @return It, for good; nullptr if the word is none, or goes in other kinds of document only (defForm(word)).
[[nodiscard]] const DefForm* defForm(std::string_view word, DocumentKind document) noexcept;

/// Every def-form, in the order registered: the language's first.
/// @return Them.
[[nodiscard]] std::vector<const DefForm*> defForms();

/// Adds a module's def-forms, once, as the program starts and before it reads any program. The same forms again
/// change nothing, so that a module's own "add my words" may be called by everything that needs it.
/// @param forms The forms, from a constant table: they are kept, not copied.
/// @throws std::logic_error If one has no sentence or no owner, isn't a plain word, takes arguments but defines no
/// code, is in a kind of document that already has that word, has another address than the same word elsewhere, or
/// there are too many. Nothing is added then.
void registerDefForms(std::span<const DefForm> forms);

} // namespace affresco::notation
