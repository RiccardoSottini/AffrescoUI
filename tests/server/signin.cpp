/// @file
/// Signing in: grants, sessions, their ends and the attempts of an address.

#include "Osteria.hpp"

#include <affresco/signin/SignIn.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace affresco::signin {
namespace {

using server::Refusal;
using server::RefusalKind;

/// Osteria, and who may enter it.
struct Entrance {
	/// Opens it. @param sessions How many sessions a code may have.
	explicit Entrance(std::int64_t sessions = 1000)
	    : signIn(vault, options(sessions)), room(server::test::osteria(), signIn.grants()) {
		room.give("staff", {{"id", "s1"}, {"person", "ana"}, {"name", "Ana"}, {"role", "owner"}});
	}
	/// Sessions of an hour, by the room's clock. @param sessions How many a code may have. @return They.
	Options options(std::int64_t sessions) const {
		Options made;
		made.sessionsEach = sessions;
		made.sessionMs = hour;
		made.longestMs = 3 * hour;
		made.attempts = 3;
		made.attemptsPerSecond = 0.001;
		made.clock = [this] { return *room.clock; };
		return made;
	}
	/// Shows something. @param way How. @param secret What. @param address From where. @return The answer.
	std::variant<SignedIn, Refusal> show(const std::string& way, const std::string& secret,
	                                     const std::string& address = "10.0.0.1") {
		return signIn.enter(room.server, {.way = way, .secret = secret}, address);
	}

	static constexpr std::int64_t hour = 3'600'000; ///< In ms.
	std::shared_ptr<Vault> vault = openVault({});   ///< Who may enter.
	SignIn signIn;                                  ///< Who is who.
	server::test::Room room;                        ///< The server, which asks the sign-in's grants.
};

} // namespace

TEST_CASE("sign-in: a table's code names the table, and gives the role the program says") {
	Entrance at;
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	const auto entered = at.show("code", code);
	REQUIRE(std::holds_alternative<SignedIn>(entered));
	const auto& who = std::get<SignedIn>(entered);
	CHECK(who.viewer.id == "table-7");
	CHECK(who.viewer.roles == std::vector<std::string>{"guest"});
	CHECK(who.viewer.names["table"] == 7);
	CHECK(who.session.size() == 32);
	for(const Grant& grant : at.vault->grants()) CHECK_FALSE(json(grant.secret.hash).dump().contains(code));
	// The session comes back as the same viewer; a code isn't a session, nor a token
	CHECK(std::get<SignedIn>(at.show("session", who.session)).viewer.id == "table-7");
	CHECK(std::holds_alternative<Refusal>(at.show("token", code)));
	CHECK(std::get<Refusal>(at.show("account", code)).kind == RefusalKind::SignIn);
}

TEST_CASE("sign-in: a token's role is what the records say now") {
	Entrance at;
	const std::string token = at.signIn.give({.way = "token", .id = "ana"});
	CHECK(std::get<SignedIn>(at.show("token", token)).viewer.roles == std::vector<std::string>{"owner"});
	const std::string nobody = at.signIn.give({.way = "token", .id = "someone"});
	CHECK(std::get<Refusal>(at.show("token", nobody)).kind == RefusalKind::SignIn);
	at.room.store.remove("staff", "s1", "test");
	CHECK(std::holds_alternative<Refusal>(at.show("token", token)));
}

TEST_CASE("sign-in: a session lasts while it is used, and no longer than it may") {
	Entrance at;
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	auto who = std::get<SignedIn>(at.show("code", code));
	for(int i = 0; i < 3; ++i) { // used every forty minutes
		*at.room.clock += 2 * Entrance::hour / 3;
		CHECK(at.signIn.stands(who));
	}
	*at.room.clock += Entrance::hour;
	CHECK_FALSE(at.signIn.stands(who)); // three hours are over
	CHECK(std::holds_alternative<Refusal>(at.show("session", who.session)));
	who = std::get<SignedIn>(at.show("code", code));
	*at.room.clock += Entrance::hour;
	CHECK_FALSE(at.signIn.stands(who)); // an hour unused
}

TEST_CASE("sign-in: what let someone in ends, and they are out") {
	Entrance at;
	Grant tonight{.way = "code", .id = "table-7", .names = {{"table", 7}}};
	tonight.until = *at.room.clock + Entrance::hour / 2;
	const std::string code = at.signIn.give(tonight);
	auto who = std::get<SignedIn>(at.show("code", code));
	CHECK(who.until == tonight.until);
	CHECK(at.signIn.stands(who));
	*at.room.clock += Entrance::hour / 2;
	CHECK_FALSE(at.signIn.stands(who));

	const std::string other = at.signIn.give({.way = "code", .id = "table-8", .names = {{"table", 8}}});
	who = std::get<SignedIn>(at.show("code", other));
	const std::int64_t before = at.signIn.endings();
	CHECK(at.vault->takeBack(who.grant));
	CHECK(at.signIn.endings() != before);
	CHECK_FALSE(at.signIn.stands(who));
	CHECK(std::holds_alternative<Refusal>(at.show("session", who.session)));
}

TEST_CASE("sign-in: signing out ends the session, and says so") {
	Entrance at;
	int ended = 0;
	at.signIn.whenEnded([&] { ++ended; });
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	auto who = std::get<SignedIn>(at.show("code", code));
	at.signIn.leaveWith("not a session");
	CHECK(ended == 0);
	at.signIn.leaveWith(who.session);
	CHECK(ended == 1);
	CHECK_FALSE(at.signIn.stands(who));
}

TEST_CASE("sign-in: one code has so many sessions, and the one unused longest makes room for another") {
	Entrance at(3);
	int ended = 0;
	at.signIn.whenEnded([&ended] { ++ended; });
	std::vector<SignedIn> all;
	const auto enters = [&](const std::string& code) {
		*at.room.clock += 1000;
		all.push_back(std::get<SignedIn>(at.show("code", code)));
	};
	enters(at.signIn.give({.way = "code", .id = "table-8", .names = {{"table", 8}}}));
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	for(int i = 0; i < 4; ++i) enters(code);
	CHECK(ended == 1);
	CHECK_FALSE(at.signIn.stands(all[1]));
	for(const std::size_t one : std::array<std::size_t, 4>{0, 2, 3, 4}) CHECK(at.signIn.stands(all[one]));
}

TEST_CASE("sign-in: an address that fails too often waits, and whoever has what signs them in comes in from it") {
	Entrance at;
	const std::string code = at.signIn.give({.way = "code", .id = "table-7", .names = {{"table", 7}}});
	const std::string token = at.signIn.give({.way = "token", .id = "ana"});
	const auto who = std::get<SignedIn>(at.show("code", code));
	for(int i = 0; i < 3; ++i) CHECK(std::get<Refusal>(at.show("code", "guess")).kind == RefusalKind::SignIn);
	CHECK(std::get<Refusal>(at.show("code", "guess")).kind == RefusalKind::Limit);
	CHECK(std::get<Refusal>(at.show("session", "guess")).kind == RefusalKind::Limit);
	CHECK(std::get<Refusal>(at.show("code", "guess", "10.0.0.2")).kind == RefusalKind::SignIn); // another's
	// A whole room shares its address: one guest's guesses leave the others where they were
	CHECK(std::holds_alternative<SignedIn>(at.show("code", code)));
	CHECK(std::holds_alternative<SignedIn>(at.show("session", who.session)));
	CHECK(std::holds_alternative<SignedIn>(at.show("token", token)));
}

} // namespace affresco::signin
