#pragma once

/// @file
/// The inference behind format::Shape (Shapes.hpp), in plain steps the collection finder (Collections.cpp) puts
/// together: the kind and the fields' types of a list of items (Infer.cpp), the roles its fields play (Roles.cpp),
/// the field that groups it by an outer list (Groups.cpp), and the data records its items are (Records.cpp). Each
/// step reads values only: none evaluates the document or changes the runtime.

#include "affresco/document/Shapes.hpp"

#include <affresco/data/Model.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace affresco::data {
class Store;
} // namespace affresco::data

namespace affresco::format {
class DataLayer;
} // namespace affresco::format

namespace affresco::format::shapes {

/// The most items the inference reads to type a collection's fields and to resolve its records.
inline constexpr std::size_t sampleSize = 200;
/// The most fields the inference types, the first seen: items with more are the app's own business, not a shape's.
inline constexpr std::size_t mostFields = 256;

/// What declares the types of a collection's fields, besides their values: the strongest evidence first.
struct Evidence {
	const data::Model* model = nullptr; ///< The data model of the records its items are, or nullptr.
	const json* itemType = nullptr;     ///< The `stateTypes` type of its items, or nullptr.
};

/// A field, typed, and whether a model or a type declared its type (a role's ties go to a declared type).
struct TypedField {
	ShapeField field{};    ///< The field.
	bool declared = false; ///< Whether its type comes from a model or a `stateTypes` type, not from its values.
};

/* Infer.cpp */

/// Tells whether a text names a picture: an `asset:` name, a data image, or a path with an image's extension.
/// @param text The text.
/// @return Whether it does.
[[nodiscard]] bool isImageText(std::string_view text);
/// Tells whether a text is an ISO 8601 date, "YYYY-MM-DD".
/// @param text The text.
/// @return Whether it is.
[[nodiscard]] bool isDateText(std::string_view text) noexcept;
/// Tells whether a text is an ISO 8601 date with a time, "YYYY-MM-DDTHH:MM...".
/// @param text The text.
/// @return Whether it is.
[[nodiscard]] bool isDateTimeText(std::string_view text) noexcept;
/// Tells whether a list of items is a collection: objects, or numbers (a series).
/// @param items The items.
/// @return Whether it holds at least one item and every one is an object, or every one a number.
[[nodiscard]] bool isCollection(const json& items);
/// Tells whether a list of items is the app's commands, not a collection: every item is a separator, an item of a
/// menu or a bar (it runs an action, `run`, or opens a `submenu`), a command of the `commands` variable or a key of
/// the `keybindings` variable, or holds them (a menu of a bar, whose `items` are such, or a match of a palette, whose
/// `item` is one), or is an entry that does nothing of its own (a title and only an entry's fields, as a disabled
/// entry or a dialog's button that closes it), and one of them acts. Reads the first sampleSize items.
/// @param items The items.
/// @return Whether they are.
[[nodiscard]] bool isCommandList(const json& items);
/// The fields of a collection's items and their types, from the evidence, then from the values of the first
/// sampleSize items. At most mostFields of them.
/// @param items The items (objects; others are skipped).
/// @param evidence What declares their types.
/// @return The fields, in first-seen order, with no role yet; at most mostFields.
[[nodiscard]] std::vector<TypedField> fieldsOf(const json& items, const Evidence& evidence);
/// What a collection holds, as a whole, from its items and its fields: numbers, or a number by an axis (besides the
/// fields the data store writes, id, created and updated), are a series; items with children a tree; else records.
/// @param items The items.
/// @param fields Their fields (fieldsOf()).
/// @return Its kind.
[[nodiscard]] ShapeKind kindOf(const json& items, std::span<const TypedField> fields);

/* Roles.cpp */

/// Registers the format's roles' matchers (Shapes.hpp, shapeRoles): their names and their types.
/// @param shapes The registry.
void registerBuiltInRoles(Shapes& shapes);
/// Gives each role known to the registry the field that plays it best, at most one field per role and one role per
/// field. Types beat names; ties go to a declared type, then to the stronger name match, then to the first field.
/// @param shapes The registry.
/// @param fields The fields; get their roles.
/// @return Role to field.
[[nodiscard]] std::map<std::string, std::string, std::less<>> assignRoles(const Shapes& shapes,
                                                                          std::vector<TypedField>& fields);

/* Groups.cpp */

/// One row of an outer list, and the items of the inner list it holds.
struct OuterRow {
	json item{};                ///< The outer row's item.
	std::size_t index = 0;      ///< Its number.
	json inner = json::array(); ///< The items of the inner list in it.
};

/// The field of the inner items equal, on every inner item, to its outer row's item, or its `id`, `key`, `name` or
/// `value`, or its number; at least two outer rows must hold inner items.
/// @param rows The outer rows, in order.
/// @return The field, or std::nullopt if none is.
[[nodiscard]] std::optional<std::string> groupField(std::span<const OuterRow> rows);
/// The labels of an outer list's rows: the value of the field playing the title role, else the item itself.
/// @param rows The outer rows.
/// @param title The outer items' title field; empty for none.
/// @return One label per row.
[[nodiscard]] std::vector<std::string> groupLabels(std::span<const OuterRow> rows, std::string_view title);

/* Identity.cpp */

/// An item's id, as the store keys records.
/// @param item The item.
/// @param identity Its identity field.
/// @return The id, or std::nullopt if it has none.
[[nodiscard]] std::optional<std::string> idOf(const json& item, std::string_view identity);
/// What identifies a collection's items: "id" or "ref" when the sampled items have it, else the repeat's key as
/// written.
/// @param items The items.
/// @param key The repeat's `key` as written; empty for none.
/// @return The identity, or empty for none.
[[nodiscard]] std::string identityOf(const json& items, std::string_view key);

/* Records.cpp */

/// The records one inference reads, each once: a screen's collections often show the same ones. Those the data layer
/// holds as the store has them now are taken from it; the others are read from the store.
class Records {
public:
	/// Reads the records of a runtime.
	/// @param data Its data layer; outlives the reader.
	/// @param store Its store (DataLayer::store()); outlives the reader.
	Records(const DataLayer& data, const data::Store& store) : data_(data), store_(store) {}
	/// A record, as screens read it (data::Record::toJson()).
	/// @param collection Its data collection.
	/// @param id Its id.
	/// @return It, or nullptr if the collection holds none with that id; valid while the reader lives.
	[[nodiscard]] const json* get(const std::string& collection, const std::string& id);
	/// Reads the records of a collection with some ids, those not read yet: from the data layer's, else a query for
	/// many.
	/// @param collection The data collection.
	/// @param ids The ids.
	void read(const std::string& collection, std::span<const std::string> ids);
	/// The store read.
	/// @return It.
	[[nodiscard]] const data::Store& store() const noexcept { return store_; }

private:
	/// Reads records from the store, a query for many.
	/// @param collection The data collection.
	/// @param ids Their ids, none read yet.
	void readStored(const std::string& collection, const std::unordered_set<std::string_view>& ids);

	const DataLayer& data_;                                                     ///< The data layer.
	const data::Store& store_;                                                  ///< The records.
	std::map<std::pair<std::string, std::string>, std::optional<json>> read_{}; ///< By collection and id.
};

/// Tells whether an item agrees with a record: every field they share but the identity is equal. An item is a
/// record's when exactly one data collection holds a record with its id and the two agree.
/// @param item The item.
/// @param record The record, as screens read it.
/// @param identity The item's identity field.
/// @return Whether it does.
[[nodiscard]] bool agreesWithRecord(const json& item, const json& record, std::string_view identity);

/// The data collection whose records a collection's items are: the one, for every sampled item with an identity,
/// holding exactly one record with that id whose fields shared with the item are equal.
/// @param records The records.
/// @param items The items.
/// @param identity Their identity ("id" or "ref"; any other resolves nothing).
/// @return The collection, or empty if they are none's or not all the same one's.
[[nodiscard]] std::string recordCollection(Records& records, const json& items, std::string_view identity);
/// The items merged with their records: each item's fields, then its record's other fields.
/// @param records The records.
/// @param items The items; get the records' fields.
/// @param collection The data collection (recordCollection()).
/// @param identity The items' identity.
void mergeRecords(Records& records, json& items, const std::string& collection, std::string_view identity);

/* Roles.cpp: the roles of what rows draw */

/// The roles a repeated node's rows play by what they draw, for a collection whose fields name no title and no image
/// ("as the app shows it"): the first text a row shows that changes with it is its title, and the first image that
/// does its image (a named image, `source`, as the object `{source}`). The row is read as written, depth first: a
/// node shown for some rows only is read for its children, and one that repeats, uses a component or is drawn
/// elsewhere is left out.
/// @param node The repeated node, as written.
/// @return Role to the value to evaluate in a row's variables: an expression (`{"title": "{{'Slide ' + (i + 1)}}"}`),
/// an operator as a program writes it, or an object of them; empty when it draws neither.
[[nodiscard]] json viewRoles(const json& node);
/// The text a role read from what rows draw is named by (viewRoles()), the field its items hold its value in: the
/// expression, or the operator written inside `{{ }}`.
/// @param value The role's value.
/// @return The text, which always holds `{{`.
[[nodiscard]] std::string viewRoleText(const json& value);

/* Roles.cpp: what a collection written out item by item holds */

/// What a node written out as one of a collection's items holds (writtenItem()).
struct WrittenItem {
	json fields = json::object(); ///< Field to the value to evaluate in its parent's variables.
	bool acts = false;            ///< Whether it runs something of its own when used (a handler, `onClick`).
};

/// The item a node written out as one of a collection's items is: for a component's use, its `with` values (but its
/// handlers); else the texts and the picture it draws, in order: the first text as `title`, the second as
/// `description`, the first image as `image` (a named image as the object `{source}`). It acts when it, or the root of
/// the component it uses, has a handler.
/// @param node The node, as written.
/// @param document The document it is written in, for the component it uses (or the installed library's).
/// @return The values to evaluate, and whether it acts.
[[nodiscard]] WrittenItem writtenItem(const json& node, const json& document);
/// Gives the fields of a collection written out (Shape::written) that writtenItem() names after a role that role, when
/// no other field plays it.
/// @param shape The collection's shape.
void nameWrittenRoles(Shape& shape);
/// Tells whether an item written out is one of the app's commands: it acts (writtenItem()) and holds no more than an
/// entry of a menu or a bar does: a title, an icon and whether it is on.
/// @param item The item, evaluated.
/// @param acts Whether its node acts.
/// @return Whether it is.
[[nodiscard]] bool isCommandItem(const json& item, bool acts);

} // namespace affresco::format::shapes
