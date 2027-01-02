/// @file
/// An app as version control keeps it (affresco/change/App.hpp).

#include "affresco/change/App.hpp"

#include "Reach.hpp"

#include <affresco/core/JsonDigest.hpp>
#include <affresco/lisp/Program.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <exception>
#include <set>

namespace affresco::change {

namespace {

/// Refuses a revision. @param at The place. @param what Why. @throws DocumentError Always.
[[noreturn]] void refuse(const std::string& at, const std::string& what) { throw DocumentError(at + ": " + what); }

/// The sections of work, which a rule names together as `/work`.
constexpr std::array<std::string_view, 4> work = {"workers", "jobs", "workflows", "topics"};

/// What an agent may not touch unless the app's own rules name it: who gets in, who may do what, and whom the server
/// reaches.
constexpr std::array<std::string_view, 8> guarded = {"/rules",  "/roles",   "/middleware",  "/resources",
                                                     "/signIn", "/secrets", "/connections", "/origins"};

/// A pattern as the built app has it: `/workers/x` is inside `/work`. @param rule A rule, changed in place.
void place(PermissionRule& rule) {
	for(const std::string_view section : work)
		if(rule.pattern == "/" + std::string(section) || rule.pattern.starts_with("/" + std::string(section) + "/"))
			rule.pattern.insert(0, "/work");
}

/// Reads a list of rules. @param section The permissions. @param key The list's key. @return They.
std::vector<PermissionRule> rulesOf(const json& section, const char* key) {
	std::vector<PermissionRule> rules;
	const json list = section.value(key, json::array());
	if(!list.is_array()) refuse("permissions", std::string("\"") + key + "\" is a list");
	for(const json& text : list) {
		std::optional<PermissionRule> rule =
		    text.is_string() ? parsePermissionRule(text.get<std::string>()) : std::nullopt;
		if(!rule || rule->pattern.starts_with('#')) // a server has no nodes: a rule that never holds would mislead
			refuse("permissions",
			       std::string("\"") + key + "\" has " + text.dump() + ": a rule is an author, or author(/place)");
		place(*rule);
		rules.push_back(std::move(*rule));
	}
	return rules;
}

/// A value of an app at a place. @param app The app. @param path The place's parts. @param count How many of them.
/// @return It, or nullptr.
const json* valueAt(const json& app, const std::vector<std::string>& path, std::size_t count) {
	const json* value = &app;
	for(std::size_t i = 0; i < count; ++i) {
		if(!value->is_object()) return nullptr;
		const auto found = value->find(path[i]);
		if(found == value->end()) return nullptr;
		value = &*found;
	}
	return value;
}

/// The parts of an address, checked. @param address As the wire writes it. @return They, `/server` left out.
std::vector<std::string> partsOf(const std::string& address) {
	std::vector<std::string> parts;
	try {
		for(json::json_pointer at(address); !at.empty(); at.pop_back()) parts.push_back(at.back());
	} catch(const json::exception&) {
		refuse("revision", "'" + address + "' is not an address");
	}
	std::ranges::reverse(parts);
	const bool server = parts.size() >= 4 && parts[0] == "server" && parts[1] == "program";
	const bool client = parts.size() >= 3 && parts[0] == "clients";
	if(!server && !client)
		refuse("revision", "'" + address +
		                       "' is not a place a revision changes: a definition of the server "
		                       "(/server/program/menu/models.lisp/dishes) or a part of a client (/clients/guest/...)");
	if(parts.size() > 24 || std::ranges::any_of(parts, [](const std::string& part) { return part.empty(); }))
		refuse("revision", "'" + address + "' is not an address");
	if(server) parts.erase(parts.begin());
	return parts;
}

/// A pointer to a place. @param parts Its parts. @param count How many of them. @return It.
std::string pointerTo(const std::vector<std::string>& parts, std::size_t count) {
	json::json_pointer at;
	for(std::size_t i = 0; i < count; ++i) at.push_back(parts[i]);
	return at.to_string();
}

/// Writes a revision's changes as a patch, following what each leaves.
class Patching {
public:
	/// Onto an app. @param document The app now.
	explicit Patching(json document) : after_(std::move(document)) {}

	/// Puts a value, or takes it out. @param address Where. @param written It; null takes it out.
	void set(const std::string& address, const json& written) {
		const std::vector<std::string> parts = partsOf(address);
		const json value = valueOf(parts, written);
		if(!seen_.insert(parts).second) refuse("revision", "'" + address + "' is there twice");
		if(parts.front() == "program" && !value.is_string() && !value.is_null())
			refuse("revision", "'" + address + "' is a definition: its text");
		const json* there = valueAt(after_, parts, parts.size());
		if(value.is_null()) {
			if(!there) refuse("revision", "there is no '" + address + "' to take out");
			return apply({{"op", "remove"}, {"path", pointerTo(parts, parts.size())}});
		}
		if(there && *there == value) return;
		for(std::size_t i = 1; i < parts.size(); ++i) {
			const json* folder = valueAt(after_, parts, i);
			if(!folder) apply({{"op", "add"}, {"path", pointerTo(parts, i)}, {"value", json::object()}});
			else if(!folder->is_object()) refuse("revision", "'" + address + "' is inside a value that isn't a folder");
		}
		apply({{"op", there ? "replace" : "add"}, {"path", pointerTo(parts, parts.size())}, {"value", value}});
	}
	/// The patch. @return It.
	[[nodiscard]] json take() { return std::move(patch_); }

private:
	/// What is written at a place. A part of a client's data may be its Lisp text, as its file would hold it.
	/// @param parts The place. @param written What the revision says. @return The value.
	static json valueOf(const std::vector<std::string>& parts, const json& written) {
		const bool data = parts.size() > 3 && parts[0] == "clients" && parts[2] == "data";
		if(!data || !written.is_string()) return written;
		try {
			const auto& text = written.get_ref<const std::string&>();
			if(lisp::isProgram(text)) throw DocumentError("a part of a data file is a value, not a definition");
			lisp::Limits limits; // a value of a revision, not a file
			limits.budget.operations = 200'000;
			return lisp::buildText(text, "value.lisp", limits);
		} catch(const DocumentError& error) {
			refuse("revision", "'" + pointerTo(parts, parts.size()) + "': " + error.what());
		}
	}
	/// Adds an operation, and applies it. @param operation It.
	void apply(json operation) {
		after_.patch_inplace(json::array({operation}));
		patch_.push_back(std::move(operation));
	}

	json after_;                              ///< The app, as far as the patch goes.
	json patch_ = json::array();              ///< The patch.
	std::set<std::vector<std::string>> seen_; ///< The places set.
};

/// Checks one client of an app. @param name Its name. @param client It.
void checkClient(const std::string& name, const json& client) {
	const auto plain = [](unsigned char c) { return std::isalnum(c) != 0 || c == '-' || c == '_'; };
	if(name.empty() || name.size() > 64 || !std::ranges::all_of(name, plain))
		refuse("clients", "'" + name.substr(0, 64) + "' is not a client's name: letters, digits, '-' and '_'");
	const std::string at = "clients/" + name;
	if(!client.is_object()) refuse(at, "expected a client's document");
	const json program = client.value("program", json::object());
	if(!program.is_object()) refuse(at + "/program", "expected files");
	for(const auto& [file, definitions] : program.items()) {
		const std::string inFile = std::string(at).append("/").append(file);
		if(!definitions.is_object()) refuse(inFile, "expected definitions by their names");
		for(const auto& [definition, text] : definitions.items())
			if(!text.is_string() || lisp::formsOf(text.get_ref<const std::string&>(), inFile).size() != 1)
				refuse(std::string(inFile).append("/").append(definition), "expected one definition's text");
	}
}

/// Checks the clients' part of an app: their texts read as one form each. They are built by the clients, never here.
/// @param clients The clients.
void checkClients(const json& clients) {
	if(!clients.is_object()) refuse("clients", "expected the clients by their names");
	if(clients.dump().size() > RevisionLimits::clientBytes) refuse("clients", "too large");
	for(const auto& [name, client] : clients.items()) checkClient(name, client);
}

} // namespace

json appOf(const json& server, const json& clients) {
	return {{"format", server.value("format", std::string(server::serverFormat))},
	        {"version", server.value("version", 1)},
	        {"program", server.value("program", json::object())},
	        {"clients", clients}};
}

namespace {

constexpr std::string_view agentChannel = "agent/"; ///< What an agent's name as an author begins with.
constexpr std::string_view actsFor = " of ";        ///< Between an agent's name, which has no space, and its person's.

} // namespace

std::string agentOf(const server::Viewer& viewer) {
	return std::string(agentChannel).append(viewer.agent).append(actsFor).append(viewer.id);
}

std::string_view personOf(std::string_view author) {
	if(author.starts_with(agentChannel)) {
		const std::size_t at = author.find(actsFor);
		return at == std::string_view::npos ? std::string_view() : author.substr(at + actsFor.size());
	}
	return author.substr(author.find('/') + 1);
}

std::optional<std::string> authorOf(const server::Viewer& viewer, const json& document) {
	if(viewer.id.empty()) return std::nullopt;
	const Permissions permissions = AppRules().permissions(document);
	std::set<std::string> named(permissions.reviewers.begin(), permissions.reviewers.end());
	const std::set<std::string> reviewers = named;
	for(const auto* rules : {&permissions.allow, &permissions.ask})
		for(const PermissionRule& rule : *rules) named.insert(rule.author.substr(0, rule.author.find('/')));
	if(!viewer.agent.empty()) {
		if(!named.contains("agent")) return std::nullopt;
		return agentOf(viewer);
	}
	for(const std::set<std::string>* some : {&reviewers, static_cast<const std::set<std::string>*>(&named)})
		for(const std::string& role : viewer.roles)
			if(role != "agent" && some->contains(role)) return role + "/" + viewer.id;
	return std::nullopt;
}

json patchOf(const json& revision, const json& document) {
	if(!revision.is_object()) refuse("revision", "expected what it sets, by address");
	for(const auto& [key, value] : revision.items())
		if(key != "set" && key != "remove")
			refuse("revision", "a server's revision has no '" + key + "': it sets and removes definitions");
	const json set = revision.value("set", json::object());
	const json remove = revision.value("remove", json::array());
	if(!set.is_object() || !remove.is_array())
		refuse("revision", R"("set" is by address and "remove" is a list of them)");
	if(set.size() + remove.size() > RevisionLimits::places) refuse("revision", "too many places at once");
	if(set.empty() && remove.empty()) refuse("revision", "it changes nothing");
	if(revision.dump(-1, ' ', false, json::error_handler_t::replace).size() > RevisionLimits::bytes)
		refuse("revision", "too large");
	Patching patching(document);
	for(const json& address : remove) {
		if(!address.is_string()) refuse("revision", "\"remove\" is a list of addresses");
		patching.set(address.get<std::string>(), nullptr);
	}
	for(const auto& [address, value] : set.items()) patching.set(address, value);
	json patch = patching.take();
	if(patch.empty()) refuse("revision", "the app is already so");
	return patch;
}

std::vector<std::string> addressesOf(const json& patch) {
	std::vector<std::string> addresses;
	for(const json& operation : patch) {
		if(operation.value("value", json()).is_object() && operation["value"].empty()) continue; // a folder it needs
		const std::string path = operation.value("path", "");
		addresses.push_back(path.starts_with("/program/") ? "/server" + path : path);
	}
	return addresses;
}

std::shared_ptr<const server::Program> AppRules::program(const json& document) const {
	const json source = {{"format", document.value("format", json())},
	                     {"version", document.value("version", json())},
	                     {"program", document.value("program", json())}};
	const std::string digest = jsonDigest(source);
	for(const auto& [key, program] : programs_)
		if(key == digest) return program;
	const std::shared_ptr<const server::Program> built = std::make_shared<const server::Program>(source);
	programs_.emplace_back(digest, built);
	if(programs_.size() > 16) programs_.pop_front();
	return built;
}

void AppRules::validate(const json& document) const {
	for(const auto& [key, value] : document.items())
		if(key != "format" && key != "version" && key != "program" && key != "clients" && key != "state")
			refuse("app", "there is no \"" + key + "\" in it");
	static_cast<void>(program(document));
	checkClients(document.value("clients", json::object()));
}

// No agent accepts what another wrote, whoever they act for. A person is the same person whichever of their roles they
// act in
bool AppRules::sameAuthor(std::string_view one, std::string_view other) const {
	const auto channel = [](std::string_view author) { return author.substr(0, author.find('/')); };
	if(channel(one) == "agent" || channel(other) == "agent") return channel(one) == channel(other);
	const std::size_t first = one.find('/'), second = other.find('/');
	if(first == std::string_view::npos || second == std::string_view::npos) return channel(one) == channel(other);
	return personOf(one) == personOf(other);
}

Permissions AppRules::permissions(const json& document) const {
	const json section = document.contains("program") ? program(document)->server().options.value("permissions", json())
	                                                  : document.value("permissions", json());
	Permissions result;
	result.configured = true; // an app that says nothing is changed by nobody while it runs
	if(!section.is_object()) return result;
	result.allow = rulesOf(section, "allow");
	result.ask = rulesOf(section, "ask");
	result.deny = rulesOf(section, "deny");
	for(PermissionRule& rule : result.deny) // anyone gives their agent any name, so a name holds none of them back
		if(rule.author.starts_with(agentChannel)) rule.author = "agent";
	for(const json& name : section.value("reviewers", json::array()))
		if(name.is_string() && !name.get_ref<const std::string&>().starts_with("agent"))
			result.reviewers.push_back(name);
	const auto named = [&](std::string_view place) {
		const auto names = [&](const PermissionRule& rule) {
			return rule.author.starts_with("agent") && rule.pattern == place;
		};
		return std::ranges::any_of(result.allow, names) || std::ranges::any_of(result.ask, names) ||
		       std::ranges::any_of(result.deny, names);
	};
	for(const std::string_view place : guarded) {
		if(named(place)) continue;
		if(const auto rule = parsePermissionRule("agent(" + std::string(place) + ")")) result.deny.push_back(*rule);
	}
	return result;
}

std::optional<json> AppRules::built(const json& document) const {
	if(!document.contains("program")) return std::nullopt;
	const std::shared_ptr<const server::Program> program = this->program(document);
	const Reach reach(document["program"], *program);
	json made = program->document();
	made.erase("program");
	made.erase("middlewareOrder");
	std::set<std::string> placed; // by address: another file may have a function of the same name
	for(auto& [section, members] : made.items()) {
		if(!members.is_object()) continue;
		for(auto& [name, member] : members.items()) {
			if(!member.is_object() || !member.contains("address")) continue;
			const std::string& text = reach.text(name);
			member["text"] = text;
			member["reaches"] = reach.digest(text);
			placed.insert(member["address"].get<std::string>());
		}
	}
	const std::vector<server::Middleware>& checks = program->middleware();
	for(std::size_t i = 0; i < checks.size(); ++i) made["middleware"][checks[i].name]["runs"] = i;
	for(const std::string_view section : work) {
		const std::string name(section);
		if(made.contains(name)) made["work"][name] = std::move(made[name]);
		made.erase(name);
	}
	json functions = json::object();
	eachDefinition(document["program"], [&](const std::string& file, const std::string& name, const std::string& text) {
		if(!placed.contains("/server/program/" + file + "/" + name)) functions[file][name] = text;
	});
	made["functions"] = std::move(functions);
	made["clients"] = document.value("clients", json::object());
	return made;
}

void AppRules::checkChange(const json& before, const json& after) const {
	for(const char* key : {"format", "version", "id", "permissions"})
		if(before.value(key, json()) != after.value(key, json()))
			refuse("revision", std::string("permission denied: no revision changes \"") + key + "\"");
}

void AppRules::checkRevision(const json& patch) const {
	if(patch.size() > 8 * RevisionLimits::places) refuse("revision", "too many places at once");
	if(patch.dump(-1, ' ', false, json::error_handler_t::replace).size() > 2 * RevisionLimits::bytes)
		refuse("revision", "too large");
}

} // namespace affresco::change
