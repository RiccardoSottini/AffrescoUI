#pragma once

/// @file
/// Works out what an operation takes (Plan.hpp), once its variables are known.

#include "Plan.hpp"
#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Schema.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace affresco::graphql {

/// Works it out for a document that validate() found nothing wrong with. Whatever it can't is Untried.
class Planner {
public:
	/// Reads the variables. @param document The document. @param schema The schema. @param operation The operation.
	/// @param variables They, as sent. Those that the operation doesn't declare are left out.
	/// @throws Untried If one isn't what the operation takes.
	Planner(const Document& document, const Schema& schema, const Operation& operation, const json& variables);

	/// What is taken of an object. @param type The object. @param from Where the document asks for it.
	/// @return Its fields, in the order they are asked. Those inside an interface are left for once its object is
	/// known.
	/// @throws Untried If an argument isn't what the field takes.
	[[nodiscard]] std::vector<Step> steps(const Type& type, const std::vector<const Selection*>& from) const;
	/// What an operation begins with. @param type `Query`, `Mutation` or `Subscription`. @param operation It.
	/// @return Its fields. @throws Untried As steps().
	[[nodiscard]] std::vector<Step> steps(const Type& type, const Operation& operation) const;

private:
	/// Fields of one name, put together.
	struct Group {
		std::string key;                    ///< The name.
		std::vector<const Selection*> from; ///< Where they are asked.
	};
	/// Gathers the fields of a selection. @param type Of what. @param selections The selection. @param into Gets them.
	void gather(const Type& type, const std::vector<Selection>& selections, std::vector<Group>& into) const;
	/// Makes the steps of what was gathered. @param type Of what. @param groups The fields. @return They.
	[[nodiscard]] std::vector<Step> made(const Type& type, const std::vector<Group>& groups) const;
	/// Whether something is taken. @param selection It. @return false if a directive leaves it out.
	[[nodiscard]] bool taken(const Selection& selection) const;
	/// A value as the server takes it. @param type Its type. @param value It, as written.
	/// @return It, or nothing for a variable that wasn't given.
	[[nodiscard]] std::optional<json> valueOf(const TypeRef& type, const Value& value) const;
	/// A value that isn't a variable. @param type Its type. @param value It. @return It.
	[[nodiscard]] json plain(const TypeRef& type, const Value& value) const;
	/// An input object as the server takes it. @param type Its type. @param value It. @return It.
	[[nodiscard]] json objectOf(const Type& type, const Value& value) const;
	/// A scalar or an enum's value as the server takes it. @param type Its type. @param value It. @return It.
	[[nodiscard]] static json leafOf(const Type& type, const Value& value);
	/// A value of any type. @param value It. @return It.
	[[nodiscard]] json anything(const Value& value) const;
	/// A variable's value as the server takes it. @param type Its type. @param sent It, as sent.
	/// @param at Its place: `variables.input.lines[0]`. @return It.
	[[nodiscard]] json sentValue(const TypeRef& type, const json& sent, const std::string& at) const;
	/// A variable's object. @param type The input object. @param sent It. @param at Its place. @return It.
	[[nodiscard]] json sentObject(const Type& type, const json& sent, const std::string& at) const;

	const Document& document_;              ///< The document.
	const Schema& schema_;                  ///< The schema.
	std::map<std::string, json> variables_; ///< Those that have a value, as the server takes them.
};

} // namespace affresco::graphql
