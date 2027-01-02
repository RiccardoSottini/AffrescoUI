#pragma once

/// @file
/// The routes a server answers: declared methods and paths, and what of a request each may see.

#include "affresco/http/Answer.hpp"
#include "affresco/http/Socket.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::http {

/// Answers a request. Runs on the handlers' threads, several at once; it may wait.
using Handler = std::function<Answer(const Call& call)>;
/// Lets a WebSocket in, or not. Runs on the handlers' threads, several at once; it may wait.
using SocketHandler = std::function<Admission(const Call& call)>;

/// One endpoint.
struct Route {
	std::string method = "GET"; ///< "GET" (which answers HEAD too), "POST", "PUT", "PATCH" or "DELETE".
	/// The path: "/hooks/payments", "/api/{name}" (one part, never empty), "/files/{path...}" (the rest, may be empty).
	std::string path{};
	std::vector<std::string> headers{}; ///< The headers it reads, in lower case; no other reaches it.
	std::vector<std::string> cookies{}; ///< The cookies it reads; no other reaches it.
	std::size_t bodyBytes = 0;          ///< The longest body it takes; 0 for Limits::bodyBytes.
	/// Whether it takes what changes something, and a WebSocket, from a page of the server's own only: a request
	/// without an Origin is refused too.
	bool sameOrigin = false;
	/// A route of the engine's, never a program's: it may read what a program can't (Authorization, the session's
	/// cookie, reservedHeader()) and set the session's cookie.
	bool engine = false;
	Handler handler{};      ///< Answers it.
	SocketHandler socket{}; ///< Lets a WebSocket in at this path; with it, method is "GET" and handler may be empty.
};

/// Whether a request's header is the engine's: a program's route can't declare it.
/// @param name The name, in lower case.
/// @return true if so.
[[nodiscard]] bool reservedHeader(std::string_view name) noexcept;

/// The routes, which don't change once a server has them: a program that changes gives the server others.
class Router {
public:
	/// A route a request matched.
	struct Match {
		const Route* route = nullptr;                                 ///< It; null when there is none.
		std::map<std::string, std::string, std::less<>> parameters{}; ///< The path's, decoded.
		std::vector<std::string> allowed{}; ///< Every method that the path takes, sorted; empty: no such path.
		bool malformed = false;             ///< A parameter can't be decoded.
	};

	/// Adds a route.
	/// @param route It.
	/// @throws std::invalid_argument If its path or method is malformed, it reads what only the engine may, it has
	/// nothing that answers, or another route has the same method and path.
	void add(Route route);
	/// The route of a request: a written path beats one with a parameter, and that one a path that takes the rest.
	/// @param method The request's method; HEAD matches GET.
	/// @param path Its path, as sent.
	/// @param socket Whether it asks for a WebSocket: then only a route that serves them matches.
	/// @return The match.
	[[nodiscard]] Match match(std::string_view method, std::string_view path, bool socket = false) const;
	/// How many routes there are.
	/// @return The count.
	[[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
	/// One part of a path.
	struct Part {
		/// Its kind, the more exact first.
		enum class Kind : std::uint8_t {
			Written, ///< Text.
			Any,     ///< One part.
			Rest     ///< The rest of the path.
		};
		Kind kind = Kind::Written; ///< See Kind.
		std::string text{};        ///< The text, or the parameter's name.
	};
	/// A route and its path's parts.
	struct Entry {
		std::unique_ptr<const Route> route; ///< It, where Match::route stays true.
		std::vector<Part> parts;            ///< The path's.
	};

	/// Reads a route's path.
	/// @param path The path.
	/// @return Its parts.
	/// @throws std::invalid_argument If it is malformed.
	[[nodiscard]] static std::vector<Part> partsOf(const std::string& path);
	/// Reads one part of a route's path.
	/// @param text The part, as it is written.
	/// @param names The names of the parameters before it. A parameter's is added.
	/// @param part Gets it.
	/// @return Why it can't be one, as the end of a sentence on the path; nullptr if it can.
	[[nodiscard]] static const char* readPart(std::string_view text, std::set<std::string, std::less<>>& names,
	                                          Part& part);
	/// Whether a path as sent has a route's shape.
	/// @param parts The route's.
	/// @param sent The path's parts, as sent.
	/// @return true if so.
	[[nodiscard]] static bool fits(const std::vector<Part>& parts, const std::vector<std::string_view>& sent);
	/// Reads a path's parameters.
	/// @param parts The route's.
	/// @param sent The path's parts, as sent.
	/// @param match Receives them.
	static void readParameters(const std::vector<Part>& parts, const std::vector<std::string_view>& sent, Match& match);

	std::vector<Entry> entries_; ///< The more exact first.
};

} // namespace affresco::http
