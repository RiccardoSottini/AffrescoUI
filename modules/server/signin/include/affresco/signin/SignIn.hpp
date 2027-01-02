#pragma once

/// @file
/// Who a connection speaks for (RFC 0009 section 9): from what it shows (a code, a device's token, a session) to a
/// Viewer, which no message can change afterwards.

#include <affresco/net/AddressRate.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/signin/Vault.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::signin {

/// How long a sign-in lasts, and how often it may fail.
struct Options {
	std::int64_t sessionMs = std::int64_t{12} * 3'600'000;  ///< A session ends after so long unused.
	std::int64_t longestMs = std::int64_t{720} * 3'600'000; ///< And after so long however much it is used.
	double attempts = 10;                                   ///< Failed attempts one address may make at once.
	double attemptsPerSecond = 0.2;                         ///< How many of them come back each second.
	std::function<std::int64_t()> clock{};                  ///< The time, in ms since 1970; empty for the computer's.
};

/// What someone shows.
struct Proof {
	std::string way;    ///< `code`, `token`, `session`, or `bearer` for one of the last two; another is refused.
	std::string secret; ///< The code, the token or the session.
	bool stays = true;  ///< Whether a session is made of it: not for one request that brings its token itself.
};

/// Someone signed in.
struct SignedIn {
	server::Viewer viewer;  ///< Who, with their roles.
	std::string session;    ///< A new session's secret, given to them once; "" when they came with it or it isn't kept.
	std::string place;      ///< The session's place in the vault, or "" without one.
	std::string grant;      ///< The grant's.
	std::int64_t until = 0; ///< When it ends unless it is used, in ms since 1970.
};

/// Signs people and devices in. Safe to use from any thread, but enter() wants the server, so it is called from a job
/// of its Home.
class SignIn {
public:
	/// Signs in with what a vault holds. @param vault It. @param options How long, how often.
	explicit SignIn(std::shared_ptr<Vault> vault, Options options = {});

	/// Makes a grant. @param grant Whom it lets in; its secret is made here.
	/// @return The secret, shown once: only its hash is kept.
	/// @throws std::invalid_argument If the grant says no way there is, or no id.
	std::string give(Grant grant);

	/// Finds out who someone is.
	/// @param server The server, whose program says which ways there are and which roles they give.
	/// @param proof What they show.
	/// @param address Where they come from: failures are counted for it.
	/// @return Who, or a refusal that doesn't say what was wrong with what they showed.
	[[nodiscard]] std::variant<SignedIn, server::Refusal> enter(server::Server& server, const Proof& proof,
	                                                            const std::string& address);
	/// Ends a session: every connection that has it learns of it by endings(). @param place Its place.
	void leave(const std::string& place);
	/// Ends the session of a secret, if there is one. @param secret The session.
	void leaveWith(const std::string& secret);
	/// Whether a sign-in still stands, and renews its session while it is used.
	/// @param who It; its `until` follows. @return false if it ended, or its grant did.
	[[nodiscard]] bool stands(SignedIn& who);
	/// Whether a sign-in still stands with every role it had. A token's roles are what the records say now, a code's
	/// don't change. @param server The server, so from a job of its Home. @param who It. @return false if not.
	[[nodiscard]] bool stands(server::Server& server, SignedIn& who);
	/// A number that changes when a session ended or a grant was taken back, by any process. @return It.
	[[nodiscard]] std::int64_t endings() { return vault_->endings(); }
	/// Calls something each time a session is ended here, so that what it held ends at once: a binding posts a job.
	/// Called before the first sign-in. @param ended It, on whichever thread ended the session.
	void whenEnded(std::function<void()> ended) { ended_.push_back(std::move(ended)); }
	/// Forgets what has ended. Now and then.
	void tidy() { vault_->forget(now()); }

private:
	/// The time. @return It, in ms since 1970.
	[[nodiscard]] std::int64_t now() const;
	/// Goes on with a session. @param secret It. @param who Gets where it is. @return Its grant, or std::nullopt.
	std::optional<Grant> resumed(const std::string& secret, SignedIn& who);
	/// A grant whose secret was shown. @param way The way. @param secret The secret. @return It, or std::nullopt.
	std::optional<Grant> granted(const std::string& way, const std::string& secret);
	/// What lets somebody in: a `bearer` is a session or a token. @param proof What they show.
	/// @param takesTokens Whether the server takes tokens. @param who Gets where their session is, if they came with
	/// one.
	/// @return The grant, or std::nullopt.
	std::optional<Grant> shown(const Proof& proof, bool takesTokens, SignedIn& who);
	/// Makes a session. @param grant What it comes from. @param who Gets it.
	void begin(const Grant& grant, SignedIn& who);
	/// Renews a session that has used up half its time. @param session It.
	void renew(Session& session);

	std::shared_ptr<Vault> vault_;             ///< Where they are kept.
	Options options_;                          ///< See Options.
	net::AddressRate failures_;                ///< Failed attempts, by address.
	std::vector<std::function<void()>> ended_; ///< See whenEnded().
};

} // namespace affresco::signin
