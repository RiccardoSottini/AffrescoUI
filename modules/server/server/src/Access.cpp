/// @file
/// The rules at work: what a run may read of a record, what it may write, and what must hold when it ends
/// (Runtime.hpp).

#include "Runtime.hpp"

#include <algorithm>

namespace affresco::server {

namespace {

/// Said of a write that the rules let through and a grant doesn't.
constexpr std::string_view beyondGrant = "What you were given doesn't reach that far.";

} // namespace

void refuse(RefusalKind kind, std::string message, std::string at) {
	throw Refused({.kind = kind, .message = std::move(message), .at = std::move(at)});
}

void refuseMissing(const std::string& at) { refuse(RefusalKind::Missing, "There is no such thing for you.", at); }

const json& Server::Impl::fetch(const std::string& model, const std::string& id) const {
	const auto known = session->records.find({model, id});
	if(known == session->records.end()) fetchAll(model, {id});
	session->looks.push_back({model, id, {}});
	return session->records.at({model, id});
}

void Server::Impl::fetchAll(const std::string& model, const std::vector<std::string>& ids) const {
	std::set<std::string> asked;
	for(const std::string& id : ids)
		if(!session->records.contains({model, id})) asked.insert(id);
	if(asked.empty()) return;
	for(json& record : records().get(model, {asked.begin(), asked.end()})) {
		const auto id = record["id"].get<std::string>();
		session->records.insert_or_assign({model, id}, std::move(record));
	}
	for(const std::string& id : asked) session->records.try_emplace({model, id}, nullptr);
}

const std::vector<const Rule*>& Server::Impl::rulesFor(const std::string& model) const {
	if(session->action == "read" && !session->allows("read")) {
		static const std::vector<const Rule*> none;
		return none;
	}
	const auto known = session->letting.find(model);
	if(known != session->letting.end()) return known->second;
	std::vector<const Rule*> rules = program->letting(session->viewer.roles, "read", model);
	if(session->action != "read")
		for(const Rule* rule : program->letting(session->viewer.roles, session->action, model))
			if(!std::ranges::contains(rules, rule)) rules.push_back(rule);
	return session->letting.emplace(model, std::move(rules)).first->second;
}

Facts Server::Impl::factsOf(const std::string& model, const json& it) {
	Facts facts;
	facts.it = &it;
	facts.viewer = &session->viewerJson;
	facts.model = model;
	facts.deleted = session->deleted;
	facts.refer = [this](std::string& at, const std::string& field, const std::string& id) -> const json* {
		const data::Model& fields = program->models().at(at).fields;
		const auto reference = fields.fields.find(field);
		if(reference == fields.fields.end() || reference->second.type != data::FieldType::Reference) return nullptr;
		at = reference->second.to;
		return &fetch(at, id);
	};
	facts.run = [this, model = model, &it](const Expression& code) {
		const bool before = std::exchange(session->asSystem, true); // a rule sees the whole record
		json around = std::exchange(session->facts, {{"it", it}, {"was", session->facts.value("was", json())}});
		if(session->facts["it"].is_object()) addRelations(model, session->facts["it"]);
		const auto back = [&] {
			session->asSystem = before;
			session->facts = std::move(around);
		};
		try {
			const json value = run(code.function, {});
			back();
			return !value.is_null() && value != false;
		} catch(...) {
			back();
			throw;
		}
	};
	return facts;
}

bool Server::Impl::everyHolder(const std::function<bool()>& may) const {
	if(!may()) return false;
	const std::set<std::string>& read = program->viewerNames();
	if(!read.contains("roles") && !read.contains("agent") && !read.contains("*")) return true; // roles only add rules
	return std::ranges::all_of(session->holders, [&](Holder& holder) {
		const auto change = [&] {
			std::swap(session->viewer.roles, holder.roles);
			std::swap(session->viewerJson, holder.viewer);
			std::swap(session->letting, holder.letting);
		};
		change();
		try {
			const bool so = may();
			change();
			return so;
		} catch(...) {
			change();
			throw;
		}
	});
}

bool Server::Impl::granted(const std::string& model, const json& record) {
	if(!session->standing || record.is_null()) return true;
	return std::ranges::all_of(session->standing->links, [&](const Link& link) {
		return !link.when || !link.on.contains(model) || holds(*link.when, factsOf(model, record)).value_or(false);
	});
}

std::optional<std::set<std::string>> Server::Impl::visible(const std::string& model, const json& record) {
	if(session->asSystem) return std::set<std::string>{"*"};
	std::optional<std::set<std::string>> all;
	const bool seen = everyHolder([&] {
		std::optional<std::set<std::string>> fields = shownBy(model, record);
		if(!fields) return false;
		if(!all || all->contains("*")) all = std::move(fields);
		else if(!fields->contains("*"))
			std::erase_if(*all, [&](const std::string& name) { return !fields->contains(name); });
		return true;
	});
	if(!seen || !granted(model, record)) return std::nullopt;
	return all;
}

std::optional<std::set<std::string>> Server::Impl::shownBy(const std::string& model, const json& record) {
	std::set<std::string> fields;
	bool any = false;
	const Facts facts = factsOf(model, record);
	for(const Rule* rule : rulesFor(model)) {
		if(rule->holds && !holds(*rule->holds, facts).value_or(false)) continue;
		any = true;
		noteRule(*rule);
		if(rule->fields) fields.insert(rule->fields->begin(), rule->fields->end());
		else fields.insert("*");
	}
	if(!any) return std::nullopt;
	return fields;
}

bool Server::Impl::withheld(const Model& model, const std::string& name) const {
	return !session->asSystem && !session->viewer.agent.empty() && model.privateFields.contains(name);
}

json Server::Impl::given(const Model& model, const json& record, const std::set<std::string>& fields) const {
	json kept = json::object();
	for(const auto& [name, value] : record.items())
		if(name == "id" || ((fields.contains("*") || fields.contains(name)) && !withheld(model, name)))
			kept[name] = value;
	return kept;
}

void Server::Impl::addRelations(const std::string& model, json& record) {
	for(const Relation& relation : program->models().at(model).has) {
		const Model& kind = program->models().at(relation.model);
		json found = json::array();
		const json where = {{relation.by, record["id"]}};
		std::optional<json> may = session->asSystem ? json::object() : whereMay(relation.model);
		if(may && !withheld(kind, relation.by)) {
			json all = json::array({where});
			if(!may->empty()) all.push_back(std::move(*may));
			session->looks.push_back({relation.model, "", where});
			const std::vector<json> ends = records().query(
			    {{"from", relation.model}, {"where", {{"all", all}}}, {"limit", program->bounds().queryRows}});
			prepare(relation.model, ends);
			for(const json& end : ends) {
				const std::optional<std::set<std::string>> fields = visible(relation.model, end);
				if(fields) found.push_back(given(kind, end, *fields));
			}
		}
		if(relation.many) record[relation.name] = std::move(found);
		else record[relation.name] = found.empty() ? json() : found.front();
	}
}

json Server::Impl::readable(const std::string& model, const std::string& id) {
	const json& record = fetch(model, id);
	if(record.is_null()) return nullptr;
	const std::optional<std::set<std::string>> fields = visible(model, record);
	if(!fields) return nullptr;
	json kept = given(program->models().at(model), record, *fields);
	addRelations(model, kept);
	return kept;
}

std::optional<json> Server::Impl::whereMay(const std::string& model) const {
	std::optional<json> rules = whereRules(model);
	if(!rules || !session->standing) return rules;
	json all = rules->empty() ? json::array() : json::array({std::move(*rules)});
	for(const Link& link : session->standing->links) {
		if(!link.when || !link.on.contains(model)) continue;
		bool fits = true; // as below
		std::optional<json> where = whereOf(*link.when, session->viewerJson, fits);
		if(!where) return std::nullopt;
		if(!where->empty()) all.push_back(std::move(*where));
	}
	if(all.empty()) return json::object();
	return all.size() == 1 ? all.front() : json{{"all", std::move(all)}};
}

std::optional<json> Server::Impl::whereRules(const std::string& model) const {
	json any = json::array();
	for(const Rule* rule : rulesFor(model)) {
		if(!rule->holds) return json::object();
		bool fits = true; // a part the store can't say is left out: visible() looks at every record found anyway
		std::optional<json> where = whereOf(*rule->holds, session->viewerJson, fits);
		if(!where) continue;
		if(where->empty()) return json::object();
		any.push_back(std::move(*where));
	}
	if(any.empty()) return std::nullopt;
	if(any.size() == 1) return any.front();
	return json{{"any", std::move(any)}};
}

namespace {

/// The references conditions follow from a record itself. @param condition The condition. @param names Gets the fields.
void firstSteps(const Condition& condition, std::set<std::string>& names) {
	for(const Condition& part : condition.parts) firstSteps(part, names);
	for(const Operand* side : {&condition.left, &condition.right})
		if(side->from == Operand::From::It && side->path.size() > 1) names.insert(side->path.front());
}

} // namespace

void Server::Impl::prepare(const std::string& model, const std::vector<json>& records) const {
	for(const json& record : records)
		session->records.insert_or_assign({model, record["id"].get<std::string>()}, record);
	if(session->asSystem) return;
	std::set<std::string> references;
	for(const Rule* rule : rulesFor(model))
		if(rule->holds) firstSteps(*rule->holds, references);
	const data::Model& fields = program->models().at(model).fields;
	for(const std::string& reference : references) {
		const auto field = fields.fields.find(reference);
		if(field == fields.fields.end() || field->second.type != data::FieldType::Reference) continue;
		std::vector<std::string> ids;
		for(const json& record : records)
			if(const auto id = record.find(reference); id != record.end() && id->is_string()) ids.push_back(*id);
		fetchAll(field->second.to, ids);
	}
}

namespace {

/// Whether a rule covers every field a write touches. @param rule The rule. @param it The record after, or null.
/// @param fields What is written. @return true if so; a rule that names fields never covers a delete.
bool covers(const Rule& rule, const json& it, const std::set<std::string>& fields) {
	if(!rule.fields) return true;
	return !it.is_null() &&
	       std::ranges::all_of(fields, [&](const std::string& name) { return rule.fields->contains(name); });
}

} // namespace

bool Server::Impl::letsWrite(const std::string& model, const json& was, const json& it,
                             const std::set<std::string>& fields, const Rule*& nearest) {
	for(const Rule* rule : program->letting(session->viewer.roles, session->action, model)) {
		nearest = nearest ? nearest : rule;
		if(!covers(*rule, it, fields)) continue;
		// The record must be the viewer's to change, and still be so after
		const bool before = was.is_null() || !rule->holds || holds(*rule->holds, factsOf(model, was)).value_or(false);
		const bool after = it.is_null() || !rule->holds || holds(*rule->holds, factsOf(model, it)).value_or(false);
		if(before && after) {
			noteRule(*rule);
			return true;
		}
		nearest = rule;
	}
	return false;
}

void Server::Impl::mayWrite(const std::string& model, const json& was, const json& it,
                            const std::set<std::string>& fields) {
	const Rule* nearest = nullptr;
	const bool let = everyHolder([&] { return letsWrite(model, was, it, fields, nearest); });
	if(let && granted(model, was) && granted(model, it)) return;
	if(!was.is_null() && !visible(model, was)) refuseMissing("");
	if(let) refuse(RefusalKind::Rule, std::string(beyondGrant));
	Refusal refusal{.kind = RefusalKind::Rule, .message = "No rule lets you do this."};
	if(nearest) {
		refusal.message = nearest->about;
		refusal.rule = nearest->name;
		refusal.instead = nearest->instead;
	}
	throw Refused(std::move(refusal));
}

bool Server::Impl::heldBy(const Rule& rule, const std::string& model, const json& was, const json& it) {
	const bool gone = it.is_null();
	if(!rule.holds || (gone && rule.says == Rule::Kind::Always)) return true;
	const json& now = gone ? was : it;
	session->deleted = gone;
	session->facts = {{"it", now}, {"was", was}};
	Facts facts = factsOf(model, now);
	facts.was = &was;
	const std::optional<bool> said = holds(*rule.holds, facts);
	session->deleted = false;
	return said && *said == (rule.says == Rule::Kind::Always);
}

void Server::Impl::checkHolds() {
	const bool before = std::exchange(session->asSystem, true);
	const std::map<RecordName, Written> all = session->written; // rules read records, and never write them
	for(const Rule& rule : program->rules()) {
		if(rule.says == Rule::Kind::May) continue;
		bool looked = false;
		for(const auto& [name, change] : all) {
			if(change.was.is_null() && change.it.is_null()) continue; // made and deleted in one run
			if(!rule.models.empty() && !std::ranges::contains(rule.models, name.first)) continue;
			looked = true;
			if(heldBy(rule, name.first, change.was, change.it)) continue;
			throw Refused({.kind = RefusalKind::Rule,
			               .message = rule.about,
			               .at = name.second, // the record: Running.cpp says where the request names it
			               .rule = rule.name,
			               .mustHold = true,
			               .instead = rule.instead});
		}
		if(looked) note("rule " + rule.name, "holds");
	}
	session->facts = json::object();
	session->asSystem = before;
	for(const auto& [name, change] : all) // each write was within the grant; what it leads to may have changed since
		if(!granted(name.first, change.it)) refuse(RefusalKind::Rule, std::string(beyondGrant));
}

std::vector<Unheld> Server::unheld(const std::set<std::string>& rules) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	Session run = impl_->sessionFor({}, "unheld");
	run.asSystem = true;
	const Impl::Entered entered(*impl_, run);
	std::vector<Unheld> found;
	std::map<std::string, std::vector<json>> records;
	for(const Rule& rule : impl_->program->rules()) {
		if(rule.says == Rule::Kind::May || !rules.contains(rule.name)) continue;
		for(const auto& [model, definition] : impl_->program->models()) {
			if(!rule.models.empty() && !std::ranges::contains(rule.models, model)) continue;
			const auto [read, first] = records.try_emplace(model);
			if(first) read->second = impl_->records().query({{"from", model}, {"limit", data::Limits::queryResults}});
			for(const json& record : read->second)
				if(!impl_->heldBy(rule, model, nullptr, record))
					found.push_back({rule.name, model, record["id"].get<std::string>()});
		}
	}
	return found;
}

} // namespace affresco::server
