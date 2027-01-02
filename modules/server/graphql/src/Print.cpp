/// @file
/// A schema as text, in the schema definition language (Schema.hpp).

#include "Introspection.hpp"
#include "affresco/graphql/Schema.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace affresco::graphql {

namespace {

/// A sentence as a description. @param about It. @param margin What each line begins with. @return Its lines, or "".
std::string descriptionOf(const std::string& about, const std::string& margin) {
	if(about.empty()) return "";
	if(!about.contains('\n')) return margin + json(about).dump(-1, ' ', false, json::error_handler_t::replace) + "\n";
	std::string made = margin + "\"\"\"\n" + margin;
	for(std::size_t i = 0; i < about.size(); ++i) {
		if(about.compare(i, 3, R"(""")") == 0) made += '\\';
		made += about[i];
		if(about[i] == '\n' && i + 1 < about.size() && about[i + 1] != '\n') made += margin;
	}
	return made + "\n" + margin + "\"\"\"\n";
}

/// Something that is given. @param schema The schema. @param input It. @return `course: Course = MAIN`.
std::string written(const Schema& schema, const InputValue& input) {
	return input.name + ": " + input.type.text() +
	       (input.defaultValue ? " = " + literal(schema, input.type, *input.defaultValue) : "");
}

/// Arguments. @param schema The schema. @param arguments They. @return `(course: Course)`, on lines of their own when
/// one is described, or "".
std::string written(const Schema& schema, const std::vector<InputValue>& arguments) {
	if(arguments.empty()) return "";
	const bool lines = std::ranges::any_of(arguments, [](const InputValue& one) { return !one.about.empty(); });
	std::string made = lines ? "(\n" : "(";
	for(const InputValue& one : arguments) {
		if(lines) made += descriptionOf(one.about, "    ") + "    " + written(schema, one) + "\n";
		else made += (made.size() > 1 ? ", " : "") + written(schema, one);
	}
	return made + (lines ? "  )" : ")");
}

/// A type. @param schema The schema. @param type The type. @return Its definition.
std::string written(const Schema& schema, const Type& type) {
	std::string made = descriptionOf(type.about, "");
	switch(type.kind) {
	case Type::Kind::Scalar:
		made += "scalar " + type.name;
		return made + (type.specified.empty() ? "" : " @specifiedBy(url: \"" + type.specified + "\")") + "\n";
	case Type::Kind::Enum:
		made += "enum " + type.name + " {\n";
		for(const EnumValue& value : type.values) made += "  " + value.name + "\n";
		return made + "}\n";
	case Type::Kind::Input:
		made += "input " + type.name + " {\n";
		for(const InputValue& input : type.inputs)
			made += descriptionOf(input.about, "  ") + "  " + written(schema, input) + "\n";
		return made + "}\n";
	case Type::Kind::Object:
		made += "type ";
		break;
	case Type::Kind::Interface:
		made += "interface ";
		break;
	}
	made += type.name;
	for(std::size_t i = 0; i < type.interfaces.size(); ++i)
		made += (i == 0 ? " implements " : " & ") + type.interfaces[i];
	made += " {\n";
	for(const Field& field : type.fields)
		made += descriptionOf(field.about, "  ") + "  " + field.name + written(schema, field.arguments) + ": " +
		        field.type.text() + "\n";
	return made + "}\n";
}

} // namespace

std::string write(const Schema& schema) {
	std::string made = "# What " + schema.server + " offers the role " + schema.role +
	                   ", in GraphQL. Derived from the server's program, never edited.\n";
	static constexpr auto own = std::to_array<std::string_view>({"String", "Int", "Float", "Boolean", "ID"});
	for(const Type& type : schema.types) {
		if(type.name.starts_with("__") || std::ranges::contains(own, std::string_view(type.name))) continue;
		made += "\n" + written(schema, type);
	}
	return made;
}

} // namespace affresco::graphql
