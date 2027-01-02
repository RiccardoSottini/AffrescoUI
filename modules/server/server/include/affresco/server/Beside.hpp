#pragma once

/// @file
/// Programs that stand beside a server's own (RFC 0009 section 11): what a call that names one is handed to, and what
/// such a program may name of the server it stands beside.

#include <affresco/server/Answer.hpp>

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

class Server;
struct Change;

/// What a program may name that isn't its own: a server it stands beside answers it (Environment::outside).
struct Around {
	std::set<std::string> queries{}; ///< `data.menu`.
	std::set<std::string> commands{}; ///< `(run markSoldOut {...})`, in work.
	std::set<std::string> topics{};   ///< `:from dishSoldOut`.
	/// The role its workers and jobs run as; "": each says it, with `:as`. With one, none of them may say another.
	std::string as{};
};

/// Programs beside a server's. A call that names something of one, `kitchen/addPrep`, is handed to it as it came: it
/// finds out who may itself. Everything is called from the server's thread.
class Beside {
public:
	Beside() = default;
	virtual ~Beside() = default;
	Beside(const Beside&) = delete;
	Beside& operator=(const Beside&) = delete;
	Beside(Beside&&) = delete;
	Beside& operator=(Beside&&) = delete;

	/// Whether a name is of one of them: no definition of a server has a `/` in its name. @param name The name.
	/// @return true if so.
	[[nodiscard]] static bool names(std::string_view name) noexcept { return name.contains('/'); }

	/// See Server::call(). @param server The server. @param viewer Who asks. @param request What. @return The answer.
	[[nodiscard]] virtual Answer call(Server& server, const Viewer& viewer, const Request& request) = 0;
	/// See Server::watch(). @param server The server. @param viewer Who asks. @param request What.
	/// @param connection The connection. @param told Who is told. @param id Gets a number that no watch of the
	/// server's has. @return The answer.
	[[nodiscard]] virtual Answer watch(Server& server, const Viewer& viewer, const Request& request,
	                                   const std::string& connection, std::function<void(const Change&)> told,
	                                   std::uint64_t& id) = 0;
	/// See Server::undo(). @param server The server. @param viewer Who asks. @param token The token, which names one of
	/// them. @param key The key. @return The answer.
	[[nodiscard]] virtual Answer undo(Server& server, const Viewer& viewer, const std::string& token,
	                                  const std::string& key) = 0;
	/// Whether a viewer is offered a command of one. @param server The server. @param viewer Who. @param command It.
	/// @return true if so.
	[[nodiscard]] virtual bool offers(Server& server, const Viewer& viewer, const std::string& command) = 0;
	/// Ends a watch. @param id Its number; one that isn't theirs does nothing.
	virtual void unwatch(std::uint64_t id) = 0;
	/// Ends the watches of a connection. @param connection The connection.
	virtual void leave(const std::string& connection) = 0;
	/// Something happened that a topic tells of. It is called once for each time the server is told, so twice for one
	/// event if that was delivered twice. @param server The server. @param topic The topic. @param event Its fields.
	/// @param id The event's own id, the same each time it is delivered, or "".
	virtual void told(Server& server, const std::string& topic, const json& event, const std::string& id) = 0;
	/// The server's records, grants or program may have changed: what the others answer from them may have too.
	/// @param server The server.
	virtual void moved(Server& server) = 0;
};

} // namespace affresco::server
