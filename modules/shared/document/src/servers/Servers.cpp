/// @file
/// The connections of a screen to its servers: opened, signed in, described (Servers.hpp).

#include "Servers.hpp"

#include "Engine.hpp"

#include <algorithm>
#include <random>
#include <utility>

namespace affresco::format {

namespace {

/// A key no command had before: 128 random bits. @return It.
std::string newKey() {
	static constexpr std::string_view hex = "0123456789abcdef";
	std::random_device random; // the system's own source
	std::string key;
	for(int i = 0; i < 32; ++i) key += hex[random() % hex.size()];
	return key;
}

/// Whether the server gives a viewer the role a contract is for. @param viewer The viewer; null before the server said.
/// @param role The role. @return Whether it does.
bool plays(const json& viewer, const std::string& role) {
	const auto roles = viewer.find("roles");
	if(roles == viewer.end() || !roles->is_array()) return true; // it hasn't said: the contract does
	return std::ranges::any_of(*roles, [&](const json& one) { return one.is_string() && one == role; });
}

} // namespace

Servers::~Servers() {
	alive_.reset();
	servers_.clear();
}

remote::Options Servers::optionsOf(const ConnectionSpec& spec) const {
	remote::Options options;
	options.address = remote::liveAddress(spec.url);
	options.client = spec.client;
	options.contract = spec.contract->commit();
	options.role = spec.contract->role();
	options.device = engine_.windowValue().value("device", ""); // none with no window
	options.locale = engine_.document.strings().locale();
	options.later = [&engine = engine_](int wait, std::function<void()> task) {
		if(wait == 0) engine.scheduler.defer(std::move(task));
		else engine.scheduler.once(wait, std::move(task));
	};
	options.uses = [&engine = engine_, name = spec.name] { return usesOf(engine.versions.document(), name); };
	options.chance = [] {
		std::random_device random;
		return static_cast<double>(random()) / static_cast<double>(std::random_device::max());
	};
	options.key = newKey;
	return options;
}

void Servers::open(const ConnectionSpec& spec, network::Network& network) {
	const auto alive = std::weak_ptr<bool>(alive_);
	remote::Told told;
	told.changed = [this, alive, name = spec.name] {
		if(alive.lock()) changed(name);
	};
	told.session = [this, alive, address = spec.url](const std::string& session) {
		if(alive.lock() && engine_.identity) engine_.identity->keep(address, session);
	};
	told.contract = [this, alive, name = spec.name](const json& contract, bool known) {
		if(alive.lock()) offered(name, contract, known);
	};
	Server& server = servers_[spec.name];
	server.spec = spec;
	server.contract = spec.contract;
	server.live = std::make_unique<remote::Connection>(network, optionsOf(spec), std::move(told));
	if(engine_.identity)
		if(std::optional<std::string> session = engine_.identity->kept(spec.url))
			server.live->signIn("session", std::move(*session));
	server.live->open();
}

void Servers::closeAll() {
	std::map<std::string, Server, std::less<>> closing = std::exchange(servers_, {});
	for(auto& [name, server] : closing)
		for(auto& [id, running] : server.running) {
			running.stop.reset();
			running.call->fail("cancelled", "the connections were loaded again", nullptr);
		}
	for(auto& [name, query] : queries_) {
		query.watch = 0;
		if(std::exchange(query.shown, query.empty) != query.empty) query.version = ++versions_;
	}
}

void Servers::identityChanged() {
	if(!engine_.identity) return;
	for(auto& [name, server] : servers_)
		if(server.live->signedOut() || server.live->viewer().is_null())
			if(std::optional<std::string> session = engine_.identity->kept(server.spec.url))
				server.live->signIn("session", std::move(*session));
}

void Servers::follow(const json& document) {
	const json topics = document.value("topics", json::object());
	for(auto& [name, server] : servers_) {
		judge(server, name, document);
		std::erase_if(server.topics, [&](const auto& heard) {
			const auto still = topics.find(heard.first);
			const bool asked = !withheld(server, "topics." + heard.first);
			if(asked && still != topics.end() && *still == heard.second.declaration) return false;
			server.live->stop(heard.second.watch);
			return true;
		});
		for(const auto& [topic, declaration] : topics.items()) {
			const std::optional<RemoteName> from = remoteName(declaration.value("from", json()));
			if(!from || from->server != name || server.topics.contains(topic)) continue;
			if(withheld(server, "topics." + topic)) continue;
			const std::uint64_t watch =
			    server.live->hear(from->name, [this, on = std::string(name), heard = std::string(topic)](
			                                      const json& event) { happened(on, heard, event); });
			server.topics.emplace(topic, Topic{.declaration = declaration, .watch = watch});
		}
	}
}

void Servers::happened(const std::string& server, const std::string& name, const json& event) {
	const Server* from = find(server);
	const auto topic = from ? from->topics.find(name) : decltype(from->topics.find(name)){};
	if(!from || topic == from->topics.end() || !engine_.loop) return;
	json step = {{"run", topic->second.declaration["run"]}};
	if(topic->second.declaration.contains("with")) step["with"] = topic->second.declaration["with"];
	engine_.runner.handle(step, engine_.rootSender(), event, Scope{}, "topics." + name);
	if(engine_.document.stateChanged()) engine_.requestStateUpdate();
}

bool Servers::signIn(std::string_view server, std::string way, std::string secret, SignedIn done) {
	Server* found = find(server);
	if(!found) return false;
	found->signedIn = std::move(done);
	found->live->signIn(std::move(way), std::move(secret));
	return true;
}

bool Servers::signOut(std::string_view server) {
	Server* found = find(server);
	if(!found) return false;
	found->signedIn = nullptr;
	found->refusal = nullptr;
	found->undo = nullptr;
	found->live->signOut();
	return true;
}

void Servers::endSignIn(Server& server) {
	if(!server.signedIn) return;
	const bool in = !server.live->viewer().is_null() && server.live->state() != remote::State::Offline;
	if(!in && !server.live->refused()) return; // still on its way, or the server can't be reached
	const std::optional<remote::Refusal> refusal = in ? std::nullopt : server.live->refused();
	std::exchange(server.signedIn, nullptr)(refusal);
}

void Servers::changed(const std::string& name) {
	Server* server = find(name);
	if(!server || !server->live) return;
	if(server->told.is_object() && server->told["viewer"] != server->live->viewer()) { // the last person's
		server->undo = nullptr;
		server->refusal = nullptr;
	}
	if(server->live->state() != remote::State::Live) // what answers another question isn't shown as this one's answer
		for(auto& [query, held] : queries_)
			if(held.server == name && held.stale && held.shown != held.empty) {
				held.shown = held.empty;
				held.version = ++versions_;
				engine_.data.remoteChanged(query);
			}
	json now = describe(*server, name);
	if(now == server->told) return endSignIn(*server);
	server->told = std::move(now);
	engine_.document.markVariableChanged("connection");
	engine_.document.markVariableChanged("connections");
	engine_.requestStateUpdate();
	endSignIn(*server); // last: it may run steps
}

json Servers::describe(const Server& server, const std::string& name) const {
	json refused = json::object();
	for(const auto& [query, held] : queries_) {
		if(held.server != name) continue;
		if(const std::string* why = withheld(server, "queries." + query))
			refused[query] = {{"kind", "behind"}, {"message", *why}};
		else if(const remote::Refusal* said = held.watch != 0 ? server.live->refusal(held.watch) : nullptr)
			refused[query] = said->toJson();
	}
	const std::optional<remote::Refusal>& all = server.live->refused();
	return {{"state", nameOf(server.live->state())}, {"signedOut", server.live->signedOut()},
	        {"viewer", server.live->viewer()},       {"waiting", server.live->waiting()},
	        {"error", all ? all->toJson() : json()}, {"refusal", server.refusal},
	        {"refused", std::move(refused)},         {"undo", server.undo.is_null() ? json() : server.undo["command"]},
	        {"outdated", outdated(server)}};
}

json Servers::variable() const {
	json out = json::object();
	for(const auto& [name, server] : servers_) {
		json one = describe(server, name);
		const remote::Contract& contract = *server.contract;
		const bool role = plays(server.live->viewer(), contract.role());
		json may = json::object();
		for(const std::string& command : contract.names("commands"))
			may[command] = role && !withheld(server, "requests." + command);
		one["may"] = std::move(may);
		out[name] = std::move(one);
	}
	return out;
}

json Servers::statusOf(std::string_view name) const {
	const auto found = servers_.find(name);
	if(found == servers_.end()) return nullptr;
	const remote::Connection& live = *found->second.live;
	return {{"online", live.state() == remote::State::Live},
	        {"pending", live.waiting()},
	        {"state", nameOf(live.state())},
	        {"error", live.refused() ? json(live.refused()->message) : json()}};
}

Servers::Server* Servers::find(std::string_view name) {
	const auto found = servers_.find(name);
	return found == servers_.end() ? nullptr : &found->second;
}

} // namespace affresco::format
