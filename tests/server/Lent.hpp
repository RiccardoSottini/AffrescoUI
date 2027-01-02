#pragma once

/// @file
/// Osteria whose people come with grants, and hand them on.

#include "Osteria.hpp"

#include <affresco/signin/SignIn.hpp>

#include <memory>
#include <string>
#include <variant>

namespace affresco::server::test {

/// A server that asks what each viewer's grant allows.
struct Lent {
	/// Opens it. @param program The program.
	explicit Lent(std::shared_ptr<const Program> program = osteria())
	    : signIn(vault, options()), room(std::move(program), signIn.grants()) {
		if(room.server.program().models().contains("staff"))
			room.give("staff", {{"id", "s1"}, {"person", "ana"}, {"name", "Ana"}, {"role", "owner"}});
	}
	/// By the room's clock. @return The options.
	signin::Options options() const {
		signin::Options made;
		made.clock = [this] { return *room.clock; };
		return made;
	}
	/// Signs in. @param way How. @param secret What is shown. @return Who it is.
	Viewer in(const std::string& way, const std::string& secret) {
		auto entered = signIn.enter(room.server, {.way = way, .secret = secret}, "10.0.0.1");
		const auto* refusal = std::get_if<Refusal>(&entered);
		REQUIRE_MESSAGE(!refusal, (refusal ? refusal->message : ""));
		return std::get<signin::SignedIn>(entered).viewer;
	}
	/// Someone who holds a table's code. @param number The table. @return Them.
	Viewer table(int number) {
		return in("code",
		          signIn.give({.way = "code", .id = "table-" + std::to_string(number), .names = {{"table", number}}}));
	}
	/// The owner, by a token. @return Them.
	Viewer owner() { return in("token", signIn.give({.way = "token", .id = "ana"})); }
	/// Hands part of a grant on, and signs its holder in. @param giver Who. @param asked What. @return The holder.
	Viewer handed(const Viewer& giver, const json& asked) {
		const auto answer = signIn.handOn(room.server, giver, asked);
		const auto* refusal = std::get_if<Refusal>(&answer);
		REQUIRE_MESSAGE(!refusal, (refusal ? refusal->message : ""));
		return in(giver.way, std::get<signin::HandedOn>(answer).secret);
	}

	std::shared_ptr<signin::Vault> vault = signin::openVault({}); ///< Who may enter.
	signin::SignIn signIn;                                        ///< Who is who.
	Room room;                                                    ///< The server.
};

} // namespace affresco::server::test
