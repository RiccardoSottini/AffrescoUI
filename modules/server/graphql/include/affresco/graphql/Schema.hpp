#pragma once

/// @file
/// The GraphQL schema of a role, derived from its contract (RFC 0009 section 6.2): what a GraphQL caller may ask and
/// do, and what each part of it is in the server's program. A pure function of the contract: the same one gives the
/// same schema, and the same text.

#include "affresco/graphql/Document.hpp"

#include <affresco/contract/Contract.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::graphql {

/// What a type holds on the server, so that a value can be turned into it and back.
enum class Holds : std::uint8_t {
	Same,     ///< The value as it is.
	Whole,    ///< `Int`: a whole number of 32 bits.
	Decimal,  ///< `Float`
	Text,     ///< `String`, `Date`, `File`
	Truth,    ///< `Boolean`
	Id,       ///< `ID`: a record's id.
	Moment,   ///< `DateTime`: milliseconds on the server, RFC 3339 here.
	Anything, ///< `JSON`
};

/// An argument, or a member of an input object.
struct InputValue {
	std::string name{};                 ///< Its name here.
	std::string about{};                ///< What it is for.
	TypeRef type{};                     ///< Its type.
	std::optional<json> defaultValue{}; ///< What it is when it isn't given, as the server writes it.
	std::string part{};                 ///< Its name on the server.
	std::string address{};              ///< Its place in the server's document: `/queries/menu/arguments/course`.
};

/// What a field of `Query`, `Mutation` or `Subscription` asks of the server.
enum class Does : std::uint8_t {
	Nothing, ///< It isn't one of those: it takes a member of a value.
	Query,   ///< Reads or watches a query.
	Command, ///< Runs a command.
	Topic,   ///< Hears a topic.
	Node,    ///< Reads one record by its id.
	Undo,    ///< Takes a run back.
	Record,  ///< Of a payload: the record the command answered with.
	Token,   ///< Of a payload: what takes the run back.
	Done,    ///< Of a payload: that it was done.
	Schema,  ///< `__schema`
	Type,    ///< `__type`
	Name,    ///< `__typename`
};

/// A field of an object or an interface.
struct Field {
	std::string name{};                  ///< Its name here.
	std::string about{};                 ///< Its sentence.
	std::vector<InputValue> arguments{}; ///< Its arguments.
	TypeRef type{};                      ///< Its type.
	std::string part{};                  ///< Its name on the server.
	std::string address{};               ///< Its place in the server's document: `/models/dishes/fields/price`.
	Does does = Does::Nothing;           ///< What it asks of the server.
	bool behind = false;                 ///< It is the records that refer to this one (`:has`), not a field of its own.
	/// A query: all that a caller may take of its records (contract::Query::pull); null: their own fields.
	json pull = nullptr;

	/// An argument. @param called Its name. @return It, or nullptr.
	[[nodiscard]] const InputValue* argument(std::string_view called) const noexcept;
};

/// A value of an enum.
struct EnumValue {
	std::string name;  ///< Its name here: `MAIN`.
	std::string value; ///< On the server: `main`.
};

/// A type.
struct Type {
	/// What kind.
	enum class Kind : std::uint8_t {
		Scalar,    ///< A value.
		Object,    ///< Fields to take.
		Interface, ///< What several objects have.
		Enum,      ///< One of some names.
		Input      ///< An object that is given.
	};
	Kind kind = Kind::Scalar;              ///< What kind.
	std::string name{};                    ///< Its name.
	std::string about{};                   ///< Its sentence.
	Holds holds = Holds::Same;             ///< Scalar: what it holds.
	std::string specified{};               ///< Scalar: where it is specified, or "".
	std::vector<Field> fields{};           ///< Object, Interface: their fields.
	std::vector<std::string> interfaces{}; ///< Object: what it is one of.
	std::vector<EnumValue> values{};       ///< Enum: its values.
	std::vector<InputValue> inputs{};      ///< Input: its members.
	std::string model{};                   ///< Object: the model whose records it is, or "".

	/// A field. @param called Its name. @return It, or nullptr.
	[[nodiscard]] const Field* field(std::string_view called) const noexcept;
	/// A member. @param called Its name. @return It, or nullptr.
	[[nodiscard]] const InputValue* input(std::string_view called) const noexcept;
	/// Whether fields are taken of it. @return true for an object and an interface.
	[[nodiscard]] bool composite() const noexcept { return kind == Kind::Object || kind == Kind::Interface; }
	/// Whether it can be given. @return true for a scalar, an enum and an input object.
	[[nodiscard]] bool input() const noexcept { return !composite(); }
};

/// A directive a caller may use, or that describes a schema.
struct DirectiveType {
	std::string name;                   ///< Its name.
	std::string about;                  ///< Its sentence.
	std::vector<std::string> locations; ///< Where it may be: `FIELD`.
	std::vector<InputValue> arguments;  ///< Its arguments.
};

/// A schema.
struct Schema {
	std::string server;                    ///< The server's name.
	std::string role;                      ///< The role it is for.
	std::vector<Type> types;               ///< Its types, in the order they are printed, then those that describe it.
	std::vector<DirectiveType> directives; ///< Its directives.
	std::map<std::string, std::size_t, std::less<>> places; ///< Each type's place in types, by name.

	/// A type. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Type* type(std::string_view name) const noexcept;
	/// The type of a model's records. @param model The model's name. @return It, or nullptr.
	[[nodiscard]] const Type* record(std::string_view model) const noexcept;
	/// The type an operation begins at. @param kind The operation. @return It, or nullptr if there is none.
	[[nodiscard]] const Type* root(Operation::Kind kind) const noexcept;
	/// A field of a type, and of every type: `__typename`; and of `Query`: `__schema` and `__type`.
	/// @param type The type. @param name The field. @return It, or nullptr.
	[[nodiscard]] static const Field* field(const Type& type, std::string_view name);
	/// Whether a record of a type is one of another. @param object The object. @param other It, or an interface.
	/// @return true if so.
	[[nodiscard]] static bool is(const Type& object, const Type& other) noexcept;
};

/// Derives a role's schema.
/// @param contract What the server offers the role.
/// @param agent Whether it is for an agent, which reads no private field.
/// @return It.
[[nodiscard]] Schema schemaOf(const contract::Contract& contract, bool agent = false);

/// A schema as its text, in the schema definition language. @param schema It. @return The text.
[[nodiscard]] std::string write(const Schema& schema);

} // namespace affresco::graphql
