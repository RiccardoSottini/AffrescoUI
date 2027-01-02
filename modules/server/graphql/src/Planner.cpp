/// @file
/// Works out what an operation takes (Planner.hpp).

#include "Planner.hpp"

#include <affresco/server/Moments.hpp>
#include "affresco/graphql/Execution.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <utility>

namespace affresco::graphql {

namespace {

/// Says that something given is wrong. @param message What. @param at Its place.
[[noreturn]] void wrong(std::string message, std::string at) {
	Error error{.message = std::move(message)};
	error.refusal.at = std::move(at);
	throw Untried(std::move(error));
}

/// What the server calls an argument or a member. @param input It. @return Its name there.
const std::string& partOf(const InputValue& input) { return input.part.empty() ? input.name : input.part; }

/// A number as written. @param text It. @return It.
json numberOf(const std::string& text) {
	try {
		return parseUntrusted(text);
	} catch(const std::exception&) {
		wrong("The number " + text + " is too large.", "");
	}
}

/// A value of an enum as the server takes it. @param type The enum. @param name The value's name.
/// @return It, or nothing if there is no such value.
std::optional<json> choiceOf(const Type& type, const std::string& name) {
	const auto found = std::ranges::find(type.values, name, &EnumValue::name);
	if(found == type.values.end()) return std::nullopt;
	return found->value;
}

/// Whether a number is a whole one of 32 bits. @param value It. @return true if so.
bool isWhole(const json& value) {
	if(value.is_number_unsigned())
		return value.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
	return value.is_number_integer() && value.get<std::int64_t>() >= std::numeric_limits<std::int32_t>::min() &&
	       value.get<std::int64_t>() <= std::numeric_limits<std::int32_t>::max();
}

/// A scalar or an enum that was sent, as the server takes it. @param type The type. @param sent It.
/// @return It, or nothing if it isn't one.
std::optional<json> scalarOf(const Type& type, const json& sent) {
	const auto only = [&](bool fits) { return fits ? std::optional<json>(sent) : std::nullopt; };
	if(type.kind == Type::Kind::Enum) return sent.is_string() ? choiceOf(type, sent.get<std::string>()) : std::nullopt;
	switch(type.holds) {
	case Holds::Whole:
		return only(isWhole(sent));
	case Holds::Decimal:
		return only(sent.is_number());
	case Holds::Truth:
		return only(sent.is_boolean());
	case Holds::Text:
		return only(sent.is_string());
	case Holds::Id:
		if(sent.is_number_integer()) return json(sent.dump());
		return only(sent.is_string());
	case Holds::Moment: {
		const std::optional<std::int64_t> moment =
		    sent.is_string() ? server::momentOf(sent.get_ref<const std::string&>()) : std::nullopt;
		return moment ? std::optional<json>(*moment) : std::nullopt;
	}
	case Holds::Same:
	case Holds::Anything:
		break;
	}
	return sent;
}

} // namespace

Planner::Planner(const Document& document, const Schema& schema, const Operation& operation, const json& variables)
    : document_(document), schema_(schema) {
	for(const Variable& one : operation.variables) {
		const std::string at = "variables." + one.name;
		const auto sent = variables.find(one.name);
		if(sent != variables.end()) {
			variables_.emplace(one.name, sentValue(one.type, *sent, at));
			continue;
		}
		if(one.defaultValue) variables_.emplace(one.name, plain(one.type, *one.defaultValue));
		else if(one.type.required) wrong("\"$" + one.name + "\" is missing: it is " + one.type.text() + ".", at);
	}
}

json Planner::sentValue(const TypeRef& type, const json& sent, const std::string& at) const {
	if(sent.is_null()) {
		if(type.required) wrong("This is " + type.text() + ", and never null.", at);
		return nullptr;
	}
	if(type.of) {
		if(!sent.is_array()) return json::array({sentValue(*type.of, sent, at)});
		json list = json::array();
		for(const json& item : sent)
			list.push_back(sentValue(*type.of, item, at + "[" + std::to_string(list.size()) + "]"));
		return list;
	}
	const Type& named = *schema_.type(type.name);
	if(named.kind == Type::Kind::Input) return sentObject(named, sent, at);
	std::optional<json> value = scalarOf(named, sent);
	if(!value) wrong("This is " + type.text() + ".", at);
	return std::move(*value);
}

json Planner::sentObject(const Type& type, const json& sent, const std::string& at) const {
	if(!sent.is_object()) wrong("This is " + type.name + ", an object.", at);
	json made = json::object();
	for(const auto& [name, member] : sent.items()) {
		const InputValue* input = type.input(name);
		if(!input) wrong("There is no \"" + name + "\" in " + type.name + ".", at);
		made[partOf(*input)] = sentValue(input->type, member, std::string(at).append(".").append(name));
	}
	for(const InputValue& input : type.inputs)
		if(input.type.required && !input.defaultValue && !made.contains(partOf(input)))
			wrong("\"" + input.name + "\" is missing: it is " + input.type.text() + ".", at + "." + input.name);
	return made;
}

std::optional<json> Planner::valueOf(const TypeRef& type, const Value& value) const {
	if(value.kind != Value::Kind::Variable) return plain(type, value);
	const auto found = variables_.find(value.text);
	if(found == variables_.end()) return std::nullopt;
	return found->second;
}

json Planner::plain(const TypeRef& type, const Value& value) const {
	if(value.kind == Value::Kind::Null) return nullptr;
	if(type.of) {
		json list = json::array();
		if(value.kind != Value::Kind::List) list.push_back(plain(*type.of, value));
		for(const Value& item : value.items) list.push_back(valueOf(*type.of, item).value_or(json()));
		return list;
	}
	const Type& named = *schema_.type(type.name);
	if(named.holds == Holds::Anything) return anything(value);
	return named.kind == Type::Kind::Input ? objectOf(named, value) : leafOf(named, value);
}

json Planner::objectOf(const Type& type, const Value& value) const {
	json made = json::object();
	for(const auto& [name, member] : value.fields) {
		const InputValue& input = *type.input(name);
		std::optional<json> one = valueOf(input.type, member);
		if(one) made[partOf(input)] = std::move(*one);
		else if(input.type.required && !input.defaultValue)
			wrong("\"$" + member.text + "\" is missing.", "variables." + member.text);
	}
	return made;
}

json Planner::leafOf(const Type& type, const Value& value) {
	if(type.kind == Type::Kind::Enum) return choiceOf(type, value.text).value_or(json());
	if(value.kind == Value::Kind::Boolean) return value.truth;
	const bool number = value.kind == Value::Kind::Int || value.kind == Value::Kind::Float;
	if(number && type.holds != Holds::Id) return numberOf(value.text);
	if(type.holds == Holds::Moment) return server::momentOf(value.text).value_or(0);
	return value.text;
}

json Planner::anything(const Value& value) const {
	switch(value.kind) {
	case Value::Kind::Null:
		break;
	case Value::Kind::Int:
	case Value::Kind::Float:
		return numberOf(value.text);
	case Value::Kind::String:
	case Value::Kind::Enum:
		return value.text;
	case Value::Kind::Boolean:
		return value.truth;
	case Value::Kind::Variable: {
		const auto found = variables_.find(value.text);
		return found == variables_.end() ? json() : found->second;
	}
	case Value::Kind::List: {
		json list = json::array();
		for(const Value& item : value.items) list.push_back(anything(item));
		return list;
	}
	case Value::Kind::Object: {
		json made = json::object();
		for(const auto& [name, member] : value.fields) made[name] = anything(member);
		return made;
	}
	}
	return nullptr;
}

bool Planner::taken(const Selection& selection) const {
	return std::ranges::all_of(selection.directives, [&](const Directive& one) {
		const std::optional<json> when =
		    valueOf({.name = "Boolean", .required = true, .of = nullptr}, one.arguments.front().value);
		if(!when || !when->is_boolean()) wrong("\"@" + one.name + "\" needs true or false.", "@" + one.name);
		return *when == (one.name == "include");
	});
}

void Planner::gather(const Type& type, const std::vector<Selection>& selections, std::vector<Group>& into) const {
	for(const Selection& one : selections) {
		if(!taken(one)) continue;
		if(one.kind == Selection::Kind::Field) {
			const auto found = std::ranges::find(into, one.key(), &Group::key);
			if(found == into.end()) into.push_back({one.key(), {&one}});
			else found->from.push_back(&one);
			continue;
		}
		const Fragment* fragment = one.kind == Selection::Kind::Spread ? document_.fragment(one.name) : nullptr;
		const std::string& on = fragment ? fragment->on : one.on;
		const Type* to = on.empty() ? &type : schema_.type(on);
		if(to && Schema::is(type, *to)) gather(type, fragment ? fragment->selections : one.selections, into);
	}
}

std::vector<Step> Planner::made(const Type& type, const std::vector<Group>& groups) const {
	std::vector<Step> steps;
	steps.reserve(groups.size());
	for(const Group& group : groups) {
		const Selection& first = *group.from.front();
		const Field* field = Schema::field(type, first.name);
		if(!field) continue; // validate() found it: it is there
		Step step{.key = group.key, .field = field, .from = group.from, .at = first.at};
		for(const Given& given : first.arguments) {
			const InputValue& argument = *field->argument(given.name);
			std::optional<json> value = valueOf(argument.type, given.value);
			if(value) step.arguments[partOf(argument)] = std::move(*value);
		}
		for(const InputValue& argument : field->arguments)
			if(argument.type.required && !argument.defaultValue &&
			   step.arguments.value(partOf(argument), json()).is_null())
				wrong("\"" + argument.name + "\" is missing: it is " + argument.type.text() + ".", argument.name);
		const Type* inner = schema_.type(field->type.named());
		if(inner && inner->kind == Type::Kind::Object) step.steps = this->steps(*inner, group.from);
		steps.push_back(std::move(step));
	}
	return steps;
}

std::vector<Step> Planner::steps(const Type& type, const std::vector<const Selection*>& from) const {
	std::vector<Group> groups;
	for(const Selection* one : from) gather(type, one->selections, groups);
	return made(type, groups);
}

std::vector<Step> Planner::steps(const Type& type, const Operation& operation) const {
	std::vector<Group> groups;
	gather(type, operation.selections, groups);
	return made(type, groups);
}

} // namespace affresco::graphql
