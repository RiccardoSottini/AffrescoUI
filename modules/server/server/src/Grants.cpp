/// @file
/// Chains of grants as a server judges them (Grants.hpp).

#include "affresco/server/Grants.hpp"

#include "Conditions.hpp"
#include "affresco/server/Forms.hpp"

#include "affresco/server/Program.hpp"

#include <algorithm>
#include <array>

namespace affresco::server {

namespace {

constexpr std::size_t maxConditionBytes = 1000; ///< Of a grant's condition.
constexpr std::size_t maxConditionDepth = 16;   ///< Lists in lists in it.

/// Whether a text's lists nest no deeper than they may. @param text It. @return true if so.
bool shallow(std::string_view text) {
	std::size_t depth = 0;
	for(const char c : text) {
		if((c == '(' || c == '[' || c == '{') && ++depth > maxConditionDepth) return false;
		if((c == ')' || c == ']' || c == '}') && depth > 0) --depth;
	}
	return true;
}

/// The fields of the record a condition begins at. @param condition It. @param fields Gets them: `total`, `order`.
void headsOf(const Condition& condition, std::set<std::string>& fields) {
	for(const Condition& part : condition.parts) headsOf(part, fields);
	for(const Operand* side : {&condition.left, &condition.right})
		if(side->from == Operand::From::It && !side->path.empty()) fields.insert(side->path.front());
}

/// Whether a condition asks what only a command can say. @param condition It. @return true if so.
bool aboutBefore(const Condition& condition) {
	return condition.op == Condition::Op::Deleted || condition.left.from == Operand::From::Was ||
	       condition.right.from == Operand::From::Was || std::ranges::any_of(condition.parts, aboutBefore);
}

/// Whether a model has fields. @param model It. @param fields They. @return Whether it has them all.
bool hasAll(const Model& model, const std::set<std::string>& fields) {
	return std::ranges::all_of(fields, [&](const std::string& name) {
		return model.fields.fields.contains(name) || data::isSystemField(name) || name == "id";
	});
}

/// A name in a grant, with or without quotes: `agent/assistant`. @param form It. @param definition For errors.
/// @return It.
std::string nameIn(const Form& form, const std::string& definition) {
	if(std::optional<std::string> text = textOf(form)) return std::move(*text);
	const bool plain = !form.text.empty() && std::ranges::all_of(form.text, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
		       c == '_' || c == '/';
	});
	if(!plain) failAt(form, definition, "expected a name here");
	return form.text;
}

} // namespace

bool Standing::allows(std::string_view action) const noexcept {
	return std::ranges::all_of(links,
	                           [&](const Link& link) { return !link.may || std::ranges::contains(*link.may, action); });
}

bool Standing::fits(const Program& program) const {
	return std::ranges::all_of(links, [&](const Link& link) {
		if(!link.when) return true;
		std::set<std::string> fields;
		headsOf(*link.when, fields);
		return !link.on.empty() && std::ranges::all_of(link.on, [&](const std::string& name) {
			const auto model = program.models().find(name);
			return model != program.models().end() && hasAll(model->second, fields);
		});
	});
}

json Standing::chain() const {
	json all = json::array();
	for(const Link& link : links) all.push_back({{"grant", link.grant}, {"to", link.to}, {"by", link.by}});
	return all;
}

std::string Standing::narrows() const {
	std::string said;
	for(const Link& link : links) { // a condition isn't written out again: the grant's own name stands for it
		if(link.may) said += json(*link.may).dump();
		if(link.when) said += "when " + link.grant;
	}
	return said;
}

Condition readCondition(const std::string& text) {
	if(text.empty() || text.size() > maxConditionBytes || !shallow(text))
		throw DocumentError(":when is one short condition");
	const std::vector<Form> forms = formsOfFile(text, ":when");
	if(forms.size() != 1) throw DocumentError(":when is one condition");
	Condition read = conditionOf(forms.front(), [](const Form&) -> Expression {
		throw DocumentError(
		    ":when compares the record's fields (it.total) with values and with viewer's, joined by and, or and not");
	});
	if(aboutBefore(read)) throw DocumentError(":when is about the record as it is: it, not was or deleted?");
	std::set<std::string> fields;
	headsOf(read, fields);
	if(fields.empty()) throw DocumentError(":when names a field of the record: it.total");
	return read;
}

namespace {

/// Reads one key of a written grant. @param pair It and its value. @param name What is read, for errors.
/// @param made Gets it. @throws ProgramError If a grant has no such key, or its value is of another kind.
void readGrantKey(const Pair& pair, const std::string& name, json& made) {
	constexpr std::array<std::string_view, 6> keys = {"to", "roles", "may", "when", "until", "runs"};
	if(!std::ranges::contains(keys, pair.name)) failAt(pair.key, name, "a grant has no " + pair.key.text);
	if(pair.name == "when") made["when"] = pair.value.text;
	else if(pair.name == "to") made["to"] = nameIn(pair.value, name);
	else if(pair.name == "roles" || pair.name == "may") {
		json& names = made[pair.name] = json::array();
		if(!pair.value.starts('[')) failAt(pair.value, name, "expected names in brackets here: [read placeOrder]");
		for(const Form& one : inside(pair.value)) names.push_back(nameIn(one, name));
	} else made[pair.name] = dataOf(pair.value, name);
}

} // namespace

json readGrantForm(std::string_view text) {
	constexpr std::size_t most = 4000;
	const std::string name = "grant";
	if(text.empty() || text.size() > most || !shallow(text)) throw DocumentError("a grant is one short form");
	const std::vector<Form> forms = formsOfFile(text, name);
	const std::vector<Form> items =
	    forms.size() == 1 && forms.front().starts('(') ? inside(forms.front()) : std::vector<Form>{};
	if(items.size() < 2 || items.front().text != name)
		throw DocumentError("a grant is written (grant \"...\" :to ...)");
	const std::optional<std::string> about = textOf(items[1]);
	if(!about) throw DocumentError("a grant begins with a sentence: what it is for");
	json made = {{"about", *about}};
	std::size_t from = 2;
	const std::vector<Pair> pairs = pairsOf(items, from, name);
	for(const Pair& pair : pairs) readGrantKey(pair, name, made);
	if(from != items.size()) failAt(items[from], name, "expected a keyword and a value here");
	return made;
}

std::set<std::string> modelsOf(const Program& program, const Condition& condition) {
	std::set<std::string> fields;
	headsOf(condition, fields);
	std::set<std::string> found;
	for(const auto& [name, model] : program.models())
		if(hasAll(model, fields)) found.insert(name);
	return found;
}

} // namespace affresco::server
