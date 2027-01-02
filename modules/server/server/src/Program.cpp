/// @file
/// server::Program: a checked server program (Program.hpp).

#include "ProgramParts.hpp"

#include <algorithm>

namespace affresco::server {

std::string Finding::text() const {
	std::string text = file;
	if(line > 0) text += ": line " + std::to_string(line) + ", column " + std::to_string(column);
	if(!definition.empty()) text += (text.empty() ? "in " : ": in ") + definition;
	return text + (text.empty() ? "" : ": ") + message;
}

namespace {

/// Every error, one on each line. @param findings What was found. @return The text.
std::string textOf(const std::vector<Finding>& findings) {
	std::string text;
	for(const Finding& finding : findings)
		if(finding.error) text += (text.empty() ? "" : "\n") + finding.text();
	return text;
}

} // namespace

ProgramError::ProgramError(std::vector<Finding> findings)
    : DocumentError(textOf(findings)), findings_(std::move(findings)) {}

Program::Program(const json& source, std::string commit, const Around& around) : impl_(std::make_unique<Impl>()) {
	registerServerForms();
	impl_->commit = std::move(commit);
	if(!source.is_object()) throw ProgramError({{true, "a server document is an object", "", 0, 0, ""}});
	Builder(*impl_, source, around).build();
	impl_->keepers = keepersOf(*impl_);
}

Program::~Program() = default;

const json& Program::document() const noexcept { return impl_->document; }
const std::string& Program::commit() const noexcept { return impl_->commit; }
const std::vector<Finding>& Program::warnings() const noexcept { return impl_->warnings; }
const Definition& Program::server() const noexcept { return impl_->server; }
const Bounds& Program::bounds() const noexcept { return impl_->bounds; }
const std::map<std::string, Model, std::less<>>& Program::models() const noexcept { return impl_->models; }
const json& Program::storeModels() const noexcept { return impl_->storeModels; }
const std::map<std::string, Query, std::less<>>& Program::queries() const noexcept { return impl_->queries; }
const std::map<std::string, Command, std::less<>>& Program::commands() const noexcept { return impl_->commands; }
const std::map<std::string, Role, std::less<>>& Program::roles() const noexcept { return impl_->roles; }
const std::vector<Rule>& Program::rules() const noexcept { return impl_->rules; }
const std::vector<Middleware>& Program::middleware() const noexcept { return impl_->middleware; }
const std::set<std::string>& Program::viewerNames() const noexcept { return impl_->viewerNames; }

const std::shared_ptr<const std::map<std::string, int>>& Program::versions() const noexcept { return impl_->versions; }

namespace {

/// Finds something by its name, or by one it had. @param all Where. @param name The name. @return It, or nullptr.
template <typename Kind> const Kind* named(const std::map<std::string, Kind, std::less<>>& all, std::string_view name) {
	if(const auto found = all.find(name); found != all.end()) return &found->second;
	for(const auto& [now, one] : all)
		if(const auto was = one.options.find("was");
		   was != one.options.end() && std::ranges::contains(*was, json(name)))
			return &one;
	return nullptr;
}

} // namespace

const Query* Program::query(std::string_view name) const {
	const Query* const written = named(impl_->queries, name);
	return written ? written : named(ownQueries(), name);
}
const Command* Program::command(std::string_view name) const { return named(impl_->commands, name); }

std::vector<const Definition*> Program::all(std::string_view kind) const {
	std::vector<const Definition*> found;
	for(const Definition& definition : impl_->definitions)
		if(definition.kind == kind) found.push_back(&definition);
	return found;
}

const Definition* Program::find(std::string_view kind, std::string_view name) const {
	const auto found = std::ranges::find_if(impl_->definitions, [&](const Definition& definition) {
		return definition.kind == kind && definition.name == name;
	});
	return found == impl_->definitions.end() ? nullptr : &*found;
}

std::vector<Argument> Program::typed(const Definition& definition, const std::string& key) const {
	const auto option = definition.options.find(key);
	return option == definition.options.end() ? std::vector<Argument>{} : argumentsOf(*option, key);
}

const Condition* Program::topicWhen(const std::string& topic) const {
	const auto conditions = impl_->conditions.find(topic);
	if(conditions == impl_->conditions.end() || !find("deftopic", topic)) return nullptr;
	const auto when = conditions->second.find("when");
	return when == conditions->second.end() ? nullptr : &when->second;
}

std::vector<const Rule*> Program::letting(const std::vector<std::string>& roles, std::string_view action,
                                          std::string_view model) const {
	std::vector<const Rule*> found;
	for(const Rule& rule : impl_->rules) {
		if(rule.says != Rule::Kind::May) continue;
		if(!rule.models.empty() && !std::ranges::contains(rule.models, model)) continue;
		if(!rule.actions.contains(std::string(action)) && (action == "read" || !rule.actions.contains("run"))) continue;
		if(std::ranges::any_of(rule.roles, [&](const std::string& role) { return std::ranges::contains(roles, role); }))
			found.push_back(&rule);
	}
	return found;
}

bool Program::offers(const Query& query, const std::vector<std::string>& roles) const {
	const auto named = [&](const std::string& role) { return std::ranges::contains(roles, role); };
	if(query.own) return std::ranges::any_of(impl_->keepers, named);
	if(!query.roles.empty() && std::ranges::none_of(query.roles, named)) return false;
	if(!query.from.empty()) return !letting(roles, "read", query.from).empty();
	return !query.roles.empty() || std::ranges::any_of(impl_->models, [&](const auto& model) {
		return !letting(roles, "read", model.first).empty();
	});
}

bool Program::offers(const Command& command, const std::vector<std::string>& roles) const {
	return std::ranges::any_of(impl_->rules, [&](const Rule& rule) {
		return rule.says == Rule::Kind::May && (rule.actions.contains(command.name) || rule.actions.contains("run")) &&
		       std::ranges::any_of(rule.roles,
		                           [&](const std::string& role) { return std::ranges::contains(roles, role); });
	});
}

void Program::load(lisp::Interpreter& interpreter) const { impl_->code.load(interpreter, false); }

} // namespace affresco::server
