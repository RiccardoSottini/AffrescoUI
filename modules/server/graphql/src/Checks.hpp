#pragma once

/// @file
/// The parts of validation: each looks at one thing of a document, and says what is wrong with it.

#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Error.hpp"
#include "affresco/graphql/Schema.hpp"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::graphql {

/// What is wrong with a document: each thing once, and no more than are told.
class Errors {
public:
	/// Adds one. @param message What is wrong. @param at Where. @param place Which part of the schema, or "".
	/// @param kind Why, in the words every binding has.
	void add(std::string message, Location at, std::string place = "",
	         server::RefusalKind kind = server::RefusalKind::Shape);
	/// Adds one that is made. @param error It.
	void add(Error error);
	/// Whether there are as many as are told. @return true if so.
	[[nodiscard]] bool full() const noexcept { return errors_.size() >= Limits::errors; }
	/// Whether there is none. @return true if so.
	[[nodiscard]] bool none() const noexcept { return errors_.empty(); }
	/// They. @return Them, taken.
	[[nodiscard]] std::vector<Error> taken() { return std::move(errors_); }

private:
	std::vector<Error> errors_; ///< They.
};

/// The variables of the operation that is looked at.
struct Variables {
	std::map<std::string, const Variable*> declared; ///< By name.
	std::set<std::string> used;                      ///< Those that were used.
};

/// Checks values against types.
class ValueCheck {
public:
	/// Starts. @param schema The schema. @param errors Gets what is wrong. @param variables The operation's, or nullptr
	/// where none may be used.
	ValueCheck(const Schema& schema, Errors& errors, Variables* variables)
	    : schema_(schema), errors_(errors), variables_(variables) {}

	/// Checks the arguments of a field or a directive. @param known Those it takes. @param given Those given.
	/// @param at Where it is. @param place What it is: `Query.menu`.
	void arguments(const std::vector<InputValue>& known, const std::vector<Given>& given, Location at,
	               const std::string& place);
	/// Checks a value. @param type What it must be. @param value It. @param usual Whether something else is used where
	/// nothing is given. @param place What it is for: `Query.menu(course:)`.
	void value(const TypeRef& type, const Value& value, bool usual, const std::string& place);

private:
	/// Checks a variable. @param type What it must be. @param value It. @param usual As for value().
	/// @param place What it is for.
	void variable(const TypeRef& type, const Value& value, bool usual, const std::string& place);
	/// Checks an object. @param type The input object. @param value The value. @param place What it is for.
	void object(const Type& type, const Value& value, const std::string& place);
	/// Checks that the variables in a value of any type are there. @param value It.
	void anything(const Value& value);
	/// Whether a value is one of a scalar's or an enum's. @param type The type. @param value It. @return true if so.
	[[nodiscard]] static bool fits(const Type& type, const Value& value);

	const Schema& schema_; ///< The schema.
	Errors& errors_;       ///< Gets what is wrong.
	Variables* variables_; ///< See the constructor.
};

/// Checks that what is answered under one name is one thing (the specification's "fields can merge").
/// @param document The document. @param schema The schema. @param root The type an operation begins at.
/// @param selections What it takes, which doesn't grow past the limits. @param errors Gets what is wrong.
void checkMerging(const Document& document, const Schema& schema, const Type& root,
                  const std::vector<Selection>& selections, Errors& errors);

/// Checks that a query gives what is taken of it: `:pull` says how far a caller may go (RFC 0009 section 3.3), and the
/// record a command answers with, or `node`, gives its own fields.
/// @param document The document. @param schema The schema. @param root The type an operation begins at.
/// @param selections What it takes. @param errors Gets what is wrong.
void checkTaking(const Document& document, const Schema& schema, const Type& root,
                 const std::vector<Selection>& selections, Errors& errors);

/// What a pull says of a field. @param pull The pull; null: a record's own fields.
struct Reach {
	bool own = false;              ///< Its value is given: a reference as its id.
	const json* further = nullptr; ///< What is given of the record it leads to; nullptr: nothing but its id.
};
/// How far a field of a record goes. @param field The field. @param pull What is given of the record; null: its own
/// fields. @return It.
[[nodiscard]] Reach reachOf(const Field& field, const json& pull);

} // namespace affresco::graphql
