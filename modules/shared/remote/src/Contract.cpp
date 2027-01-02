/// @file
/// A contract read, and what a client writes checked against it.

#include "affresco/remote/Contract.hpp"

#include <algorithm>
#include <format>
#include <cstdint>
#include <utility>

namespace affresco::remote {

namespace {

/// Fails at a place. @param at The place. @param message What is wrong. @throws DocumentError Always.
[[noreturn]] void wrong(const std::string& at, const std::string& message) { throw DocumentError(at + ": " + message); }

/// A member of an object. @param object It, or anything else. @param key The member's name. @return It, or null.
const json& member(const json& object, std::string_view key) {
	static const json none;
	if(!object.is_object()) return none;
	const auto found = object.find(key);
	return found == object.end() ? none : *found;
}

/// Whether a flag is set. @param object What has it. @param key The flag. @return Whether it is `true`.
bool flagged(const json& object, std::string_view key) {
	const json& flag = member(object, key);
	return flag.is_boolean() && flag.get<bool>();
}

/// The kind of a type. @param type The type. @return `integer`; "" if it says none.
std::string kindOf(const json& type) {
	const json& kind = member(type, "type");
	return kind.is_string() ? kind.get<std::string>() : std::string();
}

/// Names one after another. @param names They. @return `a, b, c`, the first twenty.
std::string listed(const std::vector<std::string>& names) {
	std::string all;
	for(std::size_t i = 0; i < names.size() && i < 20; ++i) all.append(all.empty() ? "" : ", ").append(names[i]);
	return names.size() > 20 ? all + "..." : all;
}

/// The names of an object's members. @param object It. @return They.
std::vector<std::string> keysOf(const json& object) {
	std::vector<std::string> names;
	if(object.is_object())
		for(const auto& [name, value] : object.items()) names.push_back(name);
	return names;
}

/// The names of a pull, those that go further too. @param pull It. @return They.
std::vector<std::string> pullNames(const json& pull) {
	std::vector<std::string> names;
	if(!pull.is_array()) return names;
	for(const json& part : pull) {
		if(part.is_string()) names.push_back(part.get<std::string>());
		else
			for(std::string& name : keysOf(part)) names.push_back(std::move(name));
	}
	return names;
}

/// The pull under a name of a pull. @param pull The outer pull. @param name The name. @return It, or null.
const json& inside(const json& pull, std::string_view name) {
	static const json none;
	if(!pull.is_array()) return none;
	for(const json& part : pull)
		if(const json& found = member(part, name); !found.is_null()) return found;
	return none;
}

/// Whether a value is worked out later: a text that holds an expression. @param value It. @return Whether it is.
bool computed(const json& value) { return value.is_string() && value.get_ref<const std::string&>().contains("{{"); }

/// The code points of a UTF-8 text. @param text It. @return How many.
std::size_t characters(const std::string& text) {
	return static_cast<std::size_t>(
	    std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

/// Checks a value against a bound of its type. @param type The type. @param key `minimum`... @param value The value's
/// measure. @param most Whether the bound is the most it may be. @return Whether it holds, or isn't there.
bool within(const json& type, const char* key, double value, bool most) {
	const json& bound = member(type, key);
	return !bound.is_number() || (most ? value <= bound.get<double>() : value >= bound.get<double>());
}

/// Checks a number. @param type Its type. @param kind `integer` or `number`. @param value It. @param at Its place.
/// @return What is wrong, or std::nullopt.
std::optional<std::string> numberMismatch(const json& type, const std::string& kind, const json& value,
                                          const std::string& at) {
	if(kind == "integer" ? !value.is_number_integer() : !value.is_number())
		return at + ": expected " + (kind == "integer" ? "a whole number" : "a number");
	if(!within(type, "minimum", value.get<double>(), false)) return at + ": at least " + member(type, "minimum").dump();
	if(!within(type, "maximum", value.get<double>(), true)) return at + ": at most " + member(type, "maximum").dump();
	return std::nullopt;
}

/// Checks a list and what is in it. @param type Its type. @param value It. @param at Its place.
/// @return What is wrong first, or std::nullopt.
std::optional<std::string> listMismatch(const json& type, const json& value, const std::string& at) {
	if(!value.is_array()) return at + ": expected a list";
	if(!within(type, "maxItems", static_cast<double>(value.size()), true))
		return at + ": at most " + member(type, "maxItems").dump();
	for(std::size_t i = 0; i < value.size(); ++i)
		if(auto found = mismatch(member(type, "of"), value[i], std::format("{}[{}]", at, i))) return found;
	return std::nullopt;
}

/// Checks the members of an object, or the arguments of a call. @param types Each name's type. @param value The object.
/// @param at Its place. @return What is wrong first, or std::nullopt.
std::optional<std::string> membersMismatch(const json& types, const json& value, const std::string& at) {
	if(!value.is_object()) return at + ": expected a map";
	for(const auto& [name, given] : value.items()) {
		const json& type = member(types, name);
		const std::string place = std::format("{}.{}", at, name);
		if(type.is_null())
			return place + ": there is no such name" +
			       (types.is_object() && !types.empty() ? " (there are " + listed(keysOf(types)) + ")" : "");
		if(!given.is_null())
			if(auto found = mismatch(type, given, place)) return found;
	}
	if(types.is_object())
		for(const auto& [name, type] : types.items())
			if(flagged(type, "required") && member(value, name).is_null())
				return std::format("{}.{}: it is needed", at, name);
	return std::nullopt;
}

/// Checks a value that is one of a few. @param type Its type. @param value It. @param at Its place.
/// @return What is wrong, or std::nullopt.
std::optional<std::string> enumMismatch(const json& type, const json& value, const std::string& at) {
	const json& values = member(type, "values");
	if(!values.is_array() || std::ranges::contains(values, value)) return std::nullopt;
	std::vector<std::string> names;
	for(const json& one : values) names.push_back(one.is_string() ? one.get<std::string>() : one.dump());
	return at + ": expected one of " + listed(names);
}

/// Checks a text, or the id a reference holds. @param type Its type. @param value It. @param at Its place.
/// @return What is wrong, or std::nullopt.
std::optional<std::string> textMismatch(const json& type, const json& value, const std::string& at) {
	if(!value.is_string()) return at + ": expected a text";
	const auto length = static_cast<double>(characters(value.get_ref<const std::string&>()));
	if(within(type, "maxLength", length, true)) return std::nullopt;
	return at + ": at most " + member(type, "maxLength").dump() + " characters";
}

/// The type of an argument, whichever way it is written: a type, or `{"type": a type, "description"}`.
/// @param argument The argument. @return Its type.
json typeOf(const json& argument) {
	const json& type = member(argument, "type");
	return type.is_object() ? type : argument;
}

/// Counts names, and checks how deep a value nests. @param value It. @param at Its place. @param depth How deep it is.
/// @param count The names so far.
void bound(const json& value, const std::string& at, int depth, std::size_t& count) {
	if(depth > 4 * ContractLimits::depth) wrong(at, "too deep");
	if(!value.is_structured()) return;
	count += value.size();
	if(count > 8 * ContractLimits::names) wrong(at, "too large");
	for(const json& inner : value) bound(inner, at, depth + 1, count);
}

/// Whether a name can follow a "." in a step. @param name It. @return Whether it can.
bool usable(const std::string& name) {
	return !name.empty() && name.size() <= 64 && name.find_first_of(".:/{} \"") == std::string::npos;
}

/// What a field's value looks like, as typed state says it. @param type The field's type. @return A type.
json fieldShape(const json& type) {
	const std::string kind = kindOf(type);
	if(kind == "list" || kind == "object") return true; // read as it is
	if(kind == "integer" || kind == "number" || kind == "boolean") return {{"type", kind}};
	return {{"type", "string"}};
}

} // namespace

std::optional<std::string> mismatch(const json& type, const json& value, const std::string& at) {
	if(computed(value)) return std::nullopt;
	const std::string kind = kindOf(type);
	if(kind == "integer" || kind == "number") return numberMismatch(type, kind, value, at);
	if(kind == "boolean") return value.is_boolean() ? std::nullopt : std::optional(at + ": expected true or false");
	if(kind == "list") return listMismatch(type, value, at);
	if(kind == "object") return membersMismatch(member(type, "fields"), value, at);
	if(kind == "enum") return enumMismatch(type, value, at);
	return kind == "string" || kind == "reference" ? textMismatch(type, value, at) : std::nullopt;
}

Contract::Contract(json document, const std::string& at) : document_(std::move(document)) {
	if(member(document_, "format") != json(contractFormat))
		wrong(at, "expected a contract (" + std::string(contractFormat) + ")");
	if(member(document_, "version") != 1) wrong(at, "this reads version 1 of a contract");
	std::size_t count = 0;
	bound(document_, at, 0, count);
	for(const char* section : {"models", "queries", "commands", "topics", "rules"}) {
		const json& all = member(document_, section);
		if(!all.is_null() && !all.is_object()) wrong(at + "." + section, "expected a map");
		for(const std::string& name : keysOf(all)) {
			if(!usable(name)) wrong(at + "." + section, "a name of 1 to 64 letters and digits");
			const bool sentence = std::string_view(section) == "rules";
			if(sentence ? !all[name].is_string() : !all[name].is_object())
				wrong(std::format("{}.{}.{}", at, section, name), sentence ? "expected a sentence" : "expected a map");
		}
	}
}

const json* Contract::named(std::string_view section, std::string_view name) const {
	const json& found = member(member(document_, section), name);
	return found.is_null() ? nullptr : &found;
}

std::string Contract::text(const char* key) const {
	const json& value = member(document_, key);
	return value.is_string() ? value.get<std::string>() : std::string();
}

std::string Contract::server() const {
	const std::string name = text("server");
	return usable(name) ? name : std::string(); // it is put into sentences that people read
}

std::vector<std::string> Contract::names(std::string_view section) const { return keysOf(member(document_, section)); }

std::string Contract::about(const json& one) {
	const json& about = member(one, "about");
	return about.is_string() ? about.get<std::string>() : std::string();
}

const json* Contract::model(std::string_view word) const {
	const json& models = member(document_, "models");
	if(const json& found = member(models, word); !found.is_null()) return &found;
	if(models.is_object())
		for(const auto& [name, model] : models.items())
			if(const json& one = member(model, "one"); one.is_string() && one.get_ref<const std::string&>() == word)
				return &model;
	return nullptr;
}

json Contract::argumentTypes(const json& one) {
	json types = json::object();
	if(const json& arguments = member(one, "arguments"); arguments.is_object())
		for(const auto& [name, argument] : arguments.items()) types[name] = typeOf(argument);
	return types;
}

const json* Contract::returned(const json& one) const {
	const json& returns = member(one, "returns");
	const json& word = returns.is_object() ? member(returns, "of") : returns;
	return word.is_string() ? model(word.get_ref<const std::string&>()) : nullptr;
}

std::pair<const json*, bool> Contract::beyond(const json& model, std::string_view name) const {
	if(const json& to = member(member(member(model, "fields"), name), "to"); to.is_string())
		return {this->model(to.get_ref<const std::string&>()), false};
	const json& relation = member(member(model, "has"), name);
	const json& of = member(relation, "of");
	return {of.is_string() ? this->model(of.get_ref<const std::string&>()) : nullptr, kindOf(relation) == "many"};
}

void Contract::checkArguments(const json& one, const json& with, const std::string& at) {
	if(computed(with)) return;
	if(const auto found = membersMismatch(argumentTypes(one), with.is_null() ? json::object() : with, at))
		throw DocumentError(*found);
}

std::string Contract::missing(const json& one, const json& with) {
	const json types = argumentTypes(one);
	for(const auto& [name, type] : types.items())
		if(flagged(type, "required") && member(with, name).is_null()) return name;
	return "";
}

void Contract::checkPull(const json& query, const json& pull, const std::string& at) const {
	if(!pull.is_null()) checkLevel(member(query, "pull"), returned(query), pull, at);
}

void Contract::checkLevel(const json& given, const json* model, const json& pull, const std::string& at) const {
	if(!pull.is_array()) wrong(at, "expected a list of names: [state total {:lines [count]}]");
	const std::vector<std::string> names =
	    given.is_null() && model ? keysOf(member(*model, "fields")) : pullNames(given);
	const auto known = [&](const std::string& name) {
		if(name != "id" && !names.empty() && std::ranges::find(names, name) == names.end())
			wrong(at + "." + name, "the answer has no \"" + name + "\" (it gives " + listed(names) + ")");
	};
	for(const json& part : pull) {
		if(part.is_string()) {
			known(part.get<std::string>());
			continue;
		}
		if(!part.is_object()) wrong(at, "expected names, and maps to go further");
		for(const auto& [name, inner] : part.items()) {
			known(name);
			const json* next = model ? beyond(*model, name).first : nullptr;
			const std::string place = std::format("{}.{}", at, name);
			if(model && !next) wrong(place, "it leads to no other record");
			checkLevel(inside(given, name), next, inner, place);
		}
	}
}

json Contract::recordShape(const json* model, const json& pull, int depth) const {
	if(!model || depth > ContractLimits::depth) return true;
	const json& fields = member(*model, "fields");
	json properties = {{"id", {{"type", "string"}}}};
	if(pull.is_null()) {
		for(const std::string& name : keysOf(fields)) properties[name] = fieldShape(fields[name]);
	} else {
		for(const std::string& name : pullNames(pull)) {
			const auto [next, many] = beyond(*model, name);
			const json& deeper = inside(pull, name);
			if(deeper.is_null() || !next) {
				properties[name] = fieldShape(member(fields, name));
				continue;
			}
			json shape = recordShape(next, deeper, depth + 1);
			properties[name] = many ? json{{"type", "array"}, {"items", std::move(shape)}} : std::move(shape);
		}
	}
	return {{"type", "object"}, {"properties", std::move(properties)}, {"additionalProperties", false}};
}

json Contract::shapeOf(const json& query, const json& pull) const {
	const json* model = returned(query);
	if(!model) return true;
	json shape = recordShape(model, pull.is_null() ? member(query, "pull") : pull, 0);
	if(member(query, "returns").is_string()) return shape;
	return {{"type", "array"}, {"items", std::move(shape)}};
}

} // namespace affresco::remote
