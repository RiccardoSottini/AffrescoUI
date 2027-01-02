/// @file
/// The way from a route to the server and back (Binding.hpp).

#include "Binding.hpp"

#include "affresco/api/Reading.hpp"
#include "affresco/api/Writing.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/contract/OpenApi.hpp>
#include <affresco/core/Log.hpp>

#include <utility>

namespace affresco::api {

Binding::Binding(std::shared_ptr<const server::Program> program, ApiOptions options)
    : program_(std::move(program)), options_(std::move(options)) {
	if(!options_.path.empty()) return;
	const json serve = program_->server().options.value("serve", json::object());
	options_.path = serve.is_object() ? serve.value("http", "/api") : "/api";
}

std::variant<Caller, server::Refusal> Binding::whoSent(const http::Call& call) const {
	if(!options_.signIn) return Caller{};
	return options_.signIn(call);
}

server::Answer Binding::ask(const std::function<server::Answer(server::Server&)>& question) const {
	bool asked = false;
	server::Answer answer = options_.ask([&](server::Server& server) {
		asked = true;
		return question(server);
	});
	if(auto* refusal = std::get_if<server::Refusal>(&answer); refusal && !asked) refusal->later = true; // it is busy
	return answer;
}

http::Answer Binding::refused(const server::Refusal& refusal) const { return refusedAnswer(refusal, options_.path); }

std::vector<std::string> Binding::cookies() const {
	if(options_.sessionCookie.empty()) return {};
	return {options_.sessionCookie};
}

http::Answer
Binding::readOrWatch(const http::Call& call, const Caller& caller,
                     const std::function<std::variant<server::Request, server::Refusal>(const server::Program&)>& read,
                     const std::string& topic) const {
	const auto relay = std::make_shared<Relay>();
	std::function<void()> release;
	if(call.wantsEvents && options_.streaming && !caller.session.empty())
		release = options_.streaming(caller.session, [relay] { relay->end(); });
	const std::string connection = "http-" + std::to_string(++streams_);
	std::uint64_t watch = 0;
	const server::Answer answer = ask([&](server::Server& server) -> server::Answer {
		auto request = read(server.program());
		if(auto* refusal = std::get_if<server::Refusal>(&request)) return std::move(*refusal);
		auto& asked = std::get<server::Request>(request);
		if(asked.verb != server::Verb::Watch) return server.call(caller.viewer, asked);
		const std::string commit = server.program().commit();
		asked.since = sinceOf(call.lastEvent, commit);
		const auto told = [relay = relay, topic = topic, commit = commit,
		                   path = options_.path](const server::Change& change) {
			relay->tell(changeEvent(change, topic, commit, path), change.ended.has_value());
		};
		server::Answer first = server.watch(caller.viewer, asked, connection, told, watch);
		const auto* result = std::get_if<server::Result>(&first);
		if(result && !result->again && topic.empty()) relay->tell(firstEvent(*result, commit));
		return first;
	});
	if(watch == 0) { // refused, or read once
		if(release) release();
		if(const auto* refusal = std::get_if<server::Refusal>(&answer)) return refused(*refusal);
		return readAnswer(std::get<server::Result>(answer));
	}
	return streamAnswer(relay, [release, watch, post = options_.post, later = options_.ask] {
		if(release) release();
		if(post([watch](server::Server& server) { server.unwatch(watch); })) return;
		(void)later([watch](server::Server& server) -> server::Answer { // too much waits: wait too
			server.unwatch(watch);
			return server::Result{};
		});
	});
}

std::shared_ptr<const std::string> Binding::contractText(const std::string& role, bool agent, bool openApi) const {
	const std::scoped_lock lock(mutex_);
	std::shared_ptr<const std::string>& text = texts_[role + (agent ? " agent" : "") + (openApi ? " openapi" : "")];
	if(text) return text;
	contract::Contract contract = contract::contractOf(*program_, role, agent);
	contract.ask = contract.ask && options_.takesAsks;
	text = std::make_shared<const std::string>(
	    openApi ? contract::writeOpenApi(contract, {.path = options_.path, .minified = true})
		        : contract::toJson(contract).dump() + "\n");
	return text;
}

} // namespace affresco::api
