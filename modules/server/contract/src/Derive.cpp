/// @file
/// A role's contract, from the server's program (Contract.hpp).

#include "affresco/contract/Contract.hpp"

#include <affresco/server/Program.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <set>

namespace affresco::contract {

namespace {

/// What a value that is read says of its type: its bounds are for who writes it.
constexpr auto readKeys =
    std::to_array<std::string_view>({"type", "required", "private", "values", "to", "of", "fields", "description"});
/// What a type holds that a caller has no use for.
constexpr auto innerKeys = std::to_array<std::string_view>({"unique", "onDelete", "in"});

/// Derives one role's.
class Deriver {
public:
	/// Starts one. @param program The server. @param role The role. @param agent Whether it is for an agent.
	Deriver(const server::Program& program, const std::string& role, bool agent)
	    : program_(program), role_(role), agent_(agent) {}

	/// Derives it. @return It.
	Contract derived() {
		Contract made;
		made.server = program_.server().name;
		made.role = role_;
		made.commit = program_.commit();
		for(const auto& [name, model] : program_.models())
			if(!reading(name).empty()) made.models.push_back(derived(model));
		for(const auto& [name, query] : program_.queries())
			if(offered(query)) made.queries.push_back(derived(query));
		for(const auto& [name, query] : server::Program::ownQueries())
			if(!program_.queries().contains(name) && program_.offers(query, {role_}))
				made.queries.push_back(derived(query));
		std::ranges::sort(made.queries, {}, &Query::name);
		for(const auto& [name, command] : program_.commands())
			if(program_.offers(command, {role_})) made.commands.push_back(derived(command));
		for(const server::Definition* topic : program_.all("deftopic")) {
			if(!names(topic->options, "who")) continue;
			std::vector<Field> fields;
			for(const auto& [name, type] : topic->options["fields"].items())
				fields.push_back({name, shown(type, true)});
			made.topics.push_back({topic->name, topic->about, std::move(fields)});
		}
		std::ranges::sort(made.topics, {}, &Topic::name);
		made.rules = rules();
		const json ask = program_.server().options.value("ask", json::object());
		made.ask = ask.is_object() && names(ask, "for");
		return made;
	}

private:
	/// Whether the role may ask a query: an agent asks none that goes by a private field. @param query It.
	/// @return Whether it may.
	[[nodiscard]] bool offered(const server::Query& query) const {
		return program_.offers(query, {role_}) && !(agent_ && query.byPrivate);
	}
	/// The rules that let the role read a model. @param model The model. @return They.
	[[nodiscard]] std::vector<const server::Rule*> reading(const std::string& model) const {
		return program_.letting({role_}, "read", model);
	}
	/// Whether a key names the role, or the list in it does. @param options What has it. @param key The key.
	/// @return Whether it does.
	[[nodiscard]] bool names(const json& options, const char* key) const {
		const auto found = options.find(key);
		if(found == options.end()) return false;
		return *found == role_ || (found->is_array() && std::ranges::contains(*found, json(role_)));
	}
	/// Whether a rule gives a field. @param rule The rule. @param field The field. @return Whether it does.
	static bool gives(const server::Rule& rule, const std::string& field) {
		return !rule.fields || rule.fields->contains("*") || rule.fields->contains(field);
	}
	/// Whether the role is ever given a field. @param model The model. @param field The field. @return Whether it is.
	[[nodiscard]] bool given(const std::string& model, const std::string& field) const {
		if(agent_ && program_.models().at(model).privateFields.contains(field)) return false;
		return std::ranges::any_of(reading(model), [&](const server::Rule* rule) { return gives(*rule, field); });
	}
	/// Whether the role reads the records that refer to one. @param relation Which. @return Whether it does.
	[[nodiscard]] bool follows(const server::Relation& relation) const {
		const bool kept = agent_ && program_.models().at(relation.model).privateFields.contains(relation.by);
		return !kept && !reading(relation.model).empty();
	}
	/// A type as the role is told of it. @param type The type. @param read Whether it is of a value it reads.
	/// @return It. A reference to a model the role doesn't see is a text.
	[[nodiscard]] json shown(const json& type, bool read) const {
		json made = json::object();
		for(const auto& [key, value] : type.items()) {
			if(read ? !std::ranges::contains(readKeys, std::string_view(key))
			        : std::ranges::contains(innerKeys, std::string_view(key)))
				continue;
			if((key == "required" || key == "private") && value == false) continue;
			made[key] = value;
		}
		const std::string kind = type.value("type", "");
		if(kind == "reference" && reading(type.value("to", "")).empty()) {
			made["type"] = "string";
			made.erase("to");
		}
		if(made.contains("of")) made["of"] = shown(made["of"], read);
		if(!made.contains("fields")) return made;
		json fields = json::object();
		for(const auto& [name, inner] : made["fields"].items()) fields[name] = shown(inner, read);
		made["fields"] = std::move(fields);
		return made;
	}
	/// A model. @param model It. @return What the role sees of it.
	[[nodiscard]] Model derived(const server::Model& model) const {
		Model made{model.name, model.one, model.about, {}, {}};
		const std::vector<const server::Rule*> rules = reading(model.name);
		for(const auto& [name, type] : model.options["fields"].items()) {
			if(!given(model.name, name)) continue;
			json seen = shown(type, true);
			// Of a record that only some rules let through, a field may be missing
			if(!std::ranges::all_of(rules, [&](const server::Rule* rule) { return gives(*rule, name); }))
				seen.erase("required");
			made.fields.push_back({name, std::move(seen)});
		}
		for(const server::Relation& relation : model.has)
			if(follows(relation)) made.has.push_back({relation.name, relation.model, relation.many});
		return made;
	}
	/// A definition's arguments. @param definition It. @return They.
	[[nodiscard]] std::vector<Argument> arguments(const server::Definition& definition) const {
		std::vector<Argument> made;
		const auto written = definition.options.find("arguments");
		if(written == definition.options.end()) return made;
		for(const auto& [name, argument] : written->items()) {
			json type = shown(argument["type"], false);
			std::string about = argument.value("description", type.value("description", ""));
			type.erase("description");
			made.push_back({name, std::move(type), std::move(about)});
		}
		return made;
	}
	/// What a pull takes, as far as the role may see it. @param model Its model. @param pull It. @return It.
	[[nodiscard]] json seen(const server::Model& model, const server::Pull& pull) const {
		json made = json::array();
		for(const std::string& field : pull.fields)
			if(given(model.name, field)) made.push_back(field);
		for(const auto& [name, inner] : pull.through) {
			const auto relation = std::ranges::find(model.has, name, &server::Relation::name);
			const bool behind = relation != model.has.end();
			const std::string to = behind ? relation->model : model.fields.fields.at(name).to;
			if(behind ? !follows(*relation) : reading(to).empty() || !given(model.name, name)) continue;
			json through = json::object();
			through[name] = seen(program_.models().at(to), inner);
			made.push_back(std::move(through));
		}
		return made;
	}
	/// The middleware that stands before a call of the role's. @param verbs The verbs it may be called with.
	/// @param name The query or command. @return Their names, in the order they run in.
	std::vector<std::string> standing(const std::set<std::string>& verbs, const std::string& name) {
		std::vector<std::string> found;
		for(const server::Middleware& one : program_.middleware()) {
			const bool verb =
			    one.verbs.empty() || std::ranges::any_of(verbs, [&](const auto& v) { return one.verbs.contains(v); });
			if(!verb || (!one.roles.empty() && !one.roles.contains(role_)) ||
			   (!one.only.empty() && !one.only.contains(name)))
				continue;
			found.push_back(one.name);
			refusing_.insert(one.name);
		}
		return found;
	}
	/// A query. @param query It. @return It.
	Query derived(const server::Query& query) {
		Query made;
		made.name = query.name;
		made.about = query.about;
		made.arguments = arguments(query);
		made.returns = query.from;
		made.one = query.one;
		if(query.pull) made.pull = seen(program_.models().at(query.from), *query.pull);
		made.refuses = standing({"read", "watch"}, query.name);
		return made;
	}
	/// A command. @param command It. @return It, its hints derived from its code.
	Command derived(const server::Command& command) {
		Command made;
		made.name = command.name;
		made.about = command.about;
		made.arguments = arguments(command);
		if(!command.returns.empty() && !reading(command.returns).empty()) made.returns = command.returns;
		const server::Effects effects = program_.effects(command);
		made.reads = effects.none();
		if(command.undoWhile)
			made.undo = command.options["undo"].value("note", "For a while: it may be refused later.");
		else if(command.undo) made.undo = "";
		made.refuses = standing({"run"}, command.name);
		for(const server::Rule& rule : program_.rules()) {
			const bool wrote = rule.models.empty() ? !effects.writes.empty()
			                                       : std::ranges::any_of(rule.models, [&](const std::string& model) {
				                                         return effects.writes.contains(model);
			                                         });
			if(rule.says == server::Rule::Kind::May || !wrote) continue;
			made.refuses.push_back(rule.name);
			refusing_.insert(rule.name);
		}
		made.outside = program_.outside(command);
		return made;
	}
	/// The rules that let the role do something, and all that can refuse it. @return Their names and sentences.
	[[nodiscard]] std::vector<std::pair<std::string, std::string>> rules() const {
		std::vector<std::pair<std::string, std::string>> made;
		for(const server::Rule& rule : program_.rules())
			if(std::ranges::contains(rule.roles, role_) || refusing_.contains(rule.name))
				made.emplace_back(rule.name, rule.about);
		for(const server::Middleware& one : program_.middleware())
			if(refusing_.contains(one.name)) made.emplace_back(one.name, one.about);
		return made;
	}

	const server::Program& program_; ///< The server.
	const std::string& role_;        ///< The role.
	bool agent_;                     ///< Whether an agent is told.
	std::set<std::string> refusing_; ///< The rules and middleware something may be refused by.
};

} // namespace

Contract contractOf(const server::Program& program, const std::string& role, bool agent) {
	if(!program.roles().contains(role)) {
		std::string known;
		for(const auto& [name, one] : program.roles()) known += (known.empty() ? "" : ", ") + name;
		throw DocumentError("contract: the server has no role \"" + role + "\" (it has " + known + ")");
	}
	return Deriver(program, role, agent).derived();
}

} // namespace affresco::contract
