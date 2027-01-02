/// @file
/// Derives a role's schema from its contract (Schema.hpp).

#include "affresco/graphql/Schema.hpp"

#include "Introspection.hpp"
#include "Names.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <utility>

namespace affresco::graphql {

namespace {

/// A scalar there may be.
struct Scalar {
	const char* name;      ///< Its name.
	Holds holds;           ///< What it holds.
	const char* about;     ///< Its sentence; "" for GraphQL's own.
	const char* specified; ///< Where it is specified, or "".
};

/// The scalars, GraphQL's own first.
constexpr auto scalars = std::to_array<Scalar>({
    {"String", Holds::Text, "", ""},
    {"Int", Holds::Whole, "", ""},
    {"Float", Holds::Decimal, "", ""},
    {"Boolean", Holds::Truth, "", ""},
    {"ID", Holds::Id, "", ""},
    {"Date", Holds::Text, "A day: 2027-01-15.", ""},
    {"DateTime", Holds::Moment, "A moment: 2027-01-15T19:30:00Z.", "https://www.rfc-editor.org/rfc/rfc3339"},
    {"File", Holds::Text, "A link to a file, which ends.", ""},
    {"JSON", Holds::Anything, "Any value.", "https://www.rfc-editor.org/rfc/rfc8259"},
});

/// A type by its name. @param name It. @param required Whether it is never null. @return It.
TypeRef named(std::string name, bool required = false) {
	return {.name = std::move(name), .required = required, .of = nullptr};
}
/// A list. @param of What of; each is always there. @param required Whether the list is never null. @return It.
TypeRef listOf(TypeRef of, bool required = false) {
	of.required = true;
	return {.name = "", .required = required, .of = std::make_shared<const TypeRef>(std::move(of))};
}

/// A flag of a contract's type. @param type The type. @param flag `required`. @return Whether it is set.
bool has(const json& type, const char* flag) {
	const auto found = type.find(flag);
	return found != type.end() && found->is_boolean() && found->get<bool>();
}
/// A text of a contract's type. @param type The type. @param key `to`. @return It, or "".
std::string textOf(const json& type, const char* key) {
	const auto found = type.find(key);
	return found != type.end() && found->is_string() ? found->get<std::string>() : std::string();
}
/// A member of an address. @param address The address. @param key The member. @return `/models/dishes`.
std::string under(const std::string& address, const std::string& key) {
	return (json::json_pointer(address) / key).to_string();
}

/// Two sentences on lines of their own. @param one One, or "". @param other Another. @return They.
std::string joined(const std::string& one, const std::string& other) {
	return one.empty() ? other : one + "\n" + other;
}

/// Names the enums of a contract. A model has no name for one, so it takes its field's, `Course`; where two that differ
/// would, each takes its owner's too: `OrderState`, `LineState`.
class Enums {
public:
	/// Finds those of a type. @param type The type. @param owner What has it: `Order`. @param name The field.
	void gather(const json& type, const std::string& owner, const std::string& name) {
		if(!type.is_object()) return;
		const std::string kind = textOf(type, "type");
		if(kind == "list") return gather(type.value("of", json()), owner, oneOf(name));
		if(kind == "object") {
			const json fields = type.value("fields", json::object());
			for(const auto& [inner, member] : fields.items()) gather(member, owner + typeName(name), inner);
		}
		if(kind != "enum") return;
		auto& alike = found_[typeName(name)];
		const json values = type.value("values", json::array());
		if(!std::ranges::contains(alike, values, &std::pair<json, std::string>::first))
			alike.emplace_back(values, owner);
	}
	/// The name of one. @param name The field. @param type Its type. @param taken Gets the name, the first time.
	/// @param isNew Gets whether it is the first time. @return It.
	std::string nameOf(const std::string& name, const json& type, Taken& taken, bool& isNew) {
		const std::string word = typeName(name);
		const json values = type.value("values", json::array());
		const auto& alike = found_[word];
		const auto own = std::ranges::find(alike, values, &std::pair<json, std::string>::first);
		std::string& given = names_[word + " " + values.dump()];
		isNew = given.empty();
		if(isNew) given = taken.take(alike.size() < 2 || own == alike.end() ? word : own->second + word);
		return given;
	}

private:
	std::map<std::string, std::vector<std::pair<json, std::string>>> found_; ///< Values and first owner, by name.
	std::map<std::string, std::string> names_;                               ///< Those given.
};

/// Derives one schema.
class Deriver {
public:
	/// Starts one. @param contract The contract. @param agent Whether it is for an agent.
	Deriver(const contract::Contract& contract, bool agent) : contract_(contract), agent_(agent) {}

	/// Derives it. @return It.
	Schema derived() {
		made_.server = contract_.server;
		made_.role = contract_.role;
		for(const char* own : {"Query", "Mutation", "Subscription", "Node"}) taken_.take(own);
		for(const Scalar& scalar : scalars) taken_.take(scalar.name);
		for(const contract::Model& model : contract_.models)
			records_[model.name] = taken_.take(typeName(model.one.empty() ? model.name : model.one));
		gather();
		node();
		for(const contract::Model& model : contract_.models) record(model);
		Type query{.kind = Type::Kind::Object, .name = "Query"};
		Type mutation{.kind = Type::Kind::Object, .name = "Mutation"};
		Type subscription{.kind = Type::Kind::Object, .name = "Subscription"};
		queries(query, subscription);
		add(std::move(query));
		commands(mutation);
		if(!mutation.fields.empty()) add(std::move(mutation));
		topics(subscription);
		if(!subscription.fields.empty()) add(std::move(subscription));
		addScalars();
		for(Type& type : describingTypes()) add(std::move(type));
		made_.directives = directiveTypes();
		for(std::size_t i = 0; i < made_.types.size(); ++i) made_.places[made_.types[i].name] = i;
		return std::move(made_);
	}

private:
	/// Adds a type. @param type It.
	void add(Type type) { made_.types.push_back(std::move(type)); }
	/// Whether a field is one of this schema's. @param type Its type. @return true unless it is kept from an agent.
	[[nodiscard]] bool shown(const json& type) const { return !agent_ || !has(type, "private"); }

	/// Finds every enum, to name them.
	void gather() {
		for(const contract::Model& model : contract_.models)
			for(const contract::Field& field : model.fields)
				if(shown(field.type)) enums_.gather(field.type, records_[model.name], field.name);
		for(const contract::Query& query : contract_.queries)
			for(const contract::Argument& argument : query.arguments)
				enums_.gather(argument.type, typeName(query.name), argument.name);
		for(const contract::Command& command : contract_.commands)
			for(const contract::Argument& argument : command.arguments)
				enums_.gather(argument.type, typeName(command.name), argument.name);
		for(const contract::Topic& topic : contract_.topics)
			for(const contract::Field& field : topic.fields)
				enums_.gather(field.type, typeName(topic.name), field.name);
	}

	/// The scalars that are used, after the interface.
	void addScalars() {
		std::set<std::string> used{"String", "Boolean", "ID"}; // the schema's own description has them
		for(const Type& type : made_.types) {
			for(const Field& field : type.fields) {
				used.insert(field.type.named());
				for(const InputValue& argument : field.arguments) used.insert(argument.type.named());
			}
			for(const InputValue& input : type.inputs) used.insert(input.type.named());
		}
		std::vector<Type> own;
		for(const Scalar& scalar : scalars)
			if(used.contains(scalar.name))
				own.push_back({.kind = Type::Kind::Scalar,
				               .name = scalar.name,
				               .about = scalar.about,
				               .holds = scalar.holds,
				               .specified = scalar.specified});
		made_.types.insert(made_.types.begin() + 1, std::make_move_iterator(own.begin()),
		                   std::make_move_iterator(own.end()));
	}
	/// The interface of every record.
	void node() {
		Type type{.kind = Type::Kind::Interface, .name = "Node", .about = "A record, which its id names."};
		type.fields.push_back({.name = "id", .type = named("ID", true), .part = "id"});
		add(std::move(type));
	}
	/// A model's type. @param model The model.
	void record(const contract::Model& model) {
		const std::string address = under("/models", model.name);
		Type type{.kind = Type::Kind::Object, .name = records_[model.name], .about = model.about, .model = model.name};
		type.interfaces = {"Node"};
		type.fields.push_back({.name = "id", .type = named("ID", true), .part = "id"});
		Taken names;
		names.take("id");
		const std::size_t place = made_.types.size(); // before the types of its fields
		add({});
		for(const contract::Field& field : model.fields) {
			if(!shown(field.type)) continue;
			type.fields.push_back(
			    {.name = names.take(fieldName(field.name)),
				 .about = textOf(field.type, "description"),
				 .type = given(field.type, type.name, field.name, under(address + "/fields", field.name)),
				 .part = field.name,
				 .address = under(address + "/fields", field.name)});
		}
		for(const contract::Relation& relation : model.has) {
			const auto to = records_.find(relation.model);
			if(to == records_.end()) continue;
			type.fields.push_back({.name = names.take(fieldName(relation.name)),
			                       .type = relation.many ? listOf(named(to->second), true) : named(to->second),
			                       .part = relation.name,
			                       .address = under(address + "/has", relation.name),
			                       .behind = true});
		}
		made_.types[place] = std::move(type);
	}

	/// The type of a value that is read. @param type Its type. @param owner What has it. @param name Its name.
	/// @param address Its place. @return It.
	TypeRef given(const json& type, const std::string& owner, const std::string& name, const std::string& address) {
		const std::string kind = textOf(type, "type");
		const bool required = has(type, "required");
		if(kind == "list")
			return listOf(given(type.value("of", json()), owner, oneOf(name), address + "/of"), required);
		if(kind == "reference") { // the record may be one that isn't there for whoever asks
			const auto to = records_.find(textOf(type, "to"));
			return named(to == records_.end() ? "ID" : to->second);
		}
		if(kind != "object" || type.value("fields", json::object()).empty()) return simple(type, name, required);
		Type inner{.kind = Type::Kind::Object, .name = taken_.take(owner + typeName(name))};
		inner.about = textOf(type, "description");
		const std::size_t place = made_.types.size();
		add({});
		Taken names;
		for(const auto& [part, member] : type["fields"].items()) {
			if(!shown(member)) continue;
			const std::string at = under(address + "/fields", part);
			inner.fields.push_back({.name = names.take(fieldName(part)),
			                        .about = textOf(member, "description"),
			                        .type = given(member, inner.name, part, at),
			                        .part = part,
			                        .address = at});
		}
		TypeRef made = named(inner.name, required);
		made_.types[place] = std::move(inner);
		return made;
	}
	/// The type of a value that is given. @param type Its type. @param owner What has it. @param name Its name.
	/// @param address Its place. @return It.
	TypeRef taken(const json& type, const std::string& owner, const std::string& name, const std::string& address) {
		const std::string kind = textOf(type, "type");
		const bool required = has(type, "required");
		if(kind == "list")
			return listOf(taken(type.value("of", json()), owner, oneOf(name), address + "/of"), required);
		if(kind == "reference") return named("ID", required);
		if(kind != "object" || type.value("fields", json::object()).empty()) return simple(type, name, required);
		Type inner{.kind = Type::Kind::Input, .name = taken_.take(owner + typeName(name))};
		inner.about = textOf(type, "description");
		const std::size_t place = made_.types.size();
		add({});
		Taken names;
		for(const auto& [part, member] : type["fields"].items())
			inner.inputs.push_back(input(member, textOf(member, "description"), names.take(fieldName(part)), part,
			                             inner.name, under(address + "/fields", part)));
		TypeRef made = named(inner.name, required);
		made_.types[place] = std::move(inner);
		return made;
	}
	/// Something that is given. @param type Its type. @param about What it is for. @param name Its name here.
	/// @param part Its name on the server. @param owner What has it. @param address Its place. @return It.
	InputValue input(const json& type, const std::string& about, std::string name, const std::string& part,
	                 const std::string& owner, const std::string& address) {
		InputValue made{.name = std::move(name), .about = about, .part = part, .address = address};
		made.type = taken(type, owner, part, address);
		if(const auto usual = type.find("default"); usual != type.end() && !usual->is_null())
			made.defaultValue = *usual;
		return made;
	}
	/// A type with nothing in it to follow. @param type It. @param name What has it. @param required Whether it is
	/// always there. @return It.
	TypeRef simple(const json& type, const std::string& name, bool required) {
		static const std::map<std::string, const char*, std::less<>> known = {
		    {"string", "String"}, {"integer", "Int"},       {"number", "Float"}, {"boolean", "Boolean"},
		    {"date", "Date"},     {"dateTime", "DateTime"}, {"file", "File"}};
		const std::string kind = textOf(type, "type");
		if(kind != "enum") {
			const auto found = known.find(kind);
			return named(found == known.end() ? "JSON" : found->second, required);
		}
		bool isNew = false;
		std::string called = enums_.nameOf(name, type, taken_, isNew);
		if(isNew) {
			Type made{.kind = Type::Kind::Enum, .name = called};
			Taken names;
			for(const json& value : type.value("values", json::array()))
				if(value.is_string())
					made.values.push_back({names.take(valueName(value.get<std::string>())), value.get<std::string>()});
			add(std::move(made));
		}
		return named(std::move(called), required);
	}

	/// The arguments of a query. @param query The query. @return They.
	std::vector<InputValue> arguments(const contract::Query& query) {
		std::vector<InputValue> made;
		made.reserve(query.arguments.size());
		Taken names;
		for(const contract::Argument& argument : query.arguments)
			made.push_back(input(argument.type, argument.about, names.take(fieldName(argument.name)), argument.name,
			                     typeName(query.name),
			                     under(under("/queries", query.name) + "/arguments", argument.name)));
		return made;
	}
	/// What a pull takes, in words: `id state lines { count }`. @param record The record's type. @param pull The pull.
	/// @return It.
	[[nodiscard]] std::string inWords(const Type& record, const json& pull) const {
		std::string words = "id";
		const auto called = [&](const std::string& part) -> const Field* {
			const auto found = std::ranges::find(record.fields, part, &Field::part);
			return found == record.fields.end() ? nullptr : &*found;
		};
		for(const json& one : pull) {
			if(one.is_string()) {
				if(const Field* field = called(one.get<std::string>())) words += " " + field->name;
				continue;
			}
			for(const auto& [part, inner] : one.items()) {
				const Field* field = called(part);
				const auto to =
				    field ? std::ranges::find(made_.types, field->type.named(), &Type::name) : made_.types.end();
				if(to != made_.types.end()) words += " " + field->name + " { " + inWords(*to, inner) + " }";
			}
		}
		return words;
	}
	/// The queries, asked once and watched. @param query Gets them. @param subscription Gets them too.
	void queries(Type& query, Type& subscription) {
		for(const contract::Query& one : contract_.queries) {
			const std::string name = queryNames_.take(fieldName(one.name));
			Field field{.name = name, .about = one.about, .arguments = arguments(one)};
			field.part = one.name;
			field.address = under("/queries", one.name);
			field.does = Does::Query;
			const auto record = records_.find(one.returns);
			if(record == records_.end()) field.type = named("JSON");
			else if(one.one) field.type = named(record->second);
			else field.type = listOf(named(record->second));
			if(record != records_.end() && one.pull.is_array()) {
				field.pull = one.pull;
				const Type& of = *std::ranges::find(made_.types, record->second, &Type::name);
				field.about = joined(field.about, "It gives: " + inWords(of, one.pull) + ".");
			}
			query.fields.push_back(field);
			field.about = joined(one.about, "It is sent again when it changes.");
			subscription.fields.push_back(std::move(field));
		}
		Field one{.name = queryNames_.take("node"),
		          .about = "One record by its id: its own fields, and the ids of what it refers to."};
		one.arguments.push_back({.name = "id", .about = "Its id.", .type = named("ID", true), .part = "id"});
		one.type = named("Node");
		one.does = Does::Node;
		query.fields.push_back(std::move(one));
	}

	/// The commands. @param mutation Gets them.
	void commands(Type& mutation) {
		Taken names;
		for(const contract::Command& command : contract_.commands) {
			Field field{.name = names.take(fieldName(command.name)), .about = command.about};
			field.part = command.name;
			field.address = under("/commands", command.name);
			field.does = Does::Command;
			if(!command.arguments.empty()) field.arguments.push_back(inputOf(command));
			field.type = named(payload(command));
			mutation.fields.push_back(std::move(field));
		}
		if(!std::ranges::any_of(contract_.commands, [](const auto& one) { return one.undo.has_value(); })) return;
		Type done{.kind = Type::Kind::Object, .name = taken_.take("UndoPayload")};
		done.fields.push_back(
		    {.name = "done", .about = "It was taken back.", .type = named("Boolean", true), .does = Does::Done});
		Field undo{.name = names.take("undo"), .about = "Takes back something done, while that may be."};
		undo.arguments.push_back({.name = "token",
		                          .about = "What the payload of what was done gave as its undo.",
		                          .type = named("ID", true),
		                          .part = "token"});
		undo.type = named(done.name);
		undo.does = Does::Undo;
		add(std::move(done));
		mutation.fields.push_back(std::move(undo));
	}
	/// The one argument of a command that takes any. @param command The command. @return It.
	InputValue inputOf(const contract::Command& command) {
		const std::string address = under("/commands", command.name);
		Type type{.kind = Type::Kind::Input, .name = taken_.take(typeName(command.name) + "Input")};
		std::vector<InputValue> inputs;
		inputs.reserve(command.arguments.size());
		Taken names;
		for(const contract::Argument& argument : command.arguments)
			inputs.push_back(input(argument.type, argument.about, names.take(fieldName(argument.name)), argument.name,
			                       typeName(command.name), under(address + "/arguments", argument.name)));
		const bool required =
		    std::ranges::any_of(inputs, [](const InputValue& one) { return one.type.required && !one.defaultValue; });
		type.inputs = std::move(inputs);
		InputValue made{.name = "input", .type = named(type.name, required), .address = address + "/arguments"};
		add(std::move(type));
		return made;
	}
	/// What a command answers. @param command The command. @return Its type's name.
	std::string payload(const contract::Command& command) {
		Type type{.kind = Type::Kind::Object, .name = taken_.take(typeName(command.name) + "Payload")};
		Taken names;
		if(const auto record = records_.find(command.returns); record != records_.end()) {
			const contract::Model* model = contract_.model(command.returns);
			type.fields.push_back({.name = names.take(fieldName(model->one.empty() ? model->name : model->one)),
			                       .about = "Its own fields, and the ids of what it refers to.",
			                       .type = named(record->second),
			                       .does = Does::Record});
		}
		if(command.undo)
			type.fields.push_back({.name = names.take("undo"),
			                       .about = "What takes it back." + (command.undo->empty() ? "" : " " + *command.undo),
			                       .type = named("ID"),
			                       .does = Does::Token});
		if(type.fields.empty())
			type.fields.push_back(
			    {.name = "done", .about = "It was done.", .type = named("Boolean", true), .does = Does::Done});
		std::string name = type.name;
		add(std::move(type));
		return name;
	}
	/// The topics. @param subscription Gets them.
	void topics(Type& subscription) {
		Taken names = queryNames_;
		for(const contract::Topic& topic : contract_.topics) {
			json type = {
			    {"type", "object"}, {"fields", json::object()}, {"description", topic.about}, {"required", true}};
			for(const contract::Field& field : topic.fields) type["fields"][field.name] = field.type;
			const std::string address = under("/topics", topic.name);
			Field field{.name = names.take(fieldName(topic.name)), .about = topic.about};
			field.part = topic.name;
			field.address = address;
			field.does = Does::Topic;
			field.type = given(type, "", topic.name, address);
			subscription.fields.push_back(std::move(field));
		}
	}

	const contract::Contract& contract_;         ///< The contract.
	bool agent_;                                 ///< Whether it is for an agent.
	Schema made_;                                ///< The schema.
	Taken taken_;                                ///< The types' names.
	Taken queryNames_;                           ///< The names of the queries, and of what is beside them.
	Enums enums_;                                ///< The enums.
	std::map<std::string, std::string> records_; ///< Each model's type.
};

/// A field that every type has. @return It.
const Field& typeNameField() {
	static const Field field{.name = "__typename", .type = named("String", true), .does = Does::Name};
	return field;
}

} // namespace

const InputValue* Field::argument(std::string_view called) const noexcept {
	const auto found = std::ranges::find(arguments, called, &InputValue::name);
	return found == arguments.end() ? nullptr : &*found;
}

const Field* Type::field(std::string_view called) const noexcept {
	const auto found = std::ranges::find(fields, called, &Field::name);
	return found == fields.end() ? nullptr : &*found;
}

const InputValue* Type::input(std::string_view called) const noexcept {
	const auto found = std::ranges::find(inputs, called, &InputValue::name);
	return found == inputs.end() ? nullptr : &*found;
}

const Type* Schema::type(std::string_view name) const noexcept {
	const auto found = places.find(name);
	return found == places.end() ? nullptr : &types[found->second];
}

const Type* Schema::record(std::string_view model) const noexcept {
	const auto found = std::ranges::find(types, model, &Type::model);
	return model.empty() || found == types.end() ? nullptr : &*found;
}

const Type* Schema::root(Operation::Kind kind) const noexcept {
	switch(kind) {
	case Operation::Kind::Mutation:
		return type("Mutation");
	case Operation::Kind::Subscription:
		return type("Subscription");
	case Operation::Kind::Query:
		break;
	}
	return type("Query");
}

const Field* Schema::field(const Type& type, std::string_view name) {
	if(name == "__typename") return &typeNameField();
	if(type.name == "Query")
		for(const Field& field : describingFields())
			if(field.name == name) return &field;
	return type.field(name);
}

bool Schema::is(const Type& object, const Type& other) noexcept {
	return object.name == other.name || std::ranges::contains(object.interfaces, other.name);
}

Schema schemaOf(const contract::Contract& contract, bool agent) { return Deriver(contract, agent).derived(); }

} // namespace affresco::graphql
