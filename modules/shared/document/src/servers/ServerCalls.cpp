/// @file
/// What a screen asks its servers: its queries, watched for `data`, and its commands (Servers.hpp).

#include "Servers.hpp"

#include "Engine.hpp"

#include <algorithm>
#include <utility>

namespace affresco::format {

namespace {

/// The arguments without those that are null: a client leaves out what it has no value for. @param with They.
/// @return The rest, or null for none.
json given(const json& with) {
	if(!with.is_object()) return with;
	json out = json::object();
	for(const auto& [name, value] : with.items())
		if(!value.is_null()) out[name] = value;
	return out.empty() ? json() : out;
}

} // namespace

/* Queries */

Servers::Reading Servers::read(const std::string& name, const json& declaration) {
	const std::optional<RemoteName> from = remoteName(declaration.value("from", json()));
	Query& query = queries_[name];
	if(!from) return {.value = &query.shown, .version = query.version}; // no server's
	const ConnectionSpec* spec = engine_.connections.specOf(from->server);
	const json* written = spec && spec->contract ? spec->contract->query(from->name) : nullptr;
	if(!written) return {.value = &query.shown, .version = query.version}; // the document's rules refused it already
	remote::Ask ask{.query = from->name,
	                .with = given(declaration.value("with", json())),
	                .pull = declaration.value("pull", json())};
	const json shape = spec->contract->shapeOf(*written, ask.pull);
	query.empty = shape.is_object() && shape.value("type", json()) == "array" ? json::array() : json();
	const Server* const server = find(from->server);
	const json* const offered = server ? offers(*server, name, from->name) : written;
	if(!offered) { // the server changed, and it no longer fits
		blank(query);
		query.server = from->server;
		query.ask = std::move(ask);
		return {.value = &query.shown, .version = query.version};
	}
	const bool same = query.server == from->server && query.ask == ask;
	if(same && (query.watch != 0 || !has(from->server))) return {.value = &query.shown, .version = query.version};
	if(Server* before = query.watch != 0 ? find(query.server) : nullptr) before->live->stop(query.watch);
	query.server = from->server;
	query.ask = std::move(ask);
	watch(name, query, *offered);
	return {.value = &query.shown, .version = query.version};
}

void Servers::watch(const std::string& name, Query& query, const json& offered) {
	query.watch = 0;
	query.stale = true;
	Server* server = find(query.server);
	if(server && remote::Contract::missing(offered, query.ask.with).empty()) {
		remote::Contract::checkArguments(offered, query.ask.with, "queries." + name + ".with");
		query.watch = server->live->watch(query.ask, [this, query = std::string(name)] { answered(query); });
	}
	bool another = refresh(query); // an answer kept from before
	const bool soon = query.watch != 0 && server->live->state() == remote::State::Live && !query.shown.is_null();
	if(query.stale && !soon && query.shown != query.empty) { // else the last answer stays until the new one is here
		query.shown = query.empty;
		another = true;
	}
	if(another) query.version = ++versions_;
}

void Servers::blank(Query& query) {
	if(query.watch != 0)
		if(Server* server = find(query.server)) server->live->stop(query.watch);
	query.watch = 0;
	query.stale = false;
	if(query.shown == query.empty) return;
	query.shown = query.empty;
	query.version = ++versions_;
}

bool Servers::refresh(Query& query) const {
	const auto server = servers_.find(query.server);
	if(server == servers_.end() || query.watch == 0) return false;
	const json* answer = server->second.live->answer(query.watch);
	if(!answer && query.stale && !server->second.live->refusal(query.watch)) return false; // on its way
	query.stale = false;
	const json& now = answer ? *answer : query.empty;
	if(query.shown == now) return false;
	query.shown = now;
	return true;
}

void Servers::answered(const std::string& name) {
	const auto query = queries_.find(name);
	if(query == queries_.end() || !refresh(query->second)) return;
	query->second.version = ++versions_;
	engine_.data.remoteChanged(name);
}

void Servers::keepOnly(const std::set<std::string, std::less<>>& names) {
	std::erase_if(queries_, [&](const auto& held) {
		if(names.contains(held.first)) return false;
		if(Server* server = find(held.second.server); server && held.second.watch != 0)
			server->live->stop(held.second.watch);
		return true;
	});
}

/* Commands */

std::optional<std::string> Servers::run(const std::string& server, const std::string& name,
                                        const std::shared_ptr<services::Call>& call) {
	Server* found = find(server);
	if(!found) return "no connection '" + server + "'";
	const remote::Contract& contract = *found->contract;
	const json* command = contract.command(name);
	const json* query = command ? nullptr : contract.query(name);
	const json with = given(call->arguments());
	if(const std::optional<std::string> why = name == "undo" ? std::nullopt : requestWithheld(*found, name, with)) {
		const remote::Refusal refusal{.kind = "behind", .message = *why};
		found->refusal = refusal.toJson();
		found->refusal["command"] = name;
		engine_.document.markVariableChanged("connection");
		engine_.requestStateUpdate();
		call->fail(refusal.kind, refusal.message, refusal.toJson());
		return std::nullopt;
	}
	if(const json* one = command ? command : query) {
		try {
			remote::Contract::checkArguments(*one, with, name);
		} catch(const DocumentError& error) {
			call->fail("shape", error.what(), nullptr);
			return std::nullopt;
		}
		return command ? send(server, name, with, call) : readOnce(server, {name, with, nullptr}, call);
	}
	if(name != "undo") return "'" + server + "' offers no '" + name + "'";
	if(found->undo.is_null()) {
		call->fail("missing", "There is nothing to take back.", nullptr);
		return std::nullopt;
	}
	const std::string token = std::exchange(found->undo, nullptr)["token"].get<std::string>();
	const auto number = std::make_shared<std::uint64_t>(0);
	*number = found->live->undo(token, [this, on = std::string(server), number](const remote::Outcome& outcome) {
		done(on, *number, "undo", outcome);
	});
	if(*number == 0) return "too many commands wait for '" + server + "' (at most 256)";
	keep(server, *number, call, false);
	return std::nullopt;
}

std::optional<std::string> Servers::send(const std::string& connection, const std::string& command, json with,
                                         const std::shared_ptr<services::Call>& call) {
	Server& server = *find(connection);
	server.refusal = nullptr; // it was about another one
	const auto number = std::make_shared<std::uint64_t>(0);
	*number = server.live->run(command, std::move(with),
	                           [this, on = std::string(connection), number, run = std::string(command)](
	                               const remote::Outcome& outcome) { done(on, *number, run, outcome); });
	if(*number == 0) return "too many commands wait for '" + connection + "' (at most 256)";
	keep(connection, *number, call, false);
	return std::nullopt;
}

std::optional<std::string> Servers::readOnce(const std::string& name, remote::Ask ask,
                                             const std::shared_ptr<services::Call>& call) {
	Server& server = *find(name);
	const auto number = std::make_shared<std::uint64_t>(0);
	*number = server.live->watch(std::move(ask), [this, on = std::string(name), number] {
		const Server* from = find(on);
		if(!from || !from->running.contains(*number)) return;
		services::Call& waiting = *from->running.at(*number).call;
		if(const remote::Refusal* why = from->live->refusal(*number))
			waiting.fail(why->kind, why->message, why->toJson());
		else if(const json* answer = from->live->answer(*number)) waiting.finish(*answer);
		else return;
		from->live->stop(*number);
		forget(on, *number);
	});
	if(*number == 0) return "too many queries of '" + name + "' are watched (at most 256)";
	keep(name, *number, call, true);
	return std::nullopt;
}

void Servers::keep(const std::string& name, std::uint64_t id, const std::shared_ptr<services::Call>& call, bool read) {
	Running& running = find(name)->running[id];
	running.call = call;
	running.stop.emplace(call->stopToken(), std::function<void()>([this, on = std::string(name), id, read,
	                                                               alive = std::weak_ptr<bool>(alive_)] {
		                     if(!alive.lock()) return;
		                     const Server* server = find(on);
		                     if(!server || !server->running.contains(id)) return;
		                     if(read) server->live->stop(id);
		                     else server->live->forget(id);
		                     forget(on, id);
	                     }));
}

void Servers::forget(const std::string& name, std::uint64_t id) {
	engine_.scheduler.defer([this, on = std::string(name), id, alive = std::weak_ptr<bool>(alive_)] {
		if(!alive.lock()) return;
		if(Server* server = find(on)) server->running.erase(id);
	});
}

void Servers::done(const std::string& server, std::uint64_t id, const std::string& command,
                   const remote::Outcome& outcome) {
	Server* from = find(server);
	const auto running = from ? from->running.find(id) : decltype(from->running.find(id)){};
	if(!from || running == from->running.end()) return;
	const std::shared_ptr<services::Call> call = running->second.call;
	forget(server, id);
	if(const auto* result = std::get_if<remote::Result>(&outcome)) {
		if(!result->undo.empty()) from->undo = {{"command", command}, {"token", result->undo}};
		return call->finish(result->value);
	}
	const auto& refusal = std::get<remote::Refusal>(outcome);
	from->refusal = refusal.toJson();
	from->refusal["command"] = command;
	call->fail(refusal.kind, refusal.message, refusal.toJson());
}

} // namespace affresco::format
