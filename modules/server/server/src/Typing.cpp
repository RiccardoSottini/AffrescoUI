/// @file
/// From definitions' options to typed definitions (ProgramParts.hpp).

#include "ProgramParts.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

namespace affresco::server {

namespace {

constexpr int maxTypeDepth = 8; ///< Named types inside named types, and pulls through references.

/// The names in an option that is a list of them. @param options The options. @param key The key. @return They.
std::vector<std::string> namesIn(const json& options, const char* key) {
	const auto found = options.find(key);
	return found == options.end() ? std::vector<std::string>{} : found->get<std::vector<std::string>>();
}

/// The same as a set. @param options The options. @param key The key. @return They.
std::set<std::string> setIn(const json& options, const char* key) {
	const std::vector<std::string> names = namesIn(options, key);
	return {names.begin(), names.end()};
}

} // namespace

std::vector<Argument> argumentsOf(const json& arguments, const std::string& where) {
	std::vector<Argument> read;
	for(const auto& [name, argument] : arguments.items()) {
		const bool wrapped = argument.contains("type") && argument["type"].is_object();
		const json& type = wrapped ? argument["type"] : argument;
		std::size_t count = 0;
		const std::string place = std::string(where).append(".").append(name);
		read.push_back({name, argument.value("description", ""), data::parseField(type, place, 0, count)});
	}
	return read;
}

json Builder::resolved(const Definition& definition, const json& type, int depth) {
	if(depth > maxTypeDepth)
		throw ProgramError(
		    {{true, "types nest too deeply", definition.file, definition.line, definition.column, definition.name}});
	if(type.is_string()) {
		const auto found = out_.types.find(type.get<std::string>());
		if(found != out_.types.end()) return resolved(definition, found->second, depth + 1);
		throw ProgramError({{true, "there is no type \"" + type.get<std::string>() + "\"", definition.file,
		                     definition.line, definition.column, definition.name}});
	}
	if(!type.is_object()) return type;
	json made = type;
	if(made.contains("of")) made["of"] = resolved(definition, made["of"], depth + 1);
	if(made.contains("fields") && made["fields"].is_object())
		for(auto& [name, field] : made["fields"].items()) field = resolved(definition, field, depth + 1);
	if(made.value("type", "") == "file" && definition.kind != "defmodel") { // a file's id, as a caller gives it
		made["type"] = "string";
		made["maxLength"] = data::Limits::nameBytes;
		made.erase("in");
	}
	return made;
}

void Builder::resolveTypes() {
	for(Definition& definition : out_.definitions) {
		const WordSpec& word = *serverWord(definition.kind);
		for(const KeySpec& key : word.keys) {
			const auto option = definition.options.find(key.name);
			if(option == definition.options.end() || (key.shape != Shape::Types && key.shape != Shape::Arguments))
				continue;
			collect(
			    [&] {
				    for(auto& [name, member] : option->items()) {
					    if(key.shape == Shape::Types) member = resolved(definition, member, 0);
					    else member["type"] = resolved(definition, member["type"], 0);
				    }
				    if(definition.kind != "defmodel") (void)argumentsOf(*option, std::string(key.name));
			    },
			    &definition);
		}
	}
	// What a type says of itself that is wrong is said at the definition that uses it
}

void Builder::typeModel(const Definition& definition) {
	Model model{definition, {}, {}, {}, {}, {}, {}};
	const json& options = definition.options;
	model.one = options.value("one", definition.name);
	model.store = options.value("store", "main");
	json fields = json::object();
	for(const auto& [name, written] : options["fields"].items()) {
		json field = written;
		if(field.is_object() && field.value("private", false)) model.privateFields.insert(name);
		field.erase("private");
		if(field.value("type", "") == "file") { // the record holds where it is, never its bytes
			model.files.emplace(name, field.value("in", ""));
			field.erase("in");
			field["type"] = "string";
			field["maxLength"] = 256;
		}
		fields[name] = std::move(field);
	}
	const json has = options.value("has", json::object());
	for(const auto& [name, relation] : has.items()) {
		const std::string type = relation.is_object() ? relation.value("type", "") : "";
		if((type != "many" && type != "one") || !relation.contains("of") || !relation.contains("by"))
			return find(definition, ":has says (many :of model :by field) or (one :of model :by field)");
		model.has.push_back({name, relation.value("of", ""), relation.value("by", ""), type == "many"});
	}
	json section = {{"version", options.value("version", 1)}, {"fields", std::move(fields)}};
	for(const char* key : {"seed", "migrations"})
		if(options.contains(key)) section[key] = options[key];
	out_.storeModels[definition.name] = std::move(section);
	out_.models.emplace(definition.name, std::move(model));
}

void Builder::typeModels() {
	for(const Definition& definition : out_.definitions)
		if(definition.kind == "defmodel") collect([&] { typeModel(definition); }, &definition);
	stopIfWrong();
	try {
		out_.dataModels = data::parseModels(out_.storeModels);
	} catch(const DocumentError& error) {
		const std::string message = error.what();
		for(const auto& [name, model] : out_.models)
			if(const std::size_t at = message.find("models." + name + "."); at != std::string::npos)
				return find(model, message.substr(at + name.size() + 8)); // the place and what is wrong with it
		findings_.push_back({true, message, "", 0, 0, ""});
		return;
	}
	for(auto& [name, model] : out_.models) model.fields = out_.dataModels.at(name);
	std::map<std::string, int> versions;
	for(const auto& [name, model] : out_.models) versions.emplace(name, model.fields.version);
	out_.versions = std::make_shared<const std::map<std::string, int>>(std::move(versions));
	for(const auto& [name, model] : out_.models)
		for(const Relation& relation : model.has) {
			const auto other = out_.dataModels.find(relation.model);
			const bool refers = other != out_.dataModels.end() && other->second.fields.contains(relation.by) &&
			                    other->second.fields.at(relation.by).type == data::FieldType::Reference &&
			                    other->second.fields.at(relation.by).to == name;
			if(!refers)
				find(model, ":has " + relation.name + ": \"" + relation.model + "\" has no reference \"" + relation.by +
				                "\" to it");
		}
}

Pull Builder::pullOf(const Definition& definition, const Model& model, const json& value, int depth) {
	const auto fail = [&](const std::string& message) -> void {
		throw ProgramError({{true, message, definition.file, definition.line, definition.column, definition.name}});
	};
	if(depth > maxTypeDepth) fail(":pull goes too deep");
	if(!value.is_array()) fail(":pull is a list: [state {:lines [count]}]");
	Pull pull;
	for(const json& one : value) {
		if(one.is_string()) {
			const auto name = one.get<std::string>();
			if(!model.fields.fields.contains(name) && !data::isSystemField(name))
				fail("\"" + model.name + "\" has no field \"" + name + "\"");
			pull.fields.push_back(name);
			continue;
		}
		if(!one.is_object()) fail(":pull holds names, and maps to go further: {:dish [name]}");
		for(const auto& [name, inner] : one.items()) {
			const Model* next = nullptr;
			const auto relation = std::ranges::find(model.has, name, &Relation::name);
			if(relation != model.has.end()) next = &out_.models.at(relation->model);
			else if(const auto field = model.fields.fields.find(name);
			        field != model.fields.fields.end() && field->second.type == data::FieldType::Reference)
				next = &out_.models.at(field->second.to);
			if(!next) fail("\"" + model.name + "\" has no reference or :has \"" + name + "\" to follow");
			else pull.through.push_back({name, pullOf(definition, *next, inner, depth + 1)});
		}
	}
	return pull;
}

namespace {

/// Whether a name of a filter or an order is, or leads through, a private field. @param models The models.
/// @param model Whose. @param path `name`, or `order.guest.phone`. @return true if so.
bool leadsToPrivate(const std::map<std::string, Model, std::less<>>& models, const Model& model,
                    std::string_view path) {
	const Model* at = &model;
	while(at) {
		const std::size_t dot = path.find('.');
		const std::string name(path.substr(0, dot));
		if(at->privateFields.contains(name)) return true;
		const auto field = at->fields.fields.find(name);
		if(dot == std::string_view::npos || field == at->fields.fields.end()) return false;
		const auto next = models.find(field->second.to);
		at = next == models.end() ? nullptr : &next->second;
		path.remove_prefix(dot + 1);
	}
	return false;
}

/// Whether a filter goes by a private field. @param models The models. @param model Whose. @param where The filter.
/// @return true if so.
bool findsByPrivate(const std::map<std::string, Model, std::less<>>& models, const Model& model, const json& where) {
	return std::ranges::any_of(where.items(), [&](const auto& part) {
		if(part.key() != "any" && part.key() != "all") return leadsToPrivate(models, model, part.key());
		return std::ranges::any_of(part.value(),
		                           [&](const json& inner) { return findsByPrivate(models, model, inner); });
	});
}

/// Whether an order goes by a private field. @param models The models. @param model Whose. @param sort The order.
/// @return true if so.
bool ordersByPrivate(const std::map<std::string, Model, std::less<>>& models, const Model& model, const json& sort) {
	return std::ranges::any_of(sort, [&](const json& key) {
		const json& name = key.is_object() ? key.value("field", json()) : key;
		return name.is_string() && leadsToPrivate(models, model, name.get_ref<const std::string&>());
	});
}

} // namespace

void Builder::typeQuery(const Definition& definition) {
	Query query{definition, {}, {}, {}, json::object(), json::array(), {}, false, {}};
	const json& options = definition.options;
	query.arguments = argumentsOf(options.value("arguments", json::object()), "arguments");
	query.roles = namesIn(options, "for");
	query.from = options.value("from", "");
	if(query.from.empty() == !query.body)
		return find(definition, "a query is a shape (:from) or a function ([] and a body): one of them");
	if(!query.from.empty()) {
		const auto model = out_.models.find(query.from);
		if(model == out_.models.end()) return find(definition, ":from: there is no model \"" + query.from + "\"");
		query.where = options.value("where", json::object());
		query.sort = options.value("sort", json::array());
		if(!query.sort.is_array()) query.sort = json::array({query.sort});
		if(options.contains("limit")) query.limit = options["limit"].get<std::size_t>();
		query.one = options.value("one", false);
		query.byPrivate = findsByPrivate(out_.models, model->second, query.where) ||
		                  ordersByPrivate(out_.models, model->second, query.sort);
		if(options.contains("pull")) query.pull = pullOf(definition, model->second, options["pull"], 0);
	}
	out_.queries.emplace(definition.name, std::move(query));
}

void Builder::typeCommand(const Definition& definition) {
	Command command{definition, {}, {}, false, {}};
	const json& options = definition.options;
	command.arguments = argumentsOf(options.value("arguments", json::object()), "arguments");
	if(!command.body) return find(definition, "a command has a body: [dish] (sell-out dish)");
	for(const std::string& parameter : command.parameters)
		if(!std::ranges::contains(command.arguments, parameter, &Argument::name))
			find(definition, "its parameter \"" + parameter + "\" isn't one of its :arguments");
	if(options.contains("returns")) {
		const auto word = options["returns"].get<std::string>();
		const auto model = std::ranges::find_if(
		    out_.models, [&](const auto& entry) { return entry.second.one == word || entry.first == word; });
		if(model == out_.models.end())
			return find(definition, ":returns: no model calls a record \"" + word + "\" (:one)");
		command.returns = model->first;
	}
	command.undo = options.contains("undo");
	if(command.undo && options["undo"].contains("while")) command.undoWhile = out_.conditions[definition.name]["undo"];
	if(command.undoWhile && command.returns.empty())
		find(definition, ":undo :while reads the record the command answers with (:returns)");
	out_.commands.emplace(definition.name, std::move(command));
}

void Builder::typeRule(const Definition& definition) {
	Rule rule{definition, Rule::Kind::May, {}, {}, {}, {}, {}, nullptr};
	const json& options = definition.options;
	rule.models = namesIn(options, "on");
	if(rule.models == std::vector<std::string>{"all"}) rule.models.clear();
	rule.roles = namesIn(options, "who");
	rule.actions = setIn(options, "may");
	rule.instead = options.value("instead", json());
	const int kinds = int{options.contains("may")} + int{options.contains("always")} + int{options.contains("never")};
	if(kinds != 1) return find(definition, "a rule says one of :may, :always and :never");
	std::map<std::string, Condition>& conditions = out_.conditions[definition.name];
	if(options.contains("may")) {
		if(rule.roles.empty()) return find(definition, "a rule with :may says :who");
		if(options.contains("when")) rule.holds = conditions["when"];
		if(options.contains("fields")) rule.fields = setIn(options, "fields");
	} else {
		if(!rule.roles.empty() || options.contains("when") || options.contains("fields"))
			return find(definition,
			            "what must hold binds everyone and every field: :who, :when and :fields go with :may");
		rule.says = options.contains("always") ? Rule::Kind::Always : Rule::Kind::Never;
		rule.holds = conditions[options.contains("always") ? "always" : "never"];
	}
	out_.rules.push_back(std::move(rule));
}

void Builder::typeServer() {
	const json& limits = out_.server.options.value("limits", json::object());
	Bounds& bounds = out_.bounds;
	const std::map<std::string_view, std::function<void(std::uint64_t)>> known = {
	    {"runMs", [&](std::uint64_t n) { bounds.runMs = static_cast<std::int64_t>(n); }},
	    {"operations", [&](std::uint64_t n) { bounds.operations = n; }},
	    {"memoryMb", [&](std::uint64_t n) { bounds.bytes = n << 20U; }},
	    {"queryRows",
		 [&](std::uint64_t n) { bounds.queryRows = std::min<std::uint64_t>(n, data::Limits::queryResults); }},
	    {"listRows", [&](std::uint64_t n) { bounds.listRows = n; }},
	    {"bodyKb", [&](std::uint64_t n) { bounds.bodyKb = n; }},
	    {"watches", [&](std::uint64_t n) { bounds.watches = n; }},
	    {"runsPerMinute", [&](std::uint64_t n) { bounds.runsPerMinute = n; }},
	};
	for(const auto& [name, value] : limits.items()) {
		const auto limit = known.find(name);
		if(limit == known.end()) find(out_.server, ":limits has no \"" + name + "\"");
		else if(!value.is_number_unsigned() && !(value.is_number_integer() && value > 0))
			find(out_.server, ":limits :" + name + " is a whole number, 1 or more");
		else if(value > 1000000000) find(out_.server, ":limits :" + name + " is too large");
		else limit->second(value.get<std::uint64_t>());
	}
	for(const std::string& name : namesIn(out_.server.options, "middleware")) {
		const Definition* definition = named(name);
		if(!definition || definition->kind != "defmiddleware") {
			find(out_.server, ":middleware: there is no defmiddleware \"" + name + "\"");
			continue;
		}
		const json& options = definition->options;
		out_.middleware.push_back(Middleware{*definition, setIn(options, "on"), setIn(options, "for"),
		                                     setIn(options, "only"), options.value("instead", json())});
	}
}

void Builder::typeSignIn() {
	const json ways = out_.server.options.value("signIn", json::object());
	if(!ways.is_object()) return find(out_.server, ":signIn is a map of ways: {:code {:gives guest}}");
	for(const auto& [way, said] : ways.items()) {
		if(!said.is_object() || !said.contains("gives")) {
			find(out_.server, ":signIn :" + way + " says which roles it gives: {:gives guest}");
			continue;
		}
		const json gives = said["gives"].is_array() ? said["gives"] : json::array({said["gives"]});
		for(const json& role : gives)
			if(const Definition* one = named(role.get<std::string>()); !one || one->kind != "defrole")
				find(out_.server, ":signIn :" + way + ": there is no role " + role.dump());
	}
}

void Builder::typeSpaces() {
	const json says = out_.server.options.value("spaces", json::object());
	if(!says.is_object()) return find(out_.server, ":spaces is a map: {:alone [guest]}");
	for(const auto& [name, value] : says.items()) {
		if(name != "alone") {
			find(out_.server, ":spaces has no \"" + name + "\"");
			continue;
		}
		const json roles = value.is_array() ? value : json::array({value});
		for(const json& role : roles)
			if(const Definition* one = role.is_string() ? named(role.get<std::string>()) : nullptr;
			   !one || one->kind != "defrole")
				find(out_.server, ":spaces :alone: there is no role " + role.dump());
	}
}

void Builder::typeOthers() {
	for(const Definition& definition : out_.definitions)
		collect(
		    [&] {
			    if(definition.kind == "defquery") typeQuery(definition);
			    if(definition.kind == "defcommand") typeCommand(definition);
			    if(definition.kind == "defrule") typeRule(definition);
			    if(definition.kind == "defrole")
				    out_.roles.emplace(definition.name, Role{definition, definition.options.value("from", ""),
					                                         definition.options.value("where", json::object())});
		    },
		    &definition);
	if(out_.server.name.empty())
		findings_.push_back({true, "a server has a defserver, in its entry file", "", 0, 0, ""});
	else {
		collect([&] { typeServer(); }, &out_.server);
		collect([&] { typeSignIn(); }, &out_.server);
		collect([&] { typeSpaces(); }, &out_.server);
	}
}

} // namespace affresco::server
