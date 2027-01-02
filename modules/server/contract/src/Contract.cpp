/// @file
/// A contract's document: written from one, read into one, and its text (Contract.hpp).

#include "affresco/contract/Contract.hpp"

#include "Types.hpp"

#include <affresco/notation/Notation.hpp>

#include <algorithm>

namespace affresco::contract {

namespace {

/// The one of a name. @param all Where to look. @param name The name. @return It, or nullptr.
template <typename Kind> const Kind* named(const std::vector<Kind>& all, std::string_view name) {
	const auto found = std::ranges::find(all, name, &Kind::name);
	return found == all.end() ? nullptr : &*found;
}

/// The word a contract calls a model's records by. @param contract The contract. @param name The model.
/// @return Its `:one`, or its name where another model has that word.
std::string wordOf(const Contract& contract, const std::string& name) {
	const Model* model = contract.model(name);
	if(!model || model->one.empty()) return name;
	const auto same = [&](const Model& other) {
		return other.name != name && (other.one == model->one || other.name == model->one);
	};
	return std::ranges::any_of(contract.models, same) ? name : model->one;
}

/// Fields as data. @param fields They. @return `{"name": type}`.
json typesOf(const std::vector<Field>& fields) {
	json types = json::object();
	for(const Field& field : fields) types[field.name] = field.type;
	return types;
}

/// Arguments as data. @param arguments They. @return `{"name": type}`, each type with the argument's `description`.
json argumentsOf(const std::vector<Argument>& arguments) {
	json all = json::object();
	for(const Argument& argument : arguments) {
		json& one = all[argument.name] = argument.type;
		if(!argument.about.empty()) one["description"] = argument.about;
	}
	return all;
}

/// A model as data. @param model It. @return It.
json written(const Model& model) {
	json one = {{"one", model.one}, {"about", model.about}, {"fields", typesOf(model.fields)}};
	for(const Relation& relation : model.has)
		one["has"][relation.name] = {{"type", relation.many ? "many" : "one"}, {"of", relation.model}};
	return one;
}

/// A query as data. @param contract Whose. @param query It. @return It.
json written(const Contract& contract, const Query& query) {
	json one = {{"about", query.about}};
	if(!query.arguments.empty()) one["arguments"] = argumentsOf(query.arguments);
	if(!query.returns.empty()) {
		const std::string word = wordOf(contract, query.returns);
		one["returns"] = query.one ? json(word) : json{{"type", "list"}, {"of", word}};
	}
	if(!query.pull.is_null()) one["pull"] = query.pull;
	if(!query.refuses.empty()) one["refuses"] = query.refuses;
	return one;
}

/// A command as data. @param contract Whose. @param command It. @return It.
json written(const Contract& contract, const Command& command) {
	json one = {{"about", command.about}};
	if(!command.arguments.empty()) one["arguments"] = argumentsOf(command.arguments);
	if(!command.returns.empty()) one["returns"] = wordOf(contract, command.returns);
	if(command.reads) one["reads"] = true;
	if(command.undo) one["undo"] = command.undo->empty() ? json(true) : json(*command.undo);
	one["refuses"] = command.refuses;
	if(!command.outside.empty()) one["outside"] = command.outside;
	return one;
}

/// Reads the parts of a contract's document, counting them.
class Reader {
public:
	/// Reads a whole one. @param document It. @return The contract.
	Contract read(const json& document) {
		if(!document.is_object() || document.value("format", json()) != json(contractFormat))
			wrong("format", "expected " + std::string(contractFormat));
		if(document.value("version", json()) != contractVersion)
			wrong("version", "this reads version " + std::to_string(contractVersion));
		Contract contract;
		contract.server = text(document, "server", "");
		contract.role = text(document, "role", "");
		contract.commit = text(document, "commit", "", false);
		contract.ask = flagOf(document, "ask");
		each(document, "models", "", [&](const std::string& name, const json& one, const std::string& at) {
			contract.models.push_back(model(name, one, at));
		});
		each(document, "queries", "", [&](const std::string& name, const json& one, const std::string& at) {
			contract.queries.push_back(query(contract, name, one, at));
		});
		each(document, "commands", "", [&](const std::string& name, const json& one, const std::string& at) {
			contract.commands.push_back(command(contract, name, one, at));
		});
		each(document, "topics", "", [&](const std::string& name, const json& one, const std::string& at) {
			contract.topics.push_back({name, text(one, "about", at, false), fields(one, at)});
		});
		each(document, "rules", "", [&](const std::string& name, const json& one, const std::string& at) {
			if(!one.is_string()) wrong(at, "expected the rule's sentence");
			contract.rules.emplace_back(name, one.get<std::string>());
		});
		return contract;
	}

private:
	/// A place inside another. @param at The place. @param key The key. @return It.
	static std::string in(const std::string& at, const std::string& key) { return at.empty() ? key : at + "." + key; }
	/// The text of a key. @param one What has it. @param key The key. @param at Its place. @param required Whether it
	/// must be there. @return It, or "".
	static std::string text(const json& one, const char* key, const std::string& at, bool required = true) {
		const auto found = one.is_object() ? one.find(key) : one.end();
		if(found == one.end() && !required) return "";
		if(found == one.end() || !found->is_string()) wrong(in(at, key), "expected a text");
		return found->get<std::string>();
	}
	/// Reads each member of a key's map. @param one What has it. @param key The key. @param at Its place.
	/// @param take Is given each: its name, it and its place.
	template <typename Take> void each(const json& one, const char* key, const std::string& at, const Take& take) {
		if(!one.is_object()) wrong(at, "expected a map");
		const auto found = one.find(key);
		if(found == one.end()) return;
		if(!found->is_object()) wrong(in(at, key), "expected a map");
		for(const auto& [name, member] : found->items()) {
			const std::string place = in(in(at, key), name);
			if(name.empty()) wrong(place, "expected a name");
			countName(count_, place);
			take(name, member, place);
		}
	}
	/// The names in a key's list. @param one What has it. @param key The key. @param at Its place. @return They.
	std::vector<std::string> names(const json& one, const char* key, const std::string& at) {
		std::vector<std::string> all;
		const auto found = one.find(key);
		if(found == one.end()) return all;
		if(!found->is_array()) wrong(in(at, key), "expected a list");
		for(const json& name : *found) {
			if(!name.is_string()) wrong(in(at, key), "expected texts");
			countName(count_, in(at, key));
			all.push_back(name.get<std::string>());
		}
		return all;
	}
	/// Reads `fields`. @param one What has them. @param at Its place. @return They.
	std::vector<Field> fields(const json& one, const std::string& at) {
		std::vector<Field> all;
		each(one, "fields", at, [&](const std::string& name, const json& type, const std::string& place) {
			checkType(type, place, 0, count_);
			all.push_back({name, type});
		});
		return all;
	}
	/// Reads `arguments`: each a type with its `description`, or `{:type ... :description ...}` as a program has it.
	/// @param one What has them. @param at Its place. @return They.
	std::vector<Argument> arguments(const json& one, const std::string& at) {
		std::vector<Argument> all;
		each(one, "arguments", at, [&](const std::string& name, const json& argument, const std::string& place) {
			std::string about = text(argument, "description", place, false);
			const bool apart = argument.contains("type") && argument["type"].is_object();
			json type = apart ? argument["type"] : argument;
			checkType(type, place, 0, count_);
			if(about.empty()) about = type.value("description", "");
			type.erase("description");
			all.push_back({name, std::move(type), std::move(about)});
		});
		return all;
	}
	/// Reads a model. @param name Its name. @param one It. @param at Its place. @return It.
	Model model(const std::string& name, const json& one, const std::string& at) {
		Model made{name, text(one, "one", at, false), text(one, "about", at, false), fields(one, at), {}};
		each(one, "has", at, [&](const std::string& relation, const json& end, const std::string& place) {
			const std::string kind = text(end, "type", place);
			if(kind != "many" && kind != "one") wrong(place, "expected (many :of model) or (one :of model)");
			made.has.push_back({relation, text(end, "of", place), kind == "many"});
		});
		return made;
	}
	/// The model a word names. @param contract Whose. @param word Its name, or its word for a record. @param at The
	/// place.
	/// @return Its name.
	static std::string modelOf(const Contract& contract, const std::string& word, const std::string& at) {
		if(contract.model(word)) return word;
		const auto found = std::ranges::find(contract.models, word, &Model::one);
		if(found == contract.models.end()) wrong(at, "no model calls a record \"" + word + "\"");
		return found->name;
	}
	/// Checks a pull. @param pull It. @param at Its place. @param depth How deep it is.
	void checkPull(const json& pull, const std::string& at, int depth) {
		if(!pull.is_array() || depth > Limits::depth) wrong(at, "expected a list of names, at most 8 levels deep");
		for(const json& part : pull) {
			countName(count_, at);
			if(part.is_string()) continue;
			if(!part.is_object()) wrong(at, "expected names, and maps to go further");
			for(const auto& [name, inner] : part.items())
				checkPull(inner, std::string(at).append(".").append(name), depth + 1);
		}
	}
	/// Reads a query. @param contract Whose. @param name Its name. @param one It. @param at Its place. @return It.
	Query query(const Contract& contract, const std::string& name, const json& one, const std::string& at) {
		Query made;
		made.name = name;
		made.about = text(one, "about", at, false);
		made.arguments = arguments(one, at);
		if(const auto returns = one.find("returns"); returns != one.end()) {
			made.one = returns->is_string();
			made.returns = modelOf(
			    contract, made.one ? text(one, "returns", at) : text(*returns, "of", at + ".returns"), at + ".returns");
		}
		made.pull = one.value("pull", json());
		if(!made.pull.is_null()) checkPull(made.pull, at + ".pull", 0);
		made.refuses = names(one, "refuses", at);
		return made;
	}
	/// Reads a command. @param contract Whose. @param name Its name. @param one It. @param at Its place. @return It.
	Command command(const Contract& contract, const std::string& name, const json& one, const std::string& at) {
		Command made;
		made.name = name;
		made.about = text(one, "about", at, false);
		made.arguments = arguments(one, at);
		if(one.contains("returns")) made.returns = modelOf(contract, text(one, "returns", at), at + ".returns");
		made.reads = flagOf(one, "reads");
		if(flagOf(one, "undo")) made.undo = "";
		else if(one.contains("undo") && one["undo"] != false) made.undo = text(one, "undo", at);
		made.refuses = names(one, "refuses", at);
		made.outside = names(one, "outside", at);
		return made;
	}

	std::size_t count_ = 0; ///< The names read so far.
};

} // namespace

const Model* Contract::model(std::string_view name) const { return named(models, name); }
const Query* Contract::query(std::string_view name) const { return named(queries, name); }
const Command* Contract::command(std::string_view name) const { return named(commands, name); }
const Topic* Contract::topic(std::string_view name) const { return named(topics, name); }

json toJson(const Contract& contract) {
	json document = {{"format", contractFormat},  {"version", contractVersion}, {"server", contract.server},
	                 {"role", contract.role},     {"commit", contract.commit},  {"models", json::object()},
	                 {"queries", json::object()}, {"commands", json::object()}, {"topics", json::object()},
	                 {"rules", json::object()}};
	for(const Model& model : contract.models) document["models"][model.name] = written(model);
	for(const Query& query : contract.queries) document["queries"][query.name] = written(contract, query);
	for(const Command& command : contract.commands) document["commands"][command.name] = written(contract, command);
	for(const Topic& topic : contract.topics)
		document["topics"][topic.name] = {{"about", topic.about}, {"fields", typesOf(topic.fields)}};
	for(const auto& [name, sentence] : contract.rules) document["rules"][name] = sentence;
	if(contract.ask) document["ask"] = true;
	return document;
}

Contract contractFrom(const json& document) { return Reader().read(document); }

std::string write(const Contract& contract) {
	return ";;; " + contract.role + ".contract.lisp --- what " + contract.server + " offers the role " + contract.role +
	       ".\n;;; Derived from the server's program, never edited: `affrescoui contract` writes it again.\n" +
	       notation::write(toJson(contract), notation::Notation::Lisp);
}

Contract read(std::string_view text) {
	if(text.size() > Limits::bytes) wrong("text", "it is too long");
	return contractFrom(notation::read(text, notation::Notation::Lisp));
}

} // namespace affresco::contract
