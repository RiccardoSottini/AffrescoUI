#pragma once

/// @file
/// What an agent with some roles is offered, as tools and resources, derived from the contracts of those roles.

#include "Reach.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::agents {

/// What a program offers some roles.
struct Offered {
	std::vector<mcp::Tool> tools;                 ///< What can be called.
	std::vector<mcp::Resource> resources;         ///< What can be read, and followed.
	std::vector<mcp::ResourceTemplate> templates; ///< The same, for the queries that must be given something.
	std::string about;                            ///< How to use it, for an agent.
};
/// Derives it. @param reach The way to the server; what is derived holds it. @param roles The roles.
/// @return It. @throws DocumentError If the program has no such role.
[[nodiscard]] Offered offeredTo(const std::shared_ptr<const Reach>& reach, const std::vector<std::string>& roles);
/// The engine's own tools: `find`, `definition`, `undo`, and `changed`, `trace`, `ask` and `propose` where there are
/// such. None decides anything. @param reach The way to the server. @param roles The roles. @return They.
[[nodiscard]] std::vector<mcp::Tool> ownTools(const std::shared_ptr<const Reach>& reach,
                                              const std::vector<std::string>& roles);

/// What an address of a resource asks for.
struct Address {
	std::string query;          ///< The query.
	json with = json::object(); ///< Its arguments, as the query's types have them.
};
/// Reads one: `app://queries/menu`, `app://queries/order/{id}`. @param program The program. @param roles The roles of
/// who asks. @param uri The address: untrusted. @return What it asks for, or std::nullopt.
[[nodiscard]] std::optional<Address> addressOf(const server::Program& program, const std::vector<std::string>& roles,
                                               std::string_view uri);

/// The tools and the resources of some roles, which every conversation with exactly those shares.
class Offer {
public:
	/// Derives them. @param reach The way to the server. @param roles The roles.
	/// @throws DocumentError If the program has no such role.
	Offer(std::shared_ptr<const Reach> reach, std::vector<std::string> roles);
	/// Derives them again, for the program that runs now: what differs is changed, and the conversations are told.
	/// @throws DocumentError If the program has no such role any more.
	void renew();
	/// What the conversations are opened with. @return It.
	[[nodiscard]] const mcp::Server& server() const noexcept { return *server_; }
	/// The roles. @return They.
	[[nodiscard]] const std::vector<std::string>& roles() const noexcept { return roles_; }

private:
	/// Offers what is new or different, and takes back what is gone. @param offered What is offered now.
	void show(Offered offered);

	std::shared_ptr<const Reach> reach_;       ///< The way to the server.
	std::vector<std::string> roles_;           ///< See roles().
	std::unique_ptr<mcp::Server> server_;      ///< See server().
	std::map<std::string, std::string> shown_; ///< What is offered, by its kind and name: its digest.
};

} // namespace affresco::agents
