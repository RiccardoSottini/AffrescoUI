#pragma once

/// @file
/// format::Value: the values expressions compute with. JSON appears only at the edges: a Value reads the state
/// in place, and becomes JSON again when evaluate() returns.

#include "affresco/core/Json.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// The longest text an expression builds (a template, `join`, `+`, `t`, ...): 64 MiB, as much as one event may
/// write into the state. Longer is an error, found before the memory for it is taken.
inline constexpr std::size_t textLimit = 64u << 20;

/// A value of an expression: null, a boolean, a number, a text, a list or an object.
///
/// Cheap to copy: numbers and texts of up to 16 bytes are stored inline; longer texts, lists and objects share
/// immutable storage. A Value can also refer to a JSON value without copying it (fromJson()): reading
/// `state.cards` costs a pointer. Such a Value is valid while that JSON is, which for the state, the window, the event
/// and the locals is the evaluation. Everything else a Value holds, it owns. Used on one thread at a time.
class Value {
public:
	/// What a value is, as `type()` names it in expressions.
	enum class Type : std::uint8_t {
		Null,    ///< null.
		Boolean, ///< true or false.
		Number,  ///< An integer (64 bits) or a double.
		Text,    ///< UTF-8 text.
		List,    ///< Values in order.
		Object,  ///< Values by key, in the order the keys were set (like the documents' ordered JSON).
	};

	/// One field of an object.
	struct Field;

	/// Makes null.
	Value() noexcept = default;

	/// Makes a boolean.
	/// @param value The boolean.
	/// @return The value.
	[[nodiscard]] static Value fromBoolean(bool value) noexcept;
	/// Makes an integer.
	/// @param value The integer.
	/// @return The value.
	[[nodiscard]] static Value fromInteger(std::int64_t value) noexcept;
	/// Makes a number that is a double, even when it is whole (`8 / 2` is 4.0).
	/// @param value The number.
	/// @return The value.
	[[nodiscard]] static Value fromNumber(double value) noexcept;
	/// Makes a text, inline when it is short.
	/// @param text UTF-8 text.
	/// @return The value.
	[[nodiscard]] static Value fromText(std::string_view text);
	/// Makes a text from a literal.
	/// @param text UTF-8 text, ending with a zero.
	/// @return The value.
	[[nodiscard]] static Value fromText(const char* text) { return fromText(std::string_view(text)); }
	/// Makes a text from a string it takes over.
	/// @param text UTF-8 text.
	/// @return The value.
	[[nodiscard]] static Value fromText(std::string&& text);
	/// Makes a list.
	/// @param items Its items.
	/// @return The value.
	/// @throws DocumentError If it would nest more than maxNesting levels deep (a list or object counts one level, JSON
	/// it holds one).
	[[nodiscard]] static Value fromList(std::vector<Value> items);
	/// Makes an object.
	/// @param fields Its fields, in order; a key given twice keeps its first place and its last value, as JSON does.
	/// @return The value.
	/// @throws DocumentError If it would nest more than maxNesting levels deep, as fromList().
	[[nodiscard]] static Value fromObject(std::vector<Field> fields);
	/// Refers to a JSON value without copying it: numbers, booleans and null are copied, the rest is read in
	/// place.
	/// @param value The JSON; it must outlive the Value and every Value read from it.
	/// @return The value.
	[[nodiscard]] static Value fromJson(const json& value) noexcept;
	/// Takes a JSON value over, for one that lives no longer than the call that made it (a computed value).
	/// @param value The JSON.
	/// @return The value.
	[[nodiscard]] static Value ownJson(json value);
	/// Copies a JSON value into Values of its own, so that it doesn't depend on the JSON (literals).
	/// @param value The JSON.
	/// @return The value.
	[[nodiscard]] static Value copyJson(const json& value);

	/// What the value is.
	[[nodiscard]] Type type() const noexcept;
	/// Tells whether it is null.
	[[nodiscard]] bool isNull() const noexcept { return type() == Type::Null; }
	/// Tells whether it is a boolean.
	[[nodiscard]] bool isBoolean() const noexcept { return type() == Type::Boolean; }
	/// Tells whether it is a number.
	[[nodiscard]] bool isNumber() const noexcept { return type() == Type::Number; }
	/// Tells whether it is a number held as an integer, as JSON's integers are (1, not 1.0).
	[[nodiscard]] bool isInteger() const noexcept;
	/// Tells whether it is a text.
	[[nodiscard]] bool isText() const noexcept { return type() == Type::Text; }
	/// Tells whether it is a list.
	[[nodiscard]] bool isList() const noexcept { return type() == Type::List; }
	/// Tells whether it is an object.
	[[nodiscard]] bool isObject() const noexcept { return type() == Type::Object; }

	/// The boolean (false if it isn't one).
	[[nodiscard]] bool boolean() const noexcept;
	/// The number as a double (0 if it isn't one).
	[[nodiscard]] double number() const noexcept;
	/// The integer (0 if it isn't one).
	[[nodiscard]] std::int64_t integer() const noexcept;
	/// The text, valid while this Value is (empty if it isn't one).
	[[nodiscard]] std::string_view text() const noexcept;
	/// How many items a list has, or fields an object has (0 for anything else).
	[[nodiscard]] std::size_t size() const noexcept;
	/// A list's item.
	/// @param index Its position, below size().
	/// @return It.
	[[nodiscard]] Value item(std::size_t index) const;
	/// An object's field.
	/// @param key Its key.
	/// @return Its value, or std::nullopt if the object has no such field (or this isn't an object).
	[[nodiscard]] std::optional<Value> member(std::string_view key) const;
	/// An object's fields, in order.
	/// @return Copies of them (empty if this isn't an object).
	[[nodiscard]] std::vector<Field> fields() const;
	/// The key of an object's field, read where it is: no copy of the fields.
	/// @param index Its position, below size(); this must be an object.
	/// @return It, valid while this Value is.
	[[nodiscard]] std::string_view keyAt(std::size_t index) const;
	/// The value of an object's field, as fields() gives it.
	/// @param index Its position, below size(); this must be an object.
	/// @return It.
	[[nodiscard]] Value valueAt(std::size_t index) const;

	/// The value as JSON: what evaluate() returns.
	[[nodiscard]] json toJson() const;
	/// The JSON this value refers to where it lies, when it borrows it (fromJson()) rather than owning it.
	/// @return It, valid while that JSON is; nullptr if the value owns what it holds or holds it inline.
	[[nodiscard]] const json* borrowed() const noexcept;
	/// The value as text, as format::toText() writes JSON: texts as they are, null as "", whole doubles below
	/// 10^15 without a fraction, the rest as JSON (bytes that aren't UTF-8 replaced, never an exception).
	[[nodiscard]] std::string toText() const;
	/// The value as JSON text, as `json()` writes it.
	[[nodiscard]] std::string dump() const;

	/// Compares two values as JSON compares them: numbers by value (1 == 1.0), lists item by item, objects
	/// field by field in order (the documents' JSON keeps the order of keys, so {a, b} differs from {b, a}).
	/// @param left A value.
	/// @param right Another.
	/// @return true if they are equal.
	friend bool operator==(const Value& left, const Value& right);

private:
	/// How a value is held.
	enum class Holding : std::uint8_t {
		Null,      ///< Nothing.
		Boolean,   ///< inline_.boolean.
		Integer,   ///< inline_.integer.
		Double,    ///< inline_.number.
		ShortText, ///< inline_.characters, shortSize_ bytes.
		Text,      ///< storage_: a string.
		List,      ///< storage_: Values.
		Object,    ///< storage_: Fields, in order, each key once.
		Json,      ///< inline_.data: a JSON text, list, object or large unsigned number; storage_ owns it if it is set.
	};

	/// What storage_ points at.
	struct Storage;

	/// Refers to JSON that storage keeps (or nothing keeps, for borrowed JSON).
	/// @param value The JSON.
	/// @param owner What keeps it alive, or nullptr.
	/// @return The value.
	[[nodiscard]] static Value fromJson(const json& value, std::shared_ptr<const Storage> owner) noexcept;
	/// Compares two numbers as JSON does: 1 == 1.0, and large unsigned numbers exactly.
	/// @param left A number.
	/// @param right Another.
	/// @return true if they are equal.
	[[nodiscard]] static bool sameNumber(const Value& left, const Value& right);
	/// How deeply the value nests, as a list or object made of it counts it: its own depth for a list or object
	/// made here, 1 for JSON it refers to (the document's or the state's, bounded by maxDocumentNesting), else 0.
	/// Values an expression builds can't nest unboundedly, so destroying or converting one can't overflow the stack.
	/// @return The depth.
	[[nodiscard]] int nesting() const noexcept;
	/// The depth of a list or object whose deepest item nests that deep.
	/// @param deepest The deepest item's nesting().
	/// @return One more.
	/// @throws DocumentError If it is more than maxNesting.
	[[nodiscard]] static int nestingOf(int deepest);

	std::shared_ptr<const Storage> storage_; ///< Long texts, lists, objects and owned JSON.
	/// The value itself, when it is small enough to hold without storage_.
	union Inline {
		bool boolean;                    ///< Holding::Boolean.
		std::int64_t integer;            ///< Holding::Integer.
		double number;                   ///< Holding::Double.
		const json* data;                ///< Holding::Json.
		std::array<char, 16> characters; ///< Holding::ShortText.
	} inline_{};                         ///< What isn't in storage_.
	Holding holding_ = Holding::Null;    ///< How the value is held.
	std::uint8_t shortSize_ = 0;         ///< The length of a ShortText.
};

/// One field of an object.
struct Value::Field {
	std::string key; ///< Its key.
	Value value;     ///< Its value.
};

/// Tells whether a value counts as true.
/// @param value The value.
/// @return false for false, null, 0, "", [] and {}.
[[nodiscard]] bool truthy(const Value& value) noexcept;

} // namespace affresco::format
