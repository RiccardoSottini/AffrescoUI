#pragma once

/// @file
/// What every route of the binding stands on: the program, what the binding was handed, and the way to the server.

#include "affresco/api/Api.hpp"
#include "affresco/api/Streams.hpp"

#include <affresco/http/Answer.hpp>
#include <affresco/server/Server.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

namespace affresco::api {

/// What the routes of one program share. Thread-safe.
class Binding {
public:
	/// Takes them. @param program The program. @param options What the binding was handed.
	Binding(std::shared_ptr<const server::Program> program, ApiOptions options);

	/// The program. @return It.
	[[nodiscard]] const server::Program& program() const noexcept { return *program_; }
	/// What the binding was handed. @return It.
	[[nodiscard]] const ApiOptions& options() const noexcept { return options_; }

	/// Who sent a request. @param call The request. @return They, or why their sign-in is refused.
	[[nodiscard]] std::variant<Caller, server::Refusal> whoSent(const http::Call& call) const;
	/// Asks the server. @param question What. @return The answer.
	[[nodiscard]] server::Answer ask(const std::function<server::Answer(server::Server&)>& question) const;
	/// A refusal's answer. @param refusal It. @return The problem.
	[[nodiscard]] http::Answer refused(const server::Refusal& refusal) const;

	/// Answers a read, or a watch as an event stream.
	/// @param call The request. @param caller Who.
	/// @param read Reads the request on the server: its call, or why it is refused.
	/// @param topic The topic watched, or "".
	/// @return The answer.
	[[nodiscard]] http::Answer
	readOrWatch(const http::Call& call, const Caller& caller,
	            const std::function<std::variant<server::Request, server::Refusal>(const server::Program&)>& read,
	            const std::string& topic) const;

	/// The headers a route of the engine's reads. @return They.
	[[nodiscard]] static std::vector<std::string> headers() { return {"authorization", "traceparent"}; }
	/// The cookies a route of the engine's reads. @return They.
	[[nodiscard]] std::vector<std::string> cookies() const;

	/// A role's contract as JSON, or its OpenAPI document. Made once. @param role The role. @param agent Whether it is
	/// for an agent. @param openApi Which. @return It.
	[[nodiscard]] std::shared_ptr<const std::string> contractText(const std::string& role, bool agent,
	                                                              bool openApi) const;

private:
	std::shared_ptr<const server::Program> program_; ///< The program.
	ApiOptions options_;                             ///< What it was handed.
	mutable std::atomic<std::uint64_t> streams_{0};  ///< How many streams there were: each is a connection of its own.
	mutable std::mutex mutex_;                       ///< Guards texts_.
	mutable std::map<std::string, std::shared_ptr<const std::string>> texts_; ///< The contracts made, by role.
};

/// Adds the program's own routes (`defroute`). @param router The routes. @param binding The binding.
/// @throws std::invalid_argument As addApi().
void addOwnRoutes(http::Router& router, const std::shared_ptr<const Binding>& binding);

} // namespace affresco::api
