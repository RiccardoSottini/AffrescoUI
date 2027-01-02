#pragma once

/// @file
/// The example's server asked in GraphQL, without a socket.

#include "Osteria.hpp"

#include <affresco/graphql/Execution.hpp>
#include <affresco/graphql/Schema.hpp>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::graphql::test {

using server::test::Room;

/// The schema of a role of the example's server. @param role The role. @param agent Whether an agent asks. @return It.
inline std::shared_ptr<const Schema> schemaFor(const std::string& role, bool agent = false) {
	return std::make_shared<const Schema>(schemaOf(contract::contractOf(*server::test::osteria(), role), agent));
}

/// Why a document can't be answered. @param text It. @param schema The schema. @return The errors.
inline std::vector<Error> wrongs(const std::string& text,
                                 const std::shared_ptr<const Schema>& schema = schemaFor("guest")) {
	auto made = prepare(text, schema);
	const auto* errors = std::get_if<std::vector<Error>>(&made);
	return errors ? std::move(*std::get_if<std::vector<Error>>(&made)) : std::vector<Error>{};
}

/// A document that can be answered. @param text It. @param schema The schema. @return It, ready.
inline std::shared_ptr<const Prepared> ready(const std::string& text,
                                             const std::shared_ptr<const Schema>& schema = schemaFor("guest")) {
	auto made = prepare(text, schema);
	if(const auto* errors = std::get_if<std::vector<Error>>(&made))
		FAIL(text << "\n" << errors->front().toJson().dump());
	return std::get<std::shared_ptr<const Prepared>>(made);
}

/// Asks a server. @param room The server. @param viewer Who. @param text The document. @param asked What comes with it.
/// @return The answer.
inline json answerOf(Room& room, const server::Viewer& viewer, const std::string& text, const Asked& asked = {}) {
	Execution execution(ready(text, schemaFor(viewer.roles.front(), !viewer.agent.empty())), asked);
	execution.ask(room.server, viewer);
	return execution.answer().toJson();
}

} // namespace affresco::graphql::test
