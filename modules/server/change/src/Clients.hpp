#pragma once

/// @file
/// What the clients of an app name of its server, against what the people they are for are offered. The server refuses
/// a call whatever a client says: this tells whoever changes a client, before its people find out.

#include "affresco/change/Changes.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <string>
#include <vector>

namespace affresco::change {

/// A name that a client says, of something that the people it is for aren't offered.
struct Unoffered {
	std::string client;             ///< The client.
	std::string name;               ///< The query, the command or the topic, as the client names it: `shop/tonight`.
	std::vector<std::string> roles; ///< Whom the client is for.
	/// Whether the client can't work with it: one of its queries or topics is from it. Else its code names it, which
	/// may ask first whether it is offered (`may?`).
	bool needed = false;

	/// It as a sentence. @return `The client guest asks for shop/tonight, which a guest isn't offered.`
	[[nodiscard]] std::string text() const;
};

/// What a change makes clients name that the people they are for aren't offered: names a client didn't say before, or
/// said while they were offered. A name from before the change that an older contract still bridges (`:was`) is
/// offered.
/// @param before The app that runs. @param old Its program. @param after The app proposed. @param now Its program.
/// @param audiences Whom the clients are for; one that isn't there is for the role of its own name, if there is one,
/// else for every role.
/// @return They, client by client.
[[nodiscard]] std::vector<Unoffered> unofferedIn(const json& before, const server::Program& old, const json& after,
                                                 const server::Program& now, const Audiences& audiences);

} // namespace affresco::change
