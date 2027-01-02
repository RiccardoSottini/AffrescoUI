/// @file
/// One client's conversation: its messages read, checked and answered (Server.hpp).

#include "affresco/mcp/Server.hpp"

#include "protocol/State.hpp"

#include <algorithm>
#include <array>
#include <exception>

namespace affresco::mcp {

namespace {

/// The versions of the protocol a session speaks, the newest first.
constexpr std::array<std::string_view, 4> protocols{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};

/// The most resources one session follows.
constexpr std::size_t maxSubscriptions = 1024;

/// Reads a member that should be text.
/// @param value An object.
/// @param key The member.
/// @return Its text, or "" if there is none.
std::string textAt(const json& value, const char* key) {
	const auto member = value.find(key);
	return member != value.end() && member->is_string() ? member->get<std::string>() : std::string();
}

/// Writes a value a client sent as an error names it: a text in quotes, anything else as JSON.
/// @param params The request's parameters.
/// @param key The member that holds it.
/// @return It.
std::string quoted(const json& params, const char* key) {
	const auto member = params.find(key);
	if(member == params.end()) return "None";
	if(member->is_string()) return "'" + member->get<std::string>() + "'";
	return member->dump(-1, ' ', false, json::error_handler_t::replace);
}

/// Copies the members a list shows, leaving out what is unsaid.
/// @param from The members, by name; an empty text or null is left out.
/// @return The entry.
json listed(json from) {
	json entry = json::object();
	for(auto& [key, value] : from.items())
		if(!value.is_null() && !(value.is_string() && value.get_ref<const std::string&>().empty()))
			entry[key] = std::move(value);
	return entry;
}

/// Lists the tools as the protocol does.
/// @param offered What the server offers; its mutex is held.
/// @return The list.
json toolList(const Server::Impl& offered) {
	json list = json::array();
	for(const Tool& tool : offered.tools)
		list.push_back(listed({{"name", tool.name},
		                       {"description", tool.description},
		                       {"inputSchema", tool.inputSchema},
		                       {"outputSchema", tool.outputSchema},
		                       {"annotations", tool.annotations}}));
	return list;
}

/// Says what a server can do, for the handshake.
/// @param offered What it offers; its mutex is held.
/// @return The capabilities.
json capabilities(const Server::Impl& offered) {
	const bool change = offered.options.listsChange;
	json can = json::object();
	if(change || !offered.tools.empty()) can["tools"] = {{"listChanged", change}};
	if(change || !offered.resources.empty() || !offered.templates.empty())
		can["resources"] = {{"subscribe", true}, {"listChanged", change}};
	if(change || !offered.prompts.empty()) can["prompts"] = {{"listChanged", change}};
	if(!offered.options.experimental.is_null()) can["experimental"] = offered.options.experimental;
	return can;
}

/// Answers the handshake.
/// @param offered What the server offers.
/// @param params The client's parameters.
/// @return The result.
json handshake(const Server::Impl& offered, const json& params) {
	const std::string asked = textAt(params, "protocolVersion");
	const bool known = speaks(asked);
	const std::scoped_lock lock(offered.mutex);
	json result = {{"protocolVersion", known ? std::string_view(asked) : protocols.front()},
	               {"capabilities", capabilities(offered)},
	               {"serverInfo", {{"name", offered.options.name}, {"version", offered.options.version}}}};
	if(!offered.options.instructions.empty()) result["instructions"] = offered.options.instructions;
	return result;
}

/// Lists what a server offers.
/// @param offered What it offers.
/// @param method The list's method, e.g. "tools/list".
/// @return The result, or null if the method lists nothing.
json listOf(const Server::Impl& offered, std::string_view method) {
	const std::scoped_lock lock(offered.mutex);
	if(method == "tools/list") return {{"tools", toolList(offered)}};
	json list = json::array();
	if(method == "resources/list") {
		for(const Resource& item : offered.resources)
			list.push_back(listed({{"uri", item.uri},
			                       {"name", item.name},
			                       {"description", item.description},
			                       {"mimeType", item.mimeType}}));
		return {{"resources", std::move(list)}};
	}
	if(method == "resources/templates/list") {
		for(const ResourceTemplate& item : offered.templates)
			list.push_back(listed({{"uriTemplate", item.uriTemplate},
			                       {"name", item.name},
			                       {"description", item.description},
			                       {"mimeType", item.mimeType}}));
		return {{"resourceTemplates", std::move(list)}};
	}
	if(method == "prompts/list") {
		for(const Prompt& item : offered.prompts)
			list.push_back(
			    listed({{"name", item.name}, {"description", item.description}, {"arguments", item.arguments}}));
		return {{"prompts", std::move(list)}};
	}
	return {};
}

/// What a call asks for, found in what the server offers.
struct Target {
	std::string name;                ///< The tool's or prompt's name, or the resource's address.
	json arguments = json::object(); ///< The call's arguments.
	Handler handler;                 ///< Answers it.
	bool tool = false;               ///< A failure is then the tool's result, for the model to read.
};

/// Reads a call's arguments.
/// @param params The request's parameters.
/// @return They: an object, empty when none (or null) are given.
/// @throws ProtocolError If they aren't an object.
json argumentsOf(const json& params) {
	const auto given = params.find("arguments");
	if(given == params.end() || given->is_null()) return json::object();
	if(!given->is_object()) throw ProtocolError(ErrorCode::InvalidParams, "arguments: expected an object");
	return *given;
}

/// Finds the resource an address names.
/// @param offered What the server offers; its mutex is held.
/// @param uri The address.
/// @return What reads it.
/// @throws ProtocolError If there is none.
Target resourceAt(const Server::Impl& offered, const std::string& uri) {
	for(const Resource& item : offered.resources)
		if(item.uri == uri) return {.name = uri, .arguments = json::object(), .handler = item.read, .tool = false};
	for(const ResourceTemplate& item : offered.templates)
		if(std::optional<json> variables = matchTemplate(item.uriTemplate, uri))
			return {.name = uri, .arguments = std::move(*variables), .handler = item.read, .tool = false};
	throw ProtocolError(ErrorCode::ResourceNotFound, "no resource at " + uri);
}

/// Finds what a request calls.
/// @param offered What the server offers.
/// @param method The request's method.
/// @param params Its parameters.
/// @return What answers it, or nothing if the method calls nothing.
/// @throws ProtocolError If it names nothing the server offers.
std::optional<Target> targetOf(const Server::Impl& offered, std::string_view method, const json& params) {
	const std::scoped_lock lock(offered.mutex);
	const std::string name = textAt(params, "name");
	if(method == "tools/call") {
		const auto tool = std::ranges::find(offered.tools, name, &Tool::name);
		if(tool == offered.tools.end() || name.empty())
			throw ProtocolError(ErrorCode::InvalidParams, "unknown tool " + quoted(params, "name"));
		return Target{.name = name, .arguments = argumentsOf(params), .handler = tool->run, .tool = true};
	}
	if(method == "prompts/get") {
		const auto prompt = std::ranges::find(offered.prompts, name, &Prompt::name);
		if(prompt == offered.prompts.end() || name.empty())
			throw ProtocolError(ErrorCode::InvalidParams, "unknown prompt " + quoted(params, "name"));
		return Target{.name = name, .arguments = argumentsOf(params), .handler = prompt->get, .tool = false};
	}
	if(method == "resources/read") return resourceAt(offered, textAt(params, "uri"));
	return std::nullopt;
}

/// Runs a call's handler, answering for it when it fails.
/// @param target What to run.
/// @param request The call.
void answerWith(const Target& target, const std::shared_ptr<Request>& request) {
	try {
		target.handler(request);
	} catch(const ProtocolError& failure) {
		request->fail(failure.code(), failure.what());
	} catch(const std::exception& failure) {
		if(target.tool) request->answer(toolText(std::string("error: ") + failure.what(), true));
		else request->fail(ErrorCode::Internal, failure.what());
	}
}

/// Follows or stops following a resource.
/// @param state The session.
/// @param params The request's parameters.
/// @param follow Whether to follow it.
/// @throws ProtocolError If there is no such resource, or too many are followed.
void subscribe(Session::State& state, const json& params, bool follow) {
	const std::string uri = textAt(params, "uri");
	if(follow) {
		const std::scoped_lock lock(state.server->mutex);
		static_cast<void>(resourceAt(*state.server, uri));
	}
	{
		const std::scoped_lock lock(state.mutex);
		if(follow == state.subscriptions.contains(uri)) return;
		if(follow && state.subscriptions.size() >= maxSubscriptions)
			throw ProtocolError(ErrorCode::InvalidRequest, "too many resources followed");
		if(follow) state.subscriptions.insert(uri);
		else state.subscriptions.erase(uri);
	}
	if(!state.events.follows) return;
	try {
		state.events.follows(uri, follow);
	} catch(...) {
		const std::scoped_lock lock(state.mutex);
		state.subscriptions.erase(uri);
		throw;
	}
}

/// Starts a call.
/// @param state The session.
/// @param id The request's id.
/// @param params Its parameters.
/// @param target What answers it.
/// @throws ProtocolError If its id is in use, or too many calls are running.
void start(const std::shared_ptr<Session::State>& state, const json& id, const json& params, Target target) {
	auto impl = std::make_shared<Request::Impl>();
	impl->session = state;
	impl->id = id;
	impl->name = target.name;
	impl->arguments = std::move(target.arguments);
	impl->context = state->context;
	if(const auto meta = params.find("_meta"); meta != params.end() && meta->is_object())
		if(const auto token = meta->find("progressToken");
		   token != meta->end() && (token->is_string() || token->is_number_integer()))
			impl->progressToken = *token;
	{
		const std::scoped_lock lock(state->mutex);
		if(state->running.contains(id.dump()))
			throw ProtocolError(ErrorCode::InvalidRequest, "invalid request: a call with this id is running");
		if(state->running.size() >= state->server->options.maxCalls)
			throw ProtocolError(ErrorCode::InvalidRequest, "too many calls at once: wait for one to end");
		state->running.emplace(id.dump(), impl);
	}
	auto work = [request = std::make_shared<Request>(std::move(impl)), target = std::move(target)] {
		answerWith(target, request);
	};
	if(state->server->options.runner) state->server->options.runner(std::move(work));
	else work();
}

/// Answers a request.
/// @param state The session.
/// @param id The request's id.
/// @param method Its method.
/// @param params Its parameters.
/// @throws ProtocolError If it can't be answered.
void answer(const std::shared_ptr<Session::State>& state, const json& id, const std::string& method,
            const json& params) {
	if(method == "initialize") {
		if(state->events.initialize) state->events.initialize(params);
		state->result(id, handshake(*state->server, params));
	} else if(method == "ping") {
		state->result(id, json::object());
	} else if(method == "resources/subscribe" || method == "resources/unsubscribe") {
		subscribe(*state, params, method == "resources/subscribe");
		state->result(id, json::object());
	} else if(json list = listOf(*state->server, method); !list.is_null()) {
		state->result(id, std::move(list));
	} else if(std::optional<Target> target = targetOf(*state->server, method, params)) {
		start(state, id, params, std::move(*target));
	} else {
		throw ProtocolError(ErrorCode::MethodNotFound, "method not found: " + method);
	}
}

/// Takes a notification.
/// @param state The session.
/// @param method Its method; an unknown one is ignored, as JSON-RPC asks.
/// @param params Its parameters.
void take(Session::State& state, std::string_view method, const json& params) {
	if(method == "notifications/initialized") {
		{
			const std::scoped_lock lock(state.mutex);
			state.isReady = true;
		}
		if(state.events.ready) state.events.ready();
	} else if(method == "notifications/cancelled" && params.contains("requestId")) {
		std::shared_ptr<Request::Impl> call;
		{
			const std::scoped_lock lock(state.mutex);
			const auto found =
			    state.running.find(params["requestId"].dump(-1, ' ', false, json::error_handler_t::replace));
			if(found == state.running.end()) return;
			call = found->second.lock();
			state.running.erase(found);
		}
		if(call) call->cancel();
	}
}

/// Tells whether a message is one JSON-RPC object this server can answer.
/// @param message The message.
/// @return Whether it is: an object whose params, if any, are one too.
bool usable(const json& message) {
	return message.is_object() && (!message.contains("params") || message["params"].is_object());
}

/// Reads a message's id.
/// @param message The message.
/// @return It, or null if there is none an answer can carry.
json idOf(const json& message) {
	if(!message.is_object()) return {};
	const auto id = message.find("id");
	return id != message.end() && (id->is_string() || id->is_number()) ? *id : json();
}

} // namespace

bool speaks(std::string_view version) noexcept { return std::ranges::find(protocols, version) != protocols.end(); }

/* Session::State */

void Session::State::write(const json& message, const json& about) {
	const std::string text = message.dump(-1, ' ', false, json::error_handler_t::replace);
	const std::scoped_lock whole(sending);
	{
		const std::scoped_lock lock(mutex);
		if(!open) return;
	}
	send(text, about);
}

void Session::State::result(const json& id, json result) {
	write({{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}}, id);
}

void Session::State::error(const json& id, ErrorCode code, std::string_view message) {
	write({{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", static_cast<int>(code)}, {"message", message}}}}, id);
}

bool Session::State::notify(std::string_view method, json params) {
	{
		const std::scoped_lock lock(mutex);
		if(!open || !isReady) return false;
	}
	json message = {{"jsonrpc", "2.0"}, {"method", method}};
	if(!params.is_null()) message["params"] = std::move(params);
	write(message, json());
	return true;
}

/* Session */

Session::Session(const Server& server, Send send, std::any context)
    : Session(server, std::move(send), std::move(context), Events()) {}

Session::Session(const Server& server, Send send, std::any context, Events events) : state_(std::make_shared<State>()) {
	state_->server = server.impl_;
	state_->send = std::move(send);
	state_->context = std::move(context);
	state_->events = std::move(events);
	const std::scoped_lock lock(server.impl_->mutex);
	server.impl_->sessions.push_back(state_);
}

Session::~Session() { close(); }

bool Session::receive(std::string_view message) {
	json parsed;
	if(message.size() > state_->server->options.maxMessageBytes) {
		state_->error(json(), ErrorCode::InvalidRequest, "invalid request: the message is too long");
		return true;
	}
	try {
		parsed = parseUntrusted(message);
	} catch(const std::exception&) {
		state_->error(json(), ErrorCode::ParseError, "parse error");
		return true;
	}
	const json id = idOf(parsed);
	if(!usable(parsed) || (parsed.contains("id") && id.is_null())) {
		state_->error(id, ErrorCode::InvalidRequest, "invalid request: expected one JSON-RPC object");
		return true;
	}
	const std::string method = textAt(parsed, "method");
	const json params = parsed.value("params", json::object());
	if(id.is_null()) {
		take(*state_, method, params);
		return false;
	}
	// The answer to a request of the server's own: it makes none, so there is nothing it could answer
	if(method.empty() && (parsed.contains("result") || parsed.contains("error"))) return false;
	try {
		answer(state_, id, method, params);
	} catch(const ProtocolError& failure) {
		state_->error(id, failure.code(), failure.what());
	} catch(const std::exception& failure) {
		state_->error(id, ErrorCode::Internal, failure.what());
	}
	return true;
}

bool Session::notify(std::string_view method, json params) { return state_->notify(method, std::move(params)); }

bool Session::ready() const {
	const std::scoped_lock lock(state_->mutex);
	return state_->isReady;
}

std::size_t Session::pending() const {
	const std::scoped_lock lock(state_->mutex);
	return state_->running.size();
}

void Session::close() {
	std::map<std::string, std::weak_ptr<Request::Impl>> running;
	{
		const std::scoped_lock lock(state_->sending, state_->mutex); // a message being sent goes out whole
		state_->open = false;
		running.swap(state_->running);
	}
	for(const auto& [id, call] : running)
		if(const std::shared_ptr<Request::Impl> alive = call.lock()) alive->cancel();
}

} // namespace affresco::mcp
