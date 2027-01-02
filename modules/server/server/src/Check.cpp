/// @file
/// What `check` finds in definitions that read well, and the document they build (ProgramParts.hpp).

#include "ProgramParts.hpp"

#include "affresco/server/Schedule.hpp"
#include "affresco/server/Zones.hpp"

#include <affresco/data/Query.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <set>

namespace affresco::server {

void Builder::expectNames(const Definition& definition, const char* key, std::string_view word) {
	const auto option = definition.options.find(key);
	if(option == definition.options.end()) return;
	const json names = option->is_string() ? json::array({*option}) : *option;
	for(const json& name : names) {
		const Definition* found = named(name.get_ref<const std::string&>());
		if(!found || found->kind != word)
			find(definition, std::string(":") + key + ": there is no " + std::string(word) + " \"" +
			                     name.get<std::string>() + "\"");
	}
}

namespace {

/// Whether everything in a type has a bound. @param type The type. @return true if so.
bool bounded(const data::Field& type) {
	if(type.type == data::FieldType::String) return type.maxLength.has_value();
	if(type.type == data::FieldType::List || type.type == data::FieldType::Map)
		return type.maxItems.has_value() && (!type.of || bounded(*type.of));
	return std::ranges::all_of(type.fields, [](const auto& field) { return bounded(field.second); });
}

} // namespace

/// The checks of each word. Each adds what it finds to the builder's.
struct Checks {
	Builder& builder;   ///< The builder.
	Program::Impl& out; ///< What it filled.

	/// The model a path of a condition ends in has its last field. @param rule The rule. @param side One side.
	/// @param model The model it is about.
	void path(const Definition& rule, const Operand& side, const std::string& model) {
		if(side.from != Operand::From::It && side.from != Operand::From::Was) return;
		std::string at = model;
		for(std::size_t i = 0; i < side.path.size(); ++i) {
			const data::Model& fields = out.dataModels.at(at);
			const std::string& name = side.path[i];
			if(data::isSystemField(name)) return;
			const auto field = fields.fields.find(name);
			if(field == fields.fields.end())
				return builder.find(rule, std::format(R"("{}" has no field "{}")", at, name));
			if(i + 1 == side.path.size() || field->second.type == data::FieldType::Object) return;
			if(field->second.type != data::FieldType::Reference)
				return builder.find(rule, std::format(R"("{}" of "{}" is no reference to follow)", name, at));
			at = field->second.to;
		}
	}
	/// Every path of a condition. @param rule The rule. @param condition It. @param model The model it is about.
	void condition(const Definition& rule, const Condition& condition, const std::string& model) {
		for(const Condition& part : condition.parts) this->condition(rule, part, model);
		if(condition.op == Condition::Op::Code) return;
		path(rule, condition.left, model);
		path(rule, condition.right, model);
	}
	/// A rule. @param rule It.
	void rule(const Rule& rule) {
		for(const std::string& name : rule.models) {
			const auto model = out.models.find(name);
			if(model == out.models.end()) {
				builder.find(rule, ":on: there is no model \"" + name + "\"");
				continue;
			}
			if(rule.holds) condition(rule, *rule.holds, name);
			for(const std::string& field : rule.fields.value_or(std::set<std::string>{}))
				if(!model->second.fields.fields.contains(field) && !data::isSystemField(field))
					builder.find(rule, std::format(R"(:fields: "{}" has no field "{}")", name, field));
		}
		builder.expectNames(rule, "who", "defrole");
		for(const std::string& action : rule.actions)
			if(action != "read" && action != "run" && !out.commands.contains(action))
				builder.find(rule, ":may: there is no command \"" + action + "\"");
	}
	/// A role. @param role It.
	void role(const Role& role) {
		if(role.from != "code" && !out.models.contains(role.from))
			builder.find(role, ":from is code, or the model whose records say so");
	}
	/// The fields a query's conditions and order name. @param query It.
	void shape(const Query& query) {
		if(query.from.empty()) return;
		const json asked = {{"from", query.from}, {"where", withoutCode(query.where)}, {"sort", query.sort}};
		try {
			(void)data::parseQuery(asked, out.dataModels, "query", data::Reach::References);
		} catch(const data::DataError& error) {
			builder.find(query, error.what());
		}
	}
	/// A query's conditions with an empty value where code is. @param where They. @return The same shape.
	static json withoutCode(const json& where) {
		if(where.is_object() && where.size() == 1 && where.contains("lisp")) return nullptr;
		if(!where.is_structured()) return where;
		json made = where;
		for(auto& member : made) member = withoutCode(member);
		if(made.is_object())
			for(const char* list : {"in", "none"})
				if(made.contains(list) && made[list].is_null()) made[list] = json::array();
		return made;
	}
	/// What comes from outside has a bound. @param definition It. @param arguments What it is given.
	void bounds(const Definition& definition, const std::vector<Argument>& arguments) {
		for(const Argument& argument : arguments)
			if(!bounded(argument.type))
				builder.find(
				    definition,
				    "\"" + argument.name + "\" has no bound: give its texts :maxLength and its lists :maxItems", false);
	}
	/// The references of types lead somewhere. @param definition It. @param type The type.
	void references(const Definition& definition, const data::Field& type) {
		if(type.type == data::FieldType::Reference && !out.models.contains(type.to))
			builder.find(definition, "a reference leads to no model: \"" + type.to + "\"");
		if(type.of) references(definition, *type.of);
		for(const auto& [name, field] : type.fields) references(definition, field);
	}
	/// What a definition is given. @param definition It. @param arguments It. @param outside Whether from outside.
	void given(const Definition& definition, const std::vector<Argument>& arguments, bool outside) {
		for(const Argument& argument : arguments) references(definition, argument.type);
		if(outside) bounds(definition, arguments);
	}
	/// A route. @param route It.
	void route(const Definition& route) {
		static constexpr std::array verbs = {"get", "post", "put", "patch", "delete"};
		const auto said = std::ranges::count_if(verbs, [&](const char* verb) { return route.options.contains(verb); });
		if(said != 1) builder.find(route, "a route says one of :get, :post, :put, :patch and :delete, with its path");
		const bool isPublic = route.options.value("public", false);
		if(!isPublic && !route.options.contains("for"))
			builder.find(route, "a route says who may call it: :public true, or :for with roles");
		if(isPublic && !route.options.contains("as"))
			builder.find(route, "a public route says whom it runs as, with :as");
		if(!route.body) builder.find(route, "a route has a body: [request] {:status 204}");
		builder.expectNames(route, "as", "defrole");
		builder.expectNames(route, "for", "defrole");
		for(const char* key : {"headers", "cookies", "query", "path", "body"})
			if(route.options.contains(key)) given(route, argumentsOf(route.options[key], key), true);
	}
	/// A topic, or a piece of work. @param work It.
	void work(const Definition& work) {
		builder.expectNames(work, "as", "defrole");
		if(work.kind == "deftopic") return builder.expectNames(work, "who", "defrole");
		if(!work.body) builder.find(work, "it has a body to run");
		if(work.kind == "defjob") job(work);
		if(work.kind == "defworker") worker(work);
	}
	/// A job: when it is due. @param work It.
	void job(const Definition& work) {
		if(work.options.contains("at") == work.options.contains("every"))
			builder.find(work, "a job says :at or :every");
		else if(!scheduleOf(work))
			builder.find(work, R"(:at is a time, "03:00", and :every a duration, "5m", of a second or more)");
		if(!zoneOffset(work.options.value("zone", "UTC"), 0))
			builder.find(work, "this machine knows no time zone \"" + work.options.value("zone", "") + "\"");
	}
	/// A worker: what it takes. @param work It.
	void worker(const Definition& work) {
		const Definition* source = builder.named(work.options.value("from", ""));
		const bool queue = source && source->kind == "defresource" && source->options.value("is", "") == "queue";
		if(!queue && !(source && source->kind == "deftopic") &&
		   (source || !builder.around_.topics.contains(work.options.value("from", ""))))
			builder.find(work, ":from is a queue's resource or a topic");
		const auto takes = [&](const Definition& other) {
			return other.kind == "defworker" && other.name < work.name &&
			       other.options.value("from", "") == work.options.value("from", "");
		};
		if(queue && std::ranges::any_of(out.definitions, takes))
			builder.find(work, "another worker takes the same queue: each message goes to one, and nothing says which");
	}
	/// A queue: what it asks for. @param resource It.
	void queue(const Definition& resource) {
		if(resource.options.value("is", "") != "queue") return;
		for(const char* key : {"delay", "dedupe"})
			if(resource.options.contains(key) && !durationOf(resource.options.value(key, "")))
				builder.find(resource, std::string(":") + key + " is a duration, \"5m\"");
	}

	/// A model is kept in a store that is there, and its files too. @param model It.
	void kept(const Model& model) {
		for(const auto& [field, resource] : model.files)
			if(!isResource(resource, "files"))
				builder.find(model, std::format(R"("{}": there is no resource of files "{}")", field, resource));
		if(!isResource(model.store, "store"))
			builder.find(model, "there is no store \"" + model.store + "\" (defresource ... :is store)");
	}

	/// A middleware takes the call, and runs. @param definition It.
	void middleware(const Definition& definition) {
		builder.expectNames(definition, "for", "defrole");
		if(!definition.body || definition.parameters.size() != 1)
			builder.find(definition, "a middleware is given the call: [call] call");
		if(!std::ranges::contains(out.middleware, definition.name, &Middleware::name))
			builder.find(definition, "it never runs: defserver's :middleware doesn't list it", false);
	}

	/// Whether a name is a resource of a kind. @param name The name. @param kind `store`. @return Whether it is.
	bool isResource(const std::string& name, std::string_view kind) const {
		const Definition* found = builder.named(name);
		return found && found->kind == "defresource" && found->options.value("is", "") == kind;
	}
};

void Builder::check() {
	Checks checks{*this, out_};
	for(const Rule& rule : out_.rules) checks.rule(rule);
	for(const auto& [name, role] : out_.roles) checks.role(role);
	for(const auto& [name, query] : out_.queries) {
		checks.shape(query);
		expectNames(query, "for", "defrole");
		checks.given(query, query.arguments, true);
	}
	for(const auto& [name, command] : out_.commands) checks.given(command, command.arguments, true);
	for(const auto& [name, model] : out_.models) {
		checks.kept(model);
	}
	for(const Definition& definition : out_.definitions) {
		if(definition.kind == "defroute") checks.route(definition);
		if(definition.kind == "deftopic" || definition.kind == "defworker" || definition.kind == "defjob" ||
		   definition.kind == "defworkflow")
			checks.work(definition);
		if(definition.kind == "defmiddleware") checks.middleware(definition);
		if(definition.kind == "defresource") checks.queue(definition);
	}
}

void Builder::writeDocument() {
	json document = {{"format", serverFormat}, {"version", 1}, {"id", out_.server.name}, {"about", out_.server.about}};
	for(const auto& [key, value] : out_.server.options.items()) document[key] = value;
	for(const WordSpec& word : serverWords()) {
		if(word.form->section.empty()) continue;
		json section = json::object();
		for(const Definition& definition : out_.definitions) {
			if(definition.kind != word.form->name) continue;
			json member = {{"about", definition.about}, {"address", definition.address}};
			for(const auto& [key, value] : definition.options.items()) member[key] = value;
			if(definition.body) member["parameters"] = definition.parameters;
			section[definition.name] = std::move(member);
		}
		if(word.form->name == "defmiddleware" && document.contains("middleware"))
			document["middlewareOrder"] =
			    document["middleware"]; // the server's key of that name: the order they run in
		document[std::string(word.form->section)] = std::move(section);
	}
	document["program"] = source_["program"];
	out_.document = std::move(document);
}

} // namespace affresco::server
