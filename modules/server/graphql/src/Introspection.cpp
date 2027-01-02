/// @file
/// A schema described by itself (Introspection.hpp).

#include "Introspection.hpp"

#include <affresco/server/Moments.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

namespace affresco::graphql {

namespace {

/// Reads a type from its text. @param text `[__Type!]!`. @return It.
TypeRef refOf(std::string_view text) {
	TypeRef made;
	made.required = text.ends_with('!');
	if(made.required) text.remove_suffix(1);
	if(text.starts_with('[')) made.of = std::make_shared<const TypeRef>(refOf(text.substr(1, text.size() - 2)));
	else made.name = text;
	return made;
}

/// A field that describes. @param name Its name. @param type Its type. @param listed Whether it takes
/// `includeDeprecated`. @return It.
Field field(const char* name, const char* type, bool listed = false) {
	Field made{.name = name, .type = refOf(type), .part = name};
	if(listed)
		made.arguments.push_back({.name = "includeDeprecated",
		                          .about = "",
		                          .type = refOf("Boolean!"),
		                          .defaultValue = false,
		                          .part = "includeDeprecated"});
	return made;
}

/// An object that describes. @param name Its name. @param fields Its fields. @return It.
Type object(const char* name, std::vector<Field> fields) {
	return {.kind = Type::Kind::Object, .name = name, .fields = std::move(fields)};
}

/// An enum that describes. @param name Its name. @param values Its values. @return It.
Type choice(const char* name, std::initializer_list<const char*> values) {
	Type made{.kind = Type::Kind::Enum, .name = name};
	for(const char* value : values) made.values.push_back({value, value});
	return made;
}

/// Something of a schema that is described.
using Thing = std::variant<const Schema*, const Type*, TypeRef, const Field*, const InputValue*, const EnumValue*,
                           const DirectiveType*>;

/// Describes things of a schema.
class Describer {
public:
	/// Starts. @param schema The schema. @param budget Counts what is said.
	Describer(const Schema& schema, Budget& budget) : schema_(schema), budget_(budget) {}

	/// Describes one. @param thing It. @param step The field whose value it is. @return An object, or null for a type
	/// that isn't there.
	json object(const Thing& thing, const Step& step) {
		const char* const name = names.at(thing.index());
		json made = json::object();
		auto& members = made.get_ref<json::object_t&>();
		for(const Step& inner : step.steps) {
			budget_.spend();
			json value = inner.field->does == Does::Name
			                 ? json(name)
			                 : std::visit([&](const auto& one) { return member(one, inner); }, thing);
			if(value.is_string()) budget_.spend(value.get_ref<const std::string&>().size());
			members.emplace_back(inner.key, std::move(value));
		}
		return made;
	}

private:
	/// The types of things, in Thing's order.
	static constexpr std::array<const char*, std::variant_size_v<Thing>> names = {
	    "__Schema", "__Type", "__Type", "__Field", "__InputValue", "__EnumValue", "__Directive"};

	/// A sentence. @param text It. @return It, or null if there is none.
	static json sentence(const std::string& text) { return text.empty() ? json() : json(text); }
	/// Describes several. @param things They. @param step The field whose value they are. @return A list.
	template <typename Things> json list(const Things& things, const Step& step) {
		json made = json::array();
		for(const auto& thing : things) made.push_back(object(&thing, step));
		return made;
	}
	/// Describes the types that are something. @param step The field whose value they are. @param is What they are.
	/// @return A list.
	json types(const Step& step, const std::function<bool(const Type&)>& is) {
		json made = json::array();
		for(const Type& type : schema_.types)
			if(is(type)) made.push_back(object(&type, step));
		return made;
	}
	/// The type an operation begins at. @param kind The operation. @param step The field. @return It, or null.
	json root(Operation::Kind kind, const Step& step) {
		const Type* type = schema_.root(kind);
		return type ? object(type, step) : json();
	}

	/// A member of what describes the schema. @param schema It. @param step The member asked. @return It, or null.
	json member(const Schema* schema, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "types") return types(step, [](const Type&) { return true; });
		if(name == "queryType") return root(Operation::Kind::Query, step);
		if(name == "mutationType") return root(Operation::Kind::Mutation, step);
		if(name == "subscriptionType") return root(Operation::Kind::Subscription, step);
		if(name == "directives") return list(schema->directives, step);
		return "What " + schema->server + " offers the role " + schema->role + ".";
	}
	/// A member of what describes a type. @param type It. @param step The member asked. @return It, or null.
	json member(const Type* type, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "kind") return kindOf(*type);
		if(name == "name") return type->name;
		if(name == "description") return sentence(type->about);
		if(name == "specifiedByURL") return sentence(type->specified);
		if(name == "isOneOf") return type->kind == Type::Kind::Input ? json(false) : json();
		return listed(*type, step);
	}
	/// A list in what describes a type. @param type It. @param step The member asked. @return It, or null for a kind
	/// of type that has none.
	json listed(const Type& type, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "fields") return type.composite() ? list(type.fields, step) : json();
		if(name == "enumValues") return type.kind == Type::Kind::Enum ? list(type.values, step) : json();
		if(name == "inputFields") return type.kind == Type::Kind::Input ? list(type.inputs, step) : json();
		if(name == "interfaces" && type.composite())
			return types(step, [&](const Type& one) { return std::ranges::contains(type.interfaces, one.name); });
		if(name == "possibleTypes" && type.kind == Type::Kind::Interface)
			return types(step, [&](const Type& one) { return std::ranges::contains(one.interfaces, type.name); });
		return nullptr;
	}
	/// A member of what describes a type as it is referred to. @param type It. @param step The member asked. @return
	/// It, or null.
	json member(const TypeRef& type, const Step& step) {
		const Type* plain = type.required || type.of ? nullptr : schema_.type(type.name);
		if(plain) return member(plain, step);
		const std::string& name = step.field->name;
		if(name == "kind") return type.required ? "NON_NULL" : "LIST";
		if(name != "ofType") return nullptr;
		TypeRef inner = type.required ? type : *type.of;
		if(type.required) inner.required = false;
		return object(std::move(inner), step);
	}
	/// A member of what describes a field. @param field It. @param step The member asked. @return It, or null.
	json member(const Field* field, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "name") return field->name;
		if(name == "description") return sentence(field->about);
		if(name == "args") return list(field->arguments, step);
		if(name == "type") return object(field->type, step);
		return name == "isDeprecated" ? json(false) : json();
	}
	/// A member of what describes an argument. @param input It. @param step The member asked. @return It, or null.
	json member(const InputValue* input, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "name") return input->name;
		if(name == "description") return sentence(input->about);
		if(name == "type") return object(input->type, step);
		if(name == "defaultValue" && input->defaultValue) return literal(schema_, input->type, *input->defaultValue);
		return name == "isDeprecated" ? json(false) : json();
	}
	/// A member of what describes an enum's value. @param value It. @param step The member asked. @return It, or null.
	static json member(const EnumValue* value, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "name") return value->name;
		return name == "isDeprecated" ? json(false) : json();
	}
	/// A member of what describes a directive. @param directive It. @param step The member asked. @return It, or null.
	json member(const DirectiveType* directive, const Step& step) {
		const std::string& name = step.field->name;
		if(name == "name") return directive->name;
		if(name == "description") return sentence(directive->about);
		if(name == "isRepeatable") return false;
		return name == "args" ? list(directive->arguments, step) : json(directive->locations);
	}
	/// The kind of a type, as introspection says it. @param type The type. @return `INPUT_OBJECT`.
	static const char* kindOf(const Type& type) {
		switch(type.kind) {
		case Type::Kind::Object:
			return "OBJECT";
		case Type::Kind::Interface:
			return "INTERFACE";
		case Type::Kind::Enum:
			return "ENUM";
		case Type::Kind::Input:
			return "INPUT_OBJECT";
		case Type::Kind::Scalar:
			break;
		}
		return "SCALAR";
	}

	const Schema& schema_; ///< The schema.
	Budget& budget_;       ///< Counts what is said.
};

} // namespace

std::vector<Type> describingTypes() {
	std::vector<Type> types;
	types.push_back(object("__Schema", {field("description", "String"), field("types", "[__Type!]!"),
	                                    field("queryType", "__Type!"), field("mutationType", "__Type"),
	                                    field("subscriptionType", "__Type"), field("directives", "[__Directive!]!")}));
	types.push_back(
	    object("__Type", {field("kind", "__TypeKind!"), field("name", "String"), field("description", "String"),
		                  field("specifiedByURL", "String"), field("fields", "[__Field!]", true),
		                  field("interfaces", "[__Type!]"), field("possibleTypes", "[__Type!]"),
		                  field("enumValues", "[__EnumValue!]", true), field("inputFields", "[__InputValue!]", true),
		                  field("ofType", "__Type"), field("isOneOf", "Boolean")}));
	types.push_back(
	    choice("__TypeKind", {"SCALAR", "OBJECT", "INTERFACE", "UNION", "ENUM", "INPUT_OBJECT", "LIST", "NON_NULL"}));
	types.push_back(object("__Field", {field("name", "String!"), field("description", "String"),
	                                   field("args", "[__InputValue!]!", true), field("type", "__Type!"),
	                                   field("isDeprecated", "Boolean!"), field("deprecationReason", "String")}));
	types.push_back(object("__InputValue", {field("name", "String!"), field("description", "String"),
	                                        field("type", "__Type!"), field("defaultValue", "String"),
	                                        field("isDeprecated", "Boolean!"), field("deprecationReason", "String")}));
	types.push_back(object("__EnumValue", {field("name", "String!"), field("description", "String"),
	                                       field("isDeprecated", "Boolean!"), field("deprecationReason", "String")}));
	types.push_back(object("__Directive",
	                       {field("name", "String!"), field("description", "String"), field("isRepeatable", "Boolean!"),
	                        field("locations", "[__DirectiveLocation!]!"), field("args", "[__InputValue!]!", true)}));
	types.push_back(
	    choice("__DirectiveLocation", {"QUERY", "MUTATION", "SUBSCRIPTION", "FIELD", "FRAGMENT_DEFINITION",
		                               "FRAGMENT_SPREAD", "INLINE_FRAGMENT", "VARIABLE_DEFINITION", "SCHEMA", "SCALAR",
		                               "OBJECT", "FIELD_DEFINITION", "ARGUMENT_DEFINITION", "INTERFACE", "UNION",
		                               "ENUM", "ENUM_VALUE", "INPUT_OBJECT", "INPUT_FIELD_DEFINITION"}));
	return types;
}

const std::vector<Field>& describingFields() {
	static const std::vector<Field> fields = [] {
		std::vector<Field> made;
		made.push_back({.name = "__schema", .type = refOf("__Schema!"), .does = Does::Schema});
		made.push_back({.name = "__type", .type = refOf("__Type"), .does = Does::Type});
		made.back().arguments.push_back({.name = "name", .type = refOf("String!"), .part = "name"});
		return made;
	}();
	return fields;
}

std::vector<DirectiveType> directiveTypes() {
	const auto when = [](const char* about) {
		return std::vector<InputValue>{{.name = "if", .about = about, .type = refOf("Boolean!"), .part = "if"}};
	};
	const std::vector<std::string> selections{"FIELD", "FRAGMENT_SPREAD", "INLINE_FRAGMENT"};
	std::vector<DirectiveType> made;
	made.push_back({"include", "Takes this only if it is true.", selections, when("Whether it is taken.")});
	made.push_back({"skip", "Leaves this out if it is true.", selections, when("Whether it is left out.")});
	made.push_back(
	    {"deprecated",
		 "It will go one day.",
		 {"FIELD_DEFINITION", "ARGUMENT_DEFINITION", "INPUT_FIELD_DEFINITION", "ENUM_VALUE"},
		 {{.name = "reason", .type = refOf("String!"), .defaultValue = "No longer supported", .part = "reason"}}});
	made.push_back({"specifiedBy",
	                "Where a scalar is specified.",
	                {"SCALAR"},
	                {{.name = "url", .type = refOf("String!"), .part = "url"}}});
	made.push_back({"oneOf", "Exactly one member is given.", {"INPUT_OBJECT"}, {}});
	return made;
}

json described(const Schema& schema, const Step& step, Budget& budget) {
	Describer describer(schema, budget);
	if(step.field->does == Does::Schema) return describer.object(&schema, step);
	const Type* type = schema.type(step.arguments.at("name").get<std::string>());
	return type ? describer.object(type, step) : json();
}

namespace {

/// An object as a document writes it. @param schema The schema. @param of Its type; null if it isn't known.
/// @param value It. @return `{count: 1}`.
std::string objectLiteral(const Schema& schema, const Type* of, const json& value) {
	std::string made;
	for(const auto& [part, member] : value.items()) {
		const InputValue* input = nullptr;
		if(of)
			for(const InputValue& one : of->inputs)
				if(one.part == part) input = &one;
		made.append(made.empty() ? "" : ", ").append(input ? input->name : part).append(": ");
		made += literal(schema, input ? input->type : TypeRef{}, member);
	}
	return "{" + made + "}";
}

} // namespace

std::string literal(const Schema& schema, const TypeRef& type, const json& value) {
	std::string made;
	if(type.of && value.is_array()) {
		for(const json& item : value) made += (made.empty() ? "" : ", ") + literal(schema, *type.of, item);
		return "[" + made + "]";
	}
	const Type* of = schema.type(type.named());
	if(of && of->kind == Type::Kind::Enum)
		for(const EnumValue& one : of->values)
			if(value == one.value) return one.name;
	if(of && of->holds == Holds::Moment && value.is_number_integer())
		return '"' + server::momentText(value.get<std::int64_t>()) + '"';
	if(value.is_object()) return objectLiteral(schema, of, value);
	return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace affresco::graphql
