/// @file
/// Queries: a shape's conditions and the rules in one question to the store, and one more for each level of a pull
/// (Runtime.hpp).

#include "Runtime.hpp"
#include "affresco/server/Zones.hpp"

#include <algorithm>
#include <functional>

namespace affresco::server {

namespace {

constexpr int maxPullDepth = 8;              ///< References a caller's pull follows.
constexpr int maxQueryDepth = 8;             ///< Queries that read queries that read queries.
constexpr std::size_t idsPerQuestion = 1000; ///< Ids one question names at most (`in`).

/// Whether a piece of data stands for code. @param value It. @return Its text, or nullptr.
const std::string* codeIn(const json& value) {
	if(!value.is_object() || value.size() != 1) return nullptr;
	const auto code = value.find("lisp");
	return code == value.end() ? nullptr : code->get_ptr<const std::string*>();
}

/// Works out a query's conditions for one call.
class Filled {
public:
	/// Works a piece of code out. Given its place in the query's keys.
	using Run = std::function<json(const std::string& pointer)>;
	/// Starts one. @param query The query. @param arguments Its arguments. @param model Its model. @param run Runs its
	/// code.
	Filled(const Query& query, const json& arguments, const data::Model& model, const Run& run)
	    : query_(query), arguments_(arguments), model_(model), run_(run) {}

	/// Fills a filter. @param where It. @param pointer Its place. @return The filter, without the conditions whose
	/// argument was left empty.
	json filter(const json& where, const std::string& pointer) {
		json filled = json::object();
		for(const auto& [name, value] : where.items()) {
			const std::string at = pointer + "/" + pointerPart(name);
			if(name == "any" || name == "all") {
				json group = json::array();
				for(std::size_t i = 0; i < value.size(); ++i)
					group.push_back(filter(value[i], at + "/" + std::to_string(i)));
				filled[name] = std::move(group);
				continue;
			}
			if(value.is_object() && !codeIn(value)) {
				json comparisons = json::object();
				for(const auto& [op, operand] : value.items())
					if(std::optional<json> one = operandOf(name, operand, at + "/" + pointerPart(op)))
						comparisons[op] = std::move(*one);
				if(!comparisons.empty()) filled[name] = std::move(comparisons);
			} else if(std::optional<json> one = operandOf(name, value, at)) {
				filled[name] = std::move(*one);
			}
		}
		return filled;
	}

private:
	/// What a field is compared with. @param field The field. @param value It, as written. @param at Its place.
	/// @return It, or std::nullopt for an argument left empty.
	std::optional<json> operandOf(const std::string& field, const json& value, const std::string& at) {
		const std::string* code = codeIn(value);
		if(!code) return value;
		const bool argument = std::ranges::contains(query_.arguments, *code, &Argument::name);
		if(argument && (!arguments_.contains(*code) || arguments_[*code].is_null())) return std::nullopt;
		json worked = argument ? arguments_[*code] : run_(at);
		const auto type = model_.fields.find(field);
		const bool moment = field == "created" || field == "updated" ||
		                    (type != model_.fields.end() && type->second.type == data::FieldType::DateTime);
		if(moment && worked.is_string()) // (today): from when the day starts
			if(const std::optional<std::int64_t> start = dayStart(worked.get_ref<const std::string&>()))
				return json(*start);
		return worked;
	}

	const Query& query_;       ///< The query.
	const json& arguments_;    ///< Its arguments.
	const data::Model& model_; ///< Its model.
	const Run& run_;           ///< Runs code.
};

/// Takes some members of a value that isn't made of records. @param value It. @param pull What to take. @return It.
json narrowed(const json& value, const json& pull) {
	if(value.is_array()) {
		json list = json::array();
		for(const json& item : value) list.push_back(narrowed(item, pull));
		return list;
	}
	if(!value.is_object() || !pull.is_array()) return value;
	json kept = json::object();
	for(const json& one : pull) {
		if(one.is_string() && value.contains(one.get<std::string>()))
			kept[one.get<std::string>()] = value[one.get<std::string>()];
		if(one.is_object())
			for(const auto& [name, inner] : one.items())
				if(value.contains(name)) kept[name] = narrowed(value[name], inner);
	}
	return kept;
}

} // namespace

const Older* Server::Impl::olderOf(const std::string& model) {
	if(!session->knows) return nullptr;
	const auto known = session->knows->find(model);
	const auto now = program->models().find(model);
	if(known == session->knows->end() || now == program->models().end() || known->second >= now->second.fields.version)
		return nullptr;
	return &olders.try_emplace({model, known->second}, now->second.fields, known->second).first->second;
}

json Server::Impl::ask(const Query& query, const json& arguments, const Pull* pull) {
	if(query.byPrivate && !session->asSystem && !session->viewer.agent.empty()) // what it finds would tell the field
		refuse(RefusalKind::Rule, "This goes by a private field, and an agent isn't told one.");
	if(++session->depth > maxQueryDepth) refuse(RefusalKind::Failed, "The query \"" + query.name + "\" reads itself.");
	json value;
	if(query.from.empty()) {
		std::vector<json> given;
		given.reserve(query.parameters.size());
		for(const std::string& parameter : query.parameters) given.push_back(arguments.value(parameter, json()));
		value = run(query.function, given);
	} else {
		json list = json::array();
		for(json& record : shaped(query.from, found(query, arguments),
		                          pull         ? pull
		                          : query.pull ? &*query.pull
		                                       : nullptr))
			if(!record.is_null()) list.push_back(std::move(record));
		if(query.one) value = list.empty() ? json() : list.front();
		else value = std::move(list);
	}
	--session->depth;
	return value;
}

std::vector<json> Server::Impl::found(const Query& query, const json& arguments) const {
	std::vector<json> given;
	given.reserve(query.arguments.size());
	for(const Argument& argument : query.arguments) given.push_back(arguments.value(argument.name, json()));
	const Filled::Run code = [&](const std::string& pointer) { return run(query.code.at(pointer).function, given); };
	json all = json::array();
	const data::Model& model = program->models().at(query.from).fields;
	if(json where = Filled(query, arguments, model, code).filter(query.where, "/where"); !where.empty())
		all.push_back(std::move(where));
	std::optional<json> may = session->asSystem ? json::object() : whereMay(query.from);
	if(!may) return {};
	if(!may->empty()) all.push_back(std::move(*may));
	const json where = all.empty() ? json::object() : json{{"all", all}};
	session->looks.push_back({query.from, "", where});
	const Bounds& bounds = program->bounds();
	checkTime();
	const std::size_t limit = query.one ? 1 : std::min(query.limit.value_or(bounds.listRows), bounds.queryRows);
	std::vector<json> rows =
	    records().query({{"from", query.from}, {"where", where}, {"sort", query.sort}, {"limit", limit}});
	prepare(query.from, rows);
	return rows;
}

namespace {

/// Gives records the shape a pull asks for, one level at a time and one question for each.
class Shaping {
public:
	/// Starts with the records' own fields. @param server The server. @param model Their model. @param found They.
	/// @param pull What to take, or nullptr: every field.
	Shaping(Server::Impl& server, const std::string& model, const std::vector<json>& found, const Pull* pull)
	    : server_(server), kind_(server.program->models().at(model)), found_(found), made(found.size()),
	      seen_(found.size()) {
		const Older* const older = server.olderOf(model);
		for(std::size_t i = 0; i < found.size(); ++i) {
			if(found[i].is_null()) continue;
			server.checkTime();
			std::optional<std::set<std::string>> fields = server.visible(model, found[i]);
			if(!fields) continue;
			seen_[i] = std::move(*fields);
			made[i] = {{"id", found[i]["id"]}};
			for(const std::string& name : pull ? pull->fields : kind_.fields.order)
				if(const auto value = found[i].find(name); value != found[i].end() && may(i, name))
					made[i][name] = *value;
			if(older) made[i] = asOlder(*older, std::move(made[i]), pull);
		}
	}

	/// Follows a name further. @param name A reference, or a relation. @param pull What to take there.
	void follow(const std::string& name, const Pull& pull) {
		const auto relation = std::ranges::find(kind_.has, name, &Relation::name);
		if(relation == kind_.has.end()) ahead(name, pull);
		else behind(*relation, pull);
	}

private:
	/// A record as a caller with an older contract knows it. @param older The way back. @param record What the viewer
	/// may see of it. @param pull What to take, or nullptr. @return It.
	json asOlder(const Older& older, json record, const Pull* pull) const {
		json was = older.of(std::move(record), server_.evaluate);
		if(!pull || pull->said.empty()) return was; // what the program gives, not what the caller chose
		json taken = {{"id", was["id"]}};
		for(const std::string& name : pull->said)
			if(const auto value = was.find(name); value != was.end()) taken[name] = *value;
		return taken;
	}
	/// Whether the viewer may see a field. @param i The record. @param name The field. @return Whether it may.
	bool may(std::size_t i, const std::string& name) const {
		if(server_.withheld(kind_, name)) return false;
		return seen_[i].contains("*") || seen_[i].contains(name);
	}

	/// Puts the record a reference leads to in its place. @param name The reference. @param pull What to take of it.
	void ahead(const std::string& name, const Pull& pull) {
		const std::string& to = kind_.fields.fields.at(name).to;
		std::vector<std::string> ids;
		for(std::size_t i = 0; i < found_.size(); ++i) {
			const auto id = found_[i].find(name);
			if(!made[i].is_null() && id != found_[i].end() && id->is_string() && may(i, name)) ids.push_back(*id);
		}
		std::ranges::sort(ids);
		ids.erase(std::ranges::unique(ids).begin(), ids.end());
		server_.fetchAll(to, ids);
		std::vector<json> ends;
		ends.reserve(ids.size());
		for(const std::string& id : ids) ends.push_back(server_.fetch(to, id));
		const std::vector<json> taken = server_.shaped(to, ends, &pull);
		std::map<std::string, const json*> byId;
		for(std::size_t i = 0; i < ids.size(); ++i) byId.emplace(ids[i], &taken[i]);
		for(std::size_t i = 0; i < found_.size(); ++i) {
			if(made[i].is_null()) continue;
			const auto end = byId.find(may(i, name) ? found_[i].value(name, "") : "");
			made[i][name] = end == byId.end() ? json() : *end->second;
		}
	}

	/// Puts the records that refer to these in their place. @param relation Which. @param pull What to take of them.
	void behind(const Relation& relation, const Pull& pull) {
		std::vector<std::string> ids;
		for(std::size_t i = 0; i < found_.size(); ++i)
			if(!made[i].is_null()) ids.push_back(found_[i]["id"].get<std::string>());
		std::map<std::string, json> byParent;
		std::optional<json> allowed = server_.session->asSystem ? json::object() : server_.whereMay(relation.model);
		if(server_.withheld(server_.program->models().at(relation.model), relation.by)) allowed.reset();
		for(std::size_t from = 0; allowed && from < ids.size(); from += idsPerQuestion) {
			const auto first = ids.begin() + static_cast<std::ptrdiff_t>(from);
			const auto last = first + static_cast<std::ptrdiff_t>(std::min(idsPerQuestion, ids.size() - from));
			json all = json::array({json{{relation.by, {{"in", std::vector<std::string>(first, last)}}}}});
			if(!allowed->empty()) all.push_back(*allowed);
			gather(relation, {{"all", std::move(all)}}, pull, byParent);
		}
		for(std::size_t i = 0; i < found_.size(); ++i) {
			if(made[i].is_null()) continue;
			const auto ends = byParent.find(found_[i]["id"].get_ref<const std::string&>());
			if(ends != byParent.end()) made[i][relation.name] = std::move(ends->second);
			else made[i][relation.name] = relation.many ? json::array() : json();
		}
	}

	/// Asks for the records behind some. @param relation Which. @param where Which records. @param pull What to take.
	/// @param byParent Gets them, by the record they refer to.
	void gather(const Relation& relation, const json& where, const Pull& pull, std::map<std::string, json>& byParent) {
		server_.checkTime();
		server_.session->looks.push_back({relation.model, "", where});
		const std::vector<json> ends = server_.records().query(
		    {{"from", relation.model}, {"where", where}, {"limit", server_.program->bounds().queryRows}});
		server_.prepare(relation.model, ends);
		const std::vector<json> taken = server_.shaped(relation.model, ends, &pull);
		for(std::size_t i = 0; i < ends.size(); ++i) {
			if(taken[i].is_null()) continue;
			json& list = byParent[ends[i][relation.by].get<std::string>()];
			if(relation.many) list.push_back(taken[i]);
			else list = taken[i];
		}
	}

	Server::Impl& server_;           ///< The server.
	const Model& kind_;              ///< The records' model.
	const std::vector<json>& found_; ///< They.

public:
	std::vector<json> made; ///< What came of them: null for one the viewer may not see.

private:
	std::vector<std::set<std::string>> seen_; ///< The fields the viewer may see of each.
};

} // namespace

std::vector<json> Server::Impl::shaped(const std::string& model, const std::vector<json>& found, const Pull* pull) {
	Shaping shaping(*this, model, found, pull);
	if(pull)
		for(const auto& [name, inner] : pull->through) shaping.follow(name, inner);
	return std::move(shaping.made);
}

namespace {

/// Whether some rule gives a field: what a pull may name. @param rules The rules that let the viewer. @param name The
/// field. @return Whether one does.
bool everGiven(const std::vector<const Rule*>& rules, const std::string& name) {
	return std::ranges::any_of(rules, [&](const Rule* rule) {
		return !rule->fields || rule->fields->contains("*") || rule->fields->contains(name);
	});
}

} // namespace

void Server::Impl::take(Pull& pull, const Model& model, const std::string& name, const Pull* within,
                        const std::string& place) {
	const Older* const older = olderOf(model.name);
	const std::optional<std::set<std::string>> needs = older ? older->needs(name) : std::set<std::string>{name};
	if(!needs) refuse(RefusalKind::Behind, "The server has changed: nothing gives this any more.", place);
	for(const std::string& field : *needs) {
		const bool known = model.fields.fields.contains(field) || data::isSystemField(field);
		const bool offered = !within || std::ranges::contains(within->fields, field);
		if(!known || !offered || withheld(model, field) || !everGiven(rulesFor(model.name), field))
			refuseMissing(place);
		if(!std::ranges::contains(pull.fields, field)) pull.fields.push_back(field);
	}
	pull.said.push_back(name);
}

Pull Server::Impl::pulled(const Model& model, const json& value, const Pull* within, const std::string& at) {
	if(!value.is_array() || value.size() > data::Limits::fields)
		refuse(RefusalKind::Shape, "What to take is a list of names.", at);
	if(std::ranges::count(at, '[') > maxPullDepth) refuse(RefusalKind::Limit, "This asks for too many levels.", at);
	Pull pull;
	for(std::size_t i = 0; i < value.size(); ++i) {
		const std::string place = at + "[" + std::to_string(i) + "]";
		if(value[i].is_string()) {
			const auto name = value[i].get<std::string>();
			if(name != "id") take(pull, model, name, within, place); // the id is always there
			continue;
		}
		if(!value[i].is_object())
			refuse(RefusalKind::Shape, "What to take is names, and objects to go further.", place);
		for(const auto& [name, inner] : value[i].items())
			pull.through.push_back({name, pulledThrough(model, name, inner, within, place)});
	}
	return pull;
}

Pull Server::Impl::pulledThrough(const Model& model, const std::string& name, const json& value, const Pull* within,
                                 const std::string& at) {
	if(!within) refuseMissing(at); // a record alone gives its own fields
	const auto wider = std::ranges::find(within->through, name, &PullBeyond::name);
	if(wider == within->through.end()) refuseMissing(at);
	const auto relation = std::ranges::find(model.has, name, &Relation::name);
	const bool behind = relation != model.has.end();
	const std::string to = behind ? relation->model : model.fields.fields.at(name).to;
	const bool kept = behind ? withheld(program->models().at(to), relation->by) : withheld(model, name);
	if(kept || (!behind && !everGiven(rulesFor(model.name), name)) || rulesFor(to).empty()) refuseMissing(at);
	return pulled(program->models().at(to), value, &wider->pull, at);
}

json Server::Impl::node(const std::string& id, const json& pull) {
	if(!data::isRecordId(id)) refuseMissing("node");
	for(const auto& [name, model] : program->models()) {
		if(rulesFor(name).empty()) continue;
		const json record = fetch(name, id);
		if(record.is_null()) continue;
		Pull taken;
		if(!pull.is_null()) taken = pulled(model, pull, nullptr, "pull");
		const std::vector<json> shown = shaped(name, {record}, pull.is_null() ? nullptr : &taken);
		if(shown.front().is_null()) continue;
		session->nodeModel = name;
		return shown.front();
	}
	refuseMissing("node");
}

json Server::Impl::read(const Request& request) {
	if(!request.node.empty()) return node(request.node, request.pull);
	const Query* const found = program->query(request.name);
	if(!found || !program->offers(*found, session->viewer.roles)) refuseMissing("query");
	const Query& query = *found;
	if(query.byPrivate && !session->viewer.agent.empty()) refuseMissing("query");
	json arguments = request.with;
	checkArguments(query.arguments, arguments);
	before(request.verb, query, query.arguments, arguments);
	if(query.own && request.pull.is_null()) return own(query, arguments);
	if(query.own) return narrowed(own(query, arguments), request.pull);
	if(request.pull.is_null()) return ask(query, arguments, nullptr);
	if(query.from.empty()) return narrowed(ask(query, arguments, nullptr), request.pull);
	const Pull pull =
	    pulled(program->models().at(query.from), request.pull, query.pull ? &*query.pull : nullptr, "pull");
	return ask(query, arguments, &pull);
}

namespace {

/// Whether a record may fit what a field is compared with. @param record It. @param name The field. @param said The
/// comparison. @return false only if it surely doesn't.
bool fieldMayMatch(const json& record, const std::string& name, const json& said) {
	if(name.contains('.')) return true; // of another record
	const auto found = record.find(name);
	const json value = found == record.end() ? json() : *found;
	if(!said.is_object()) return value == said;
	return std::ranges::all_of(said.items(), [&](const auto& comparison) {
		const json& operand = comparison.value();
		if(comparison.key() == "==") return value == operand;
		if(comparison.key() == "!=") return value != operand;
		if(comparison.key() == "in") return operand.is_array() && std::ranges::contains(operand, value);
		return true;
	});
}

} // namespace

bool mayMatch(const json& where, const json& record) {
	const auto one = [&](const json& inner) { return mayMatch(inner, record); };
	return std::ranges::all_of(where.items(), [&](const auto& part) {
		if(part.key() == "all") return std::ranges::all_of(part.value(), one);
		if(part.key() == "any") return std::ranges::any_of(part.value(), one);
		return part.key() == "none" || fieldMayMatch(record, part.key(), part.value());
	});
}

} // namespace affresco::server
