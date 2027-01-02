/// @file
/// Checks values against types (Checks.hpp).

#include "Checks.hpp"
#include <affresco/server/Moments.hpp>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <system_error>

namespace affresco::graphql {

namespace {

/// Whether a number as written fits `Int`. @param text It. @return true if so.
bool isInt(const std::string& text) {
	std::int32_t value = 0;
	const char* const end = text.data() + text.size();
	const auto read = std::from_chars(text.data(), end, value);
	return read.ec == std::errc() && read.ptr == end;
}

/// Whether a value of one type can be given where another is wanted. @param from The one. @param to The other.
/// @return true if so.
bool assignable(const TypeRef& from, const TypeRef& to) {
	if(to.required && !from.required) return false;
	if(static_cast<bool>(to.of) != static_cast<bool>(from.of)) return false;
	return to.of ? assignable(*from.of, *to.of) : from.name == to.name;
}

} // namespace

void Errors::add(std::string message, Location at, std::string place, server::RefusalKind kind) {
	Error error{.message = std::move(message), .locations = {at}};
	error.refusal.kind = kind;
	error.refusal.at = std::move(place);
	add(std::move(error));
}

void Errors::add(Error error) {
	const auto same = [&](const Error& one) {
		return one.message == error.message && one.locations == error.locations;
	};
	if(!full() && std::ranges::none_of(errors_, same)) errors_.push_back(std::move(error));
}

void ValueCheck::arguments(const std::vector<InputValue>& known, const std::vector<Given>& given, Location at,
                           const std::string& place) {
	std::set<std::string> seen;
	for(const Given& one : given) {
		const std::string its = place + "(" + one.name + ":)";
		if(!seen.insert(one.name).second) errors_.add("\"" + one.name + "\" is given twice.", one.at, its);
		const auto argument = std::ranges::find(known, one.name, &InputValue::name);
		if(argument == known.end())
			errors_.add("There is no \"" + one.name + "\" to give to " + place + ".", one.at, its);
		else value(argument->type, one.value, argument->defaultValue.has_value(), its);
	}
	for(const InputValue& argument : known)
		if(argument.type.required && !argument.defaultValue && !seen.contains(argument.name))
			errors_.add(place + " needs \"" + argument.name + "\", " + argument.type.text() + ".", at,
			            place + "(" + argument.name + ":)");
}

void ValueCheck::value(const TypeRef& type, const Value& value, bool usual, const std::string& place) {
	if(value.kind == Value::Kind::Variable) return variable(type, value, usual, place);
	if(value.kind == Value::Kind::Null) {
		if(type.required) errors_.add("Expected " + type.text() + " here, not null.", value.at, place);
		return;
	}
	if(type.of) {
		if(value.kind != Value::Kind::List) return this->value(*type.of, value, false, place); // one, for a list of one
		for(const Value& item : value.items) this->value(*type.of, item, false, place);
		return;
	}
	const Type* named = schema_.type(type.name);
	if(!named) return;
	if(named->holds == Holds::Anything) return anything(value);
	if(named->kind == Type::Kind::Input) return object(*named, value, place);
	if(!fits(*named, value)) errors_.add("Expected " + type.text() + " here.", value.at, place);
}

bool ValueCheck::fits(const Type& type, const Value& value) {
	const Value::Kind kind = value.kind;
	if(type.kind == Type::Kind::Enum)
		return kind == Value::Kind::Enum && std::ranges::contains(type.values, value.text, &EnumValue::name);
	switch(type.holds) {
	case Holds::Whole:
		return kind == Value::Kind::Int && isInt(value.text);
	case Holds::Decimal:
		return kind == Value::Kind::Int || kind == Value::Kind::Float;
	case Holds::Truth:
		return kind == Value::Kind::Boolean;
	case Holds::Id:
		return kind == Value::Kind::String || kind == Value::Kind::Int;
	case Holds::Moment:
		return kind == Value::Kind::String && server::momentOf(value.text).has_value();
	case Holds::Text:
		return kind == Value::Kind::String;
	case Holds::Same:
	case Holds::Anything:
		break;
	}
	return true;
}

void ValueCheck::object(const Type& type, const Value& value, const std::string& place) {
	if(value.kind != Value::Kind::Object)
		return errors_.add("Expected " + type.name + " here, an object.", value.at, place);
	std::set<std::string> seen;
	for(const auto& [name, member] : value.fields) {
		const std::string its = type.name + "." + name;
		if(!seen.insert(name).second) errors_.add("\"" + name + "\" is given twice.", member.at, its);
		const InputValue* input = type.input(name);
		if(!input) errors_.add("There is no \"" + name + "\" in " + type.name + ".", member.at, its);
		else this->value(input->type, member, input->defaultValue.has_value(), its);
	}
	for(const InputValue& input : type.inputs)
		if(input.type.required && !input.defaultValue && !seen.contains(input.name))
			errors_.add(type.name + " needs \"" + input.name + "\", " + input.type.text() + ".", value.at,
			            type.name + "." + input.name);
}

void ValueCheck::variable(const TypeRef& type, const Value& value, bool usual, const std::string& place) {
	const auto found =
	    variables_ ? variables_->declared.find(value.text) : std::map<std::string, const Variable*>::iterator{};
	if(!variables_ || found == variables_->declared.end())
		return errors_.add("The variable \"$" + value.text + "\" isn't declared.", value.at, place);
	variables_->used.insert(value.text);
	const Variable& declared = *found->second;
	TypeRef wanted = type;
	const bool filled = usual || (declared.defaultValue && declared.defaultValue->kind != Value::Kind::Null);
	if(wanted.required && !declared.type.required && filled) wanted.required = false; // the default stands in for null
	if(!assignable(declared.type, wanted))
		errors_.add("\"$" + value.text + "\" is " + declared.type.text() + ", and " + type.text() + " is wanted here.",
		            value.at, place);
}

void ValueCheck::anything(const Value& value) {
	if(value.kind == Value::Kind::Variable) {
		if(!variables_ || !variables_->declared.contains(value.text))
			return errors_.add("The variable \"$" + value.text + "\" isn't declared.", value.at);
		variables_->used.insert(value.text);
	}
	for(const Value& item : value.items) anything(item);
	for(const auto& [name, member] : value.fields) anything(member);
}

} // namespace affresco::graphql
