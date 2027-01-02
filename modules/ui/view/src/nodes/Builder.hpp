#pragma once

/// @file
/// format::Builder: what a node's children are once "use", "repeat", "with", "let", "check", styles and "when"
/// are applied, from nodes compiled once per version of the document.

#include "CompiledCache.hpp"
#include "ItemFilter.hpp"
#include "Record.hpp"
#include "ScopeLayers.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

struct ViewEngine;

/// Turns the nodes of the document into the nodes to build: components instantiated, styles merged, repeats
/// expanded, variables scoped and "when" decided. It creates no panels.
///
/// Each node comes compiled from its CompiledCache (compiler()), once per version of the document. Invariants: it
/// never changes the document. Callers: the reconciler and the children lists (expand(), scoped(), values(),
/// compiler()) and the properties subsystem (compiler().withStyles() for state blocks). Main thread only.
class Builder {
public:
	/// A builder for an engine's document.
	/// @param engine The runtime; outlives this object.
	explicit Builder(ViewEngine& engine) : engine_(engine), compiler_(engine), layers_(engine) {}

	/// The nodes of the document compiled for its current version.
	/// @return The cache, owned by the builder.
	[[nodiscard]] const CompiledCache& compiler() const noexcept { return compiler_; }

	/// The values of a node an update evaluates, placed as CompiledProperty::evaluated says.
	/// @param node The compiled node.
	/// @param locals Its variables.
	/// @param path Its place, for errors.
	/// @return The values.
	/// @throws DocumentError If one is invalid.
	[[nodiscard]] std::vector<json> values(const CompiledNode& node, const Scope& locals,
	                                       const std::string& path) const;
	/// Narrows a `list`, `table` or `tree` node's evaluated `items` by its `filter` (ItemFilter); any other node's
	/// values are left as they are.
	/// @param node The node; one without a filter is left as it is.
	/// @param context What its values are evaluated in.
	/// @param path Its place, for errors.
	/// @param values Its values (values()); its items get narrowed.
	/// @throws DocumentError If the filter can't be evaluated.
	void narrowItems(const CompiledNode& node, const Context& context, const std::string& path,
	                 std::vector<json>& values) const;
	/// Expands "use", "repeat", "with", "let", "check", dynamic styles and "when" into the children to build.
	/// @param children The "children" array.
	/// @param locals The parent's variables.
	/// @param path Its place, for errors.
	/// @param state Gets each child's instances and where its list lies, for the children lists (nullptr: none).
	/// @param address What the children's morph addresses are made from: the parent's MorphSource::inner.
	/// @param parent The node the children are of, whose `filter` narrows its repeats' rows, or nullptr.
	/// @return The children, each with what its morph key is made from (Item::morph).
	[[nodiscard]] std::vector<Item> expand(const json& children, const SharedScope& locals, const std::string& path,
	                                       ListState* state = nullptr, std::uint64_t address = 0,
	                                       const CompiledNode* parent = nullptr) const;

	/// Builds one row of a repeat again, or a new one: its key, variables, node and "when", recording what they
	/// read into the row and the running read set.
	/// @param entry The repeat's child (ListEntry::placed); its morph source gives the row's (ListEntry::morph).
	/// @param number The row's number.
	/// @param item The row's item.
	/// @param row Gets the row: its scope, key, reads and whether its "when" holds and its filter shows it.
	/// @return The instance to build, or std::nullopt while its "when" doesn't hold or its filter hides it
	/// (ListEntry::filter).
	/// @throws DocumentError If it can't be built.
	[[nodiscard]] std::optional<Item> row(const ListEntry& entry, std::size_t number, const json& item,
	                                      ListRow& row) const;
	/// The variables and the final node of one built instance: "with", "let", "check", dynamic style; not
	/// tracked (what they read goes to the reads being recorded).
	/// @param node The compiled node.
	/// @param scope Its variables so far; gets the new ones.
	/// @param at Its place, for errors.
	/// @return The node, with a dynamic style merged.
	[[nodiscard]] CompiledRef scoped(const CompiledRef& node, SharedScope& scope, const std::string& at) const;
	/// A repeat's items as the builder reads them, without building any, for a view that shows them another way (the
	/// lens layer): what the list reads, its items' contents included, goes to the reads being collected.
	/// @param repeat The repeat.
	/// @param locals The variables in scope.
	/// @param at Its place, for errors.
	/// @param place Set to where the list lies in the state, or in a data model, when it lies there.
	/// @param marked Gets the parts of the list another device wrote (DeviceMarks).
	/// @return The items.
	/// @throws DocumentError If the list can't be read.
	[[nodiscard]] json itemsOf(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
	                           std::optional<ItemPlace>& place, MarkedParts& marked) const;
	/// The variables of a repeat's row, as the builder gives them: its item and its number, and where the item lies.
	/// @param repeat The repeat.
	/// @param locals The parent's variables.
	/// @param place Where the list lies (listPlace()), or nullptr.
	/// @param item The item.
	/// @param number Its number.
	/// @param marked The parts of the list another device wrote, when it lies nowhere (itemsOf()).
	/// @return The scope.
	[[nodiscard]] static SharedScope rowVariables(const CompiledRepeat& repeat, const SharedScope& locals,
	                                              const ItemPlace* place, const json& item, std::size_t number,
	                                              const MarkedParts& marked);

private:
	/// The list a "repeat" goes over.
	/// @param repeat The node's "repeat", compiled.
	/// @param locals The variables.
	/// @param at The node's place, for errors.
	/// @param marked Gets the parts of the list another device wrote.
	/// @return The list, or null to build nothing.
	/// @throws DocumentError If it isn't a list.
	[[nodiscard]] json repeated(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
	                            MarkedParts& marked) const;
	/// The list a "repeat" goes over, a data model's rows or repeated(), and records what it read.
	/// @param repeat The node's "repeat", compiled.
	/// @param locals The variables.
	/// @param at The node's place, for errors.
	/// @param place Gets where the list lies, if its items lie in the state or in a model.
	/// @param marked Gets the parts of the list another device wrote.
	/// @return The list, or null to build nothing.
	/// @throws DocumentError If it isn't a list, or names no registered model.
	[[nodiscard]] json listOf(const CompiledRepeat& repeat, const Scope& locals, const std::string& at,
	                          std::optional<ItemPlace>& place, MarkedParts& marked) const;
	/// A data model's rows, for a "repeat" over "models.<name>" (listOf()), read for their shape only.
	/// @param name The model.
	/// @param at The node's place, for errors.
	/// @param place Gets where the rows lie.
	/// @return The rows.
	/// @throws DocumentError If no model of that name is registered.
	[[nodiscard]] json modelRows(std::string_view name, const std::string& at, std::optional<ItemPlace>& place) const;
	/// Adds the instances of one child: one, or one per item of its "repeat".
	/// @param node The child, compiled.
	/// @param locals The parent's variables.
	/// @param at The child's place, for errors.
	/// @param items Gets the instances whose "when" holds.
	/// @param entry Gets the instances and where the list lies (nullptr: none).
	/// @param source What the child's morph keys are made from, before its rows'.
	/// @param parent The node it is a child of, or nullptr (its `filter` narrows a repeat's rows).
	void instances(const CompiledRef& node, const SharedScope& locals, const std::string& at, std::vector<Item>& items,
	               ListEntry* entry, const MorphSource& source, const CompiledNode* parent) const;
	/// Adds the instances of a child with a "repeat": one per item of its list (instances()).
	/// @param node The child, compiled.
	/// @param locals The parent's variables.
	/// @param at The child's place, for errors.
	/// @param items Gets the instances whose "when" holds.
	/// @param entry Gets the instances and where the list lies (nullptr: none).
	/// @param source What the child's morph keys are made from, before its rows'.
	/// @param parent The node it is a child of, or nullptr: its `filter` applies when the child has none.
	void repeated(const CompiledRef& node, const SharedScope& locals, const std::string& at, std::vector<Item>& items,
	              ListEntry* entry, const MorphSource& source, const CompiledNode* parent) const;
	/// The filter of a repeat's rows: its own `filter`, else its parent's, evaluated (what it reads is recorded).
	/// @param node The repeated child.
	/// @param parent Its parent, or nullptr.
	/// @param locals The parent's variables.
	/// @param at The child's place, for errors.
	/// @param list The rows' items: the roles of their fields.
	/// @return The filter, or std::nullopt with none or an empty text.
	/// @throws DocumentError If the filter can't be evaluated.
	[[nodiscard]] std::optional<ItemFilter> rowFilter(const CompiledNode& node, const CompiledNode* parent,
	                                                  const Scope& locals, const std::string& at,
	                                                  const json& list) const;
	/// Whether a filter shows a row's item, recording that the row read its item: a change inside the item filters
	/// it again. A hidden row is kept, like one whose "when" doesn't hold.
	/// @param filter The filter, or nullptr: every row is shown.
	/// @param item The item.
	/// @param scope The row's variables (where its item lies).
	/// @param row Gets its scope and reads when hidden, the read of its item either way (nullptr: none).
	/// @return Whether it is shown.
	[[nodiscard]] bool shows(const ItemFilter* filter, const json& item, const SharedScope& scope, ListRow* row) const;
	/// Adds one instance if its "when" holds: its key, then its variables and node (scoped()).
	/// @param node The child, compiled.
	/// @param scope Its variables so far.
	/// @param where Its place.
	/// @param key The repeat's key, or nullptr.
	/// @param items Gets it.
	/// @param row Gets it as a row, and what it read (nullptr: none).
	/// @param source What its morph key is made from; a keyed row's own key (rule 2) is added here.
	void instance(const CompiledRef& node, SharedScope scope, std::string where, const Binding* key,
	              std::vector<Item>& items, ListRow* row, MorphSource source) const;
	/// Works out the "with" and "let" variables of an instance.
	/// @param node The node.
	/// @param layer Gets them, and which parts of them another device wrote.
	/// @param at Its place, for errors.
	void variables(const CompiledNode& node, Scope& layer, const std::string& at) const;
	/// The "check" variables of an instance: value, valid and error.
	/// @param node The node.
	/// @param layer The instance's variables so far; gets the new ones.
	/// @param at Its place, for errors.
	void check(const json& node, Scope& layer, const std::string& at) const;
	/// scoped(), its variables tracked as a layer when the node's are (ScopeLayers::tracked()): what they read
	/// goes to the layer, not to the reads being recorded.
	/// @param node The compiled node.
	/// @param scope Its variables so far; gets the new ones.
	/// @param at Its place, for errors.
	/// @param reads Gets what the layer's variables read (nullptr: not tracked, as scoped()).
	/// @return The node, with a dynamic style merged.
	[[nodiscard]] CompiledRef scoped(const CompiledRef& node, SharedScope& scope, const std::string& at,
	                                 LayerReads* reads) const;

	ViewEngine& engine_;         ///< The runtime.
	CompiledCache compiler_;     ///< The nodes compiled for the current version.
	mutable ScopeLayers layers_; ///< The tracked layers of the scopes it builds (building makes them).
};

} // namespace affresco::format
