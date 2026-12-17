#pragma once

/// @file
/// format::MorphKeys: the morph key of every panel built from a document, the label Morph matches what was on
/// screen before a change with what is there after it (Panel::setMorphKey()). A key is a label for drawing only: the
/// reconciler's own matching, focus and every result stay what they are without it, and keys never leave the process.
///
/// The rules, the first that applies:
/// 1. **An author's id:** a node with an id, outside any repeat's row or component's instance: "id:" and the id.
/// 2. **A keyed row:** a repeat's row with "key": where the repeat is written, and the key as compact JSON.
/// 3. **An item identity:** a row without "key" whose item is an object with a text or number "id", or without one,
///    a text or number "ref": where the repeat is written, and that id or ref.
/// 4. **Inside a row or an instance:** the parent's key, the node's place in its "children", its row number and its
///    type, so the key of a node inside a row or an instance follows from the row's key and the path inside it.
/// 5. **Anything else:** the parent's key, the node's type, and its number among its siblings of that type that
///    have no key of rules 1 to 3.
///
/// "Where the repeat is written" (MorphSource::address) is the same for every instance of a template: a node's place
/// in the document, without the row numbers of the repeats around it; inside a component's instance, its place in
/// the component's node. Two columns that repeat one card template give a card the same key: it can move from one to
/// the other. A key may appear twice in one tree; whoever matches keys counts them and leaves a repeated one alone.

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include <affresco/core/Json.hpp>

namespace affresco::format {

/// The first value of a stable 64-bit hash (FNV-1a's offset basis), an address with nothing before it.
inline constexpr std::uint64_t morphSeed = 0xcbf29ce484222325ULL;

/// Folds text into a stable 64-bit hash (FNV-1a): the same on every standard library and platform, unlike
/// std::hash.
/// @param hash The hash so far (morphSeed to start).
/// @param text The text.
/// @return The new hash.
[[nodiscard]] std::uint64_t morphHash(std::uint64_t hash, std::string_view text) noexcept;
/// Folds a number into a stable 64-bit hash (FNV-1a over its eight bytes, lowest first).
/// @param hash The hash so far.
/// @param number The number.
/// @return The new hash.
[[nodiscard]] std::uint64_t morphHash(std::uint64_t hash, std::uint64_t number) noexcept;

/// The address of one element of a node's "children".
/// @param parent The address its parent's children are made from (MorphSource::inner).
/// @param element Its place in "children".
/// @return The address.
[[nodiscard]] std::uint64_t morphChildAddress(std::uint64_t parent, std::size_t element) noexcept;
/// The address a component's node starts from, the same for every use of it.
/// @param component The component's name.
/// @return The address.
[[nodiscard]] std::uint64_t morphComponentAddress(std::string_view component) noexcept;
/// The address and the key of a node outside "children" that has a name: a screen an outlet shows
/// ("screens.<name>"), an overlay ("overlays.<name>").
/// @param place Its place.
/// @return The address, also its key: never 0.
[[nodiscard]] std::uint64_t morphPlaceKey(std::string_view place) noexcept;
/// Rule 1: the key of a node with an author's id.
/// @param id The id, evaluated.
/// @return The key, never 0.
[[nodiscard]] std::uint64_t morphIdKey(std::string_view id) noexcept;
/// Rule 2: the key of a keyed repeat's row.
/// @param address Where the repeat is written.
/// @param key The row's key, evaluated (not null).
/// @return The key, never 0.
[[nodiscard]] std::uint64_t morphRowKey(std::uint64_t address, const json& key);
/// Rule 3: the item identity of a row without "key": its item's own "id", when the item is an object whose "id" is
/// text or a number, else its "ref" when that is. Only those two name an item: a field such as "key" doesn't.
/// @param address Where the repeat is written.
/// @param item The row's item.
/// @return The key, or 0 if the item has no such id or ref.
[[nodiscard]] std::uint64_t morphItemIdentity(std::uint64_t address, const json& item);

/// What a node's morph key is made from, worked out by the builder for each instance (Item::morph), and kept with its
/// panel (Record::morph) so the keys of a list of children can be worked out again when a row moves among them.
struct MorphSource {
	std::uint64_t address = 0; ///< Where its node is written: the same for every instance of it.
	std::uint64_t inner = 0;   ///< What its children's addresses are made from: address, or its component's.
	std::uint64_t own = 0;     ///< A key of its own: a keyed row's, an item identity, a named place's (0: none).
	std::size_t element = 0;   ///< Its place in its parent's "children".
	std::size_t row = 0;       ///< Its number in its repeat (0 when it isn't a row).
	bool repeated = false;     ///< It is a repeat's row.
	bool instance = false;     ///< It is a component's instance (a "use").
	bool written = false;      ///< An id it has is its author's own: it isn't a row, and an instance's is the use's.
	bool inside = false;       ///< It lies inside a row or an instance (MorphSiblings::framed() of its list).

	/// Whether its children lie inside a row or an instance, where rule 4 keys them by their path.
	/// @return true if they do.
	[[nodiscard]] bool framed() const noexcept { return inside || repeated || instance; }
};

/// Works out the morph keys of one list of children, in order: rule 5 numbers the siblings of each type.
///
/// Invariants: next() is called once per child, in the children's order. The types it is given outlive it (they are
/// the compiled nodes' or the records'). Main thread only.
class MorphSiblings {
public:
	/// The keys of a panel's children.
	/// @param parent The panel's morph key.
	/// @param framed Whether its children lie inside a row or an instance (MorphSource::framed()).
	MorphSiblings(std::uint64_t parent, bool framed) noexcept : parent_(parent), framed_(framed) {}

	/// Whether the children lie inside a row or an instance.
	/// @return true if they do.
	[[nodiscard]] bool framed() const noexcept { return framed_; }
	/// The key of the next child, which rule 5 then counts among its type if that rule gave it.
	/// @param source What its key is made from.
	/// @param type Its panel's type; outlives this object.
	/// @param id Its id, evaluated ("" for none).
	/// @return The key, never 0.
	[[nodiscard]] std::uint64_t next(const MorphSource& source, std::string_view type, std::string_view id);

private:
	std::uint64_t parent_; ///< The panel's key.
	bool framed_;          ///< See framed().
	/// How many children of each type rule 5 numbered so far; a list holds few types, so a search is fast.
	std::vector<std::pair<std::string_view, std::uint64_t>> counts_;
};

} // namespace affresco::format
