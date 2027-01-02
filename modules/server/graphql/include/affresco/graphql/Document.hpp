#pragma once

/// @file
/// A GraphQL document as somebody sent it: read into its operations and fragments, and nothing else (the September
/// 2025 edition's executable definitions). It is untrusted: its size, its tokens and its nesting are bounded while it
/// is read. No schema, no server, no socket.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::graphql {

/// The bounds of a document and of what it asks for. A fragment counts wherever it is spread.
struct Limits {
	static constexpr std::size_t bytes = std::size_t{64} << 10U; ///< A document.
	static constexpr std::size_t tokens = 4000;                  ///< Its tokens.
	static constexpr int nesting = 32;                           ///< Braces, brackets and types inside one another.
	static constexpr std::size_t numberLength = maxNumberLength; ///< A number, in characters.
	static constexpr std::size_t definitions = 64;               ///< Operations and fragments.
	static constexpr std::size_t variables = 64;                 ///< Variables of one operation.
	static constexpr std::size_t fields = 1000;                  ///< Fields one operation asks for.
	static constexpr std::size_t aliases = 50;                   ///< Of them, those with a name of their own.
	static constexpr std::size_t rootFields = 16;                ///< Of them, those the server is asked.
	static constexpr int depth = 10;                             ///< Fields inside fields.
	static constexpr int schemaDepth = 20;                       ///< The same, when it asks for the schema.
	static constexpr std::size_t errors = 16;                    ///< Errors told of one document.
	static constexpr std::size_t answerValues = 200'000;         ///< Values in one answer.
	static constexpr std::size_t answerBytes = std::size_t{4} << 20U; ///< The bytes of the texts in one answer.
};

/// A place in a document, from 1.
struct Location {
	std::size_t line = 0;   ///< The line.
	std::size_t column = 0; ///< The column, in bytes.
	/// Whether both are the same. @param other The other. @return true if so.
	bool operator==(const Location& other) const = default;
};

/// A document that can't be read.
class SyntaxError : public std::runtime_error {
public:
	/// One. @param message What is wrong, as a sentence. @param at Where. @param limit Whether it is too large.
	SyntaxError(const std::string& message, Location at, bool limit = false)
	    : std::runtime_error(message), at_(at), limit_(limit) {}
	/// Where. @return The place.
	[[nodiscard]] Location at() const noexcept { return at_; }
	/// Whether it is too large, rather than wrong. @return true if so.
	[[nodiscard]] bool limit() const noexcept { return limit_; }

private:
	Location at_;        ///< See at().
	bool limit_ = false; ///< See limit().
};

/// A type as it is referred to: `[Dish!]!`.
struct TypeRef {
	std::string name;                  ///< The type's name; "" for a list.
	bool required = false;             ///< `!`: never null.
	std::shared_ptr<const TypeRef> of; ///< A list: its items' type.

	/// As it is written. @return `[Dish!]!`.
	[[nodiscard]] std::string text() const;
	/// The type inside every list. @return Its name.
	[[nodiscard]] const std::string& named() const noexcept;
};

/// A value as written.
struct Value {
	/// What it is.
	enum class Kind : std::uint8_t {
		Null,     ///< `null`
		Int,      ///< `3`
		Float,    ///< `3.5`
		String,   ///< `"three"`
		Boolean,  ///< `true`
		Enum,     ///< `MAIN`
		List,     ///< `[1, 2]`
		Object,   ///< `{count: 1}`
		Variable, ///< `$count`
	};
	Kind kind = Kind::Null;                              ///< What it is.
	std::string text{};                                  ///< A number as written, a text decoded, a name.
	bool truth = false;                                  ///< A boolean's value.
	std::vector<Value> items{};                          ///< A list's.
	std::vector<std::pair<std::string, Value>> fields{}; ///< An object's.
	Location at{};                                       ///< Where it starts.
};

/// An argument given: `course: MAIN`.
struct Given {
	std::string name; ///< Its name.
	Value value;      ///< Its value.
	Location at;      ///< Where it starts.
};

/// A directive: `@include(if: $all)`.
struct Directive {
	std::string name;             ///< Its name.
	std::vector<Given> arguments; ///< Its arguments.
	Location at;                  ///< Where it starts.
};

/// One part of a selection.
struct Selection {
	/// What it is.
	enum class Kind : std::uint8_t {
		Field,  ///< `total`, `sum: total`
		Spread, ///< `...Line`
		Inline  ///< `... on Dish { name }`
	};
	Kind kind = Kind::Field;             ///< What it is.
	std::string alias{};                 ///< A field: the name it is answered under, if it is given one.
	std::string name{};                  ///< A field's name, or a fragment's.
	std::string on{};                    ///< Inline: the type it is for, or "".
	std::vector<Given> arguments{};      ///< A field: its arguments.
	std::vector<Directive> directives{}; ///< Its directives.
	std::vector<Selection> selections{}; ///< What is taken inside it.
	Location at{};                       ///< Where it starts.

	/// The name a field is answered under. @return Its alias, or its name.
	[[nodiscard]] const std::string& key() const noexcept { return alias.empty() ? name : alias; }
};

/// A variable an operation declares: `$course: Course = MAIN`.
struct Variable {
	std::string name;                  ///< Its name.
	TypeRef type;                      ///< Its type.
	std::optional<Value> defaultValue; ///< What it is when it isn't given.
	std::vector<Directive> directives; ///< Its directives.
	Location at;                       ///< Where it starts.
};

/// Something to do.
struct Operation {
	/// What kind.
	enum class Kind : std::uint8_t {
		Query,       ///< Ask once.
		Mutation,    ///< Do something.
		Subscription ///< Ask, and be told when it changes.
	};
	Kind kind = Kind::Query;           ///< What kind.
	std::string name;                  ///< Its name, or "".
	std::vector<Variable> variables;   ///< Its variables.
	std::vector<Directive> directives; ///< Its directives.
	std::vector<Selection> selections; ///< What it asks for.
	Location at;                       ///< Where it starts.
};

/// The word of a kind of operation. @param kind The kind. @return `query`, `mutation` or `subscription`.
[[nodiscard]] std::string_view wordOf(Operation::Kind kind) noexcept;

/// A named part of a selection.
struct Fragment {
	std::string name;                  ///< Its name.
	std::string on;                    ///< The type it is for.
	std::vector<Directive> directives; ///< Its directives.
	std::vector<Selection> selections; ///< What it takes.
	Location at;                       ///< Where it starts.
};

/// A document.
struct Document {
	std::vector<Operation> operations; ///< Its operations.
	std::vector<Fragment> fragments;   ///< Its fragments.

	/// A fragment. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Fragment* fragment(std::string_view name) const noexcept;
};

/// Reads a document.
/// @param text The document, in UTF-8.
/// @return It, with at least one operation or fragment.
/// @throws SyntaxError If it isn't one, or is past a limit.
[[nodiscard]] Document parse(std::string_view text);

} // namespace affresco::graphql
