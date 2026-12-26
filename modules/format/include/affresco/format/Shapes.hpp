#pragma once

/// @file
/// format::Shape: what a collection of an app holds (records with a title, a date, a status, ...; a series; a tree),
/// inferred from the document and its data, and the roles registry that names its fields' meanings. A collection is
/// a `repeat` whose items are objects, a chain of repeats ending in one, or a `list`, `table` or `tree` node's
/// items; its shape is computed on demand (Runtime::collections()), never on an ordinary update. The node key `shape`
/// corrects it (SCREEN_FORMAT.md, "Every type"). Lenses show a collection another way from its shape: a person's
/// view, never a change to the document.

#include "affresco/core/Json.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

/// What a collection holds, as a whole.
enum class ShapeKind : std::uint8_t {
	Records, ///< Objects with at least one scalar field.
	Series,  ///< Numbers, or objects with one date or index and one number (`{day, kwh}`, `{date, value}`).
	Tree     ///< Objects with a `children` list, a `tree` node's items, or `pathTree` items.
};

/// The type of a field of a collection's items, from the strongest evidence: a data model's declared type, a
/// `stateTypes` schema, then the values of a sample of the items.
enum class ShapeFieldType : std::uint8_t {
	Text,      ///< Text.
	Number,    ///< A number with a fraction.
	Integer,   ///< A whole number.
	Boolean,   ///< true or false.
	Date,      ///< A date (`isDate` on every value).
	DateTime,  ///< A date and a time: a date with a time, or a large integer in a field named like a time.
	Enum,      ///< One of few values, repeated (ShapeField::values).
	Reference, ///< Another record's id.
	List,      ///< A list.
	Object,    ///< An object.
	Image      ///< A picture: an `asset:` name, a data image, or a path with an image's extension.
};

/// One field of a collection's items.
struct ShapeField {
	std::string name{};                         ///< Its key in the items.
	ShapeFieldType type = ShapeFieldType::Text; ///< Its type.
	std::vector<json> values{};                 ///< For an Enum, its values (at most maxEnumValues); else empty.
	std::string role{};                         ///< The role it plays ("title", "date", ...); empty for none.

	/// The most values an Enum field lists.
	static constexpr std::size_t maxEnumValues = 32;
};

/// How a collection is grouped by an outer repeat: a board's columns, say.
struct ShapeGroup {
	std::string field{};               ///< The item field whose value is the outer row (or its id, key or name).
	std::vector<std::string> labels{}; ///< The outer rows' titles, in order.
};

/// What a collection holds: its kind, its fields and their roles, and where it is written.
struct Shape {
	ShapeKind kind = ShapeKind::Records; ///< What it holds, as a whole.
	std::size_t count = 0;               ///< How many items it holds now.
	std::vector<ShapeField> fields{};    ///< Its items' fields, in first-seen order.
	/// Role to the field that plays it ("date" → "due"), or to the `shape` override's expression for it, as written
	/// in the document (`{{...}}`).
	std::map<std::string, std::string, std::less<>> roles{};
	std::optional<ShapeGroup> group{}; ///< How it is grouped by an outer repeat; none if it isn't.
	/// What identifies an item: "id", "ref", the repeat's `key` as written, or empty for nothing (such items
	/// cross-fade instead of moving when a lens is switched).
	std::string identity{};
	std::string record{}; ///< The data collection whose records its items are; empty if they are none's.
	/// Where it is written: a JSON pointer into the document, or a program's definition and form.
	std::string address{};
	/// The roles it takes from what its rows draw, not from its fields ("as the app shows it"): for a repeat whose
	/// items name no title and no image, the first text a row shows is its title and the first image its image. Each
	/// names its expression in `roles`, evaluated in the row's variables.
	std::vector<std::string> fromView{};
	/// Whether it is written out item by item, not repeated: three siblings or more of one kind (uses of one
	/// component, or nodes of one type with the same keys and children), each item made from its node.
	bool written = false;
};

/// One collection of a running screen: its shape, its items now, and the panel that shows it.
struct Collection {
	std::string address{};      ///< Where it is written (Shape::address).
	Shape shape{};              ///< What it holds.
	json items = json::array(); ///< Its items as they are now, each merged with its record when it has one.
	/// The panel that shows it (the repeat's parent, or the list, table or tree), or nullptr if none is built.
	/// Owned by the window: valid until the next update.
	const Panel* panel = nullptr;
};

/// The lens a person chose for one collection (Screen::setLens()): their own view, never the document's.
struct LensChoice {
	std::string address{};         ///< The collection's address (Collection::address).
	std::string lens{};            ///< The lens: a component of the kits named `lens.*` ("lens.calendar").
	json mapping = json::object(); ///< Role to field the person chose (`{"date": "due"}`); empty for the shape's.
};

/// The roles the format names: the keys the node key `shape` takes, in the order the documentation lists them.
inline constexpr std::array<std::string_view, 14> shapeRoles{"title",  "description", "date",   "start",    "end",
                                                             "status", "priority",    "person", "place",    "image",
                                                             "amount", "progress",    "tags",   "reference"};

/// The field a lens's mapping names to show, as an item's picture, the app's own row for it: the row as the app draws
/// it, drawn into an image that never leaves the process. Only a collection of rows a repeat writes, ungrouped, has it.
inline constexpr std::string_view rowViewField = "__row";

/// Tells whether a name is one of the format's roles (shapeRoles).
/// @param name The name.
/// @return true if the `shape` key takes it.
[[nodiscard]] bool isShapeRole(std::string_view name) noexcept;

/// The problem with a node's `shape` value, if any: it is `false` (the collection is opted out of lenses), or an
/// object whose keys are roles (shapeRoles) and whose values are a field name or an expression (`{{...}}`).
/// @param value The value as written.
/// @return Where (empty for the value itself, else ".<role>") and what, or std::nullopt if it is well formed.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> shapeProblem(const json& value);

/// Tells whether a field plays a role, from its name, its type and its values.
using RoleMatcher = std::function<bool(const ShapeField& field)>;

/// The roles a screen's shapes give fields: the format's (shapeRoles), and any the application registers.
/// Belongs to one runtime (Runtime::shapes()). Main thread only.
class Shapes {
public:
	/// Knows the format's roles, each with the matcher the inference gives it (a field's name and type).
	Shapes();

	/// Adds a role, or gives a known one another matcher in place of its own.
	/// @param name The role's name: a plain English word ("venue").
	/// @param matcher Tells whether a field plays it.
	void registerRole(std::string name, RoleMatcher matcher);

	/// The roles known, in the order they were added (the format's first).
	/// @return Their names.
	[[nodiscard]] std::vector<std::string> roleNames() const;

	/// A role's matcher.
	/// @param name The role.
	/// @return Its matcher, or nullptr if the role is unknown or has none.
	[[nodiscard]] const RoleMatcher* matcherOf(std::string_view name) const noexcept;

private:
	std::vector<std::pair<std::string, RoleMatcher>> roles_; ///< Name and matcher, in the order added.
};

} // namespace affresco::format
