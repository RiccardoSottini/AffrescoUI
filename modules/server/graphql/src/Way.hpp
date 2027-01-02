#pragma once

/// @file
/// The way from a route to the server, and who sent a request: what the binding was handed, as its routes use it.

#include <affresco/api/Api.hpp>
#include <affresco/http/Request.hpp>
#include <affresco/server/Server.hpp>

#include <functional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::graphql {

/// The way to the server. Thread-safe.
class Way {
public:
	/// One. @param options What the binding was handed.
	explicit Way(api::ApiOptions options) : options_(std::move(options)) {}

	/// Who sent a request. @param call The request. @return They, or why they aren't answered: nobody is signed in.
	[[nodiscard]] std::variant<api::Caller, server::Refusal> whoSent(const http::Call& call) const;
	/// Asks the server something, and waits. @param question What. @return The answer.
	[[nodiscard]] server::Answer ask(const std::function<server::Answer(server::Server&)>& question) const;
	/// Ends a watch of the server's, soon. @param watch Its number.
	void unwatch(std::uint64_t watch) const;
	/// A stream of a session begins. @param caller Whose. @param end Ends it, from any thread.
	/// @return What to call once it has ended; it may be empty.
	[[nodiscard]] std::function<void()> streaming(const api::Caller& caller, std::function<void()> end) const;
	/// The cookies a route reads to know who sent a request. @return They.
	[[nodiscard]] std::vector<std::string> cookies() const;

private:
	api::ApiOptions options_; ///< What the binding was handed.
};

} // namespace affresco::graphql
