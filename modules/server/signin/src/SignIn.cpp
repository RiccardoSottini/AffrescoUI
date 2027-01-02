/// @file
/// Signing in (SignIn.hpp).

#include "affresco/signin/SignIn.hpp"

#include "Secrets.hpp"

#include <affresco/net/Random.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace affresco::signin {

namespace {

using server::Refusal;
using server::RefusalKind;

constexpr std::size_t maxSecretBytes = 512; ///< Longer ones are nobody's.

} // namespace

Refusal stranger() { return {.kind = RefusalKind::SignIn, .message = "This doesn't sign you in: it may have ended."}; }

std::string newSecret() {
	static constexpr std::string_view digits = "0123456789abcdefghjkmnpqrstvwxyz";
	std::array<std::byte, 32> random{};
	net::fillRandom(random);
	std::string secret;
	for(const std::byte byte : random) secret += digits[std::to_integer<std::size_t>(byte) % digits.size()];
	return secret;
}

SignIn::SignIn(std::shared_ptr<Vault> vault, Options options)
    : vault_(std::move(vault)), book_(std::make_shared<Book>(vault_)), options_(std::move(options)),
      failures_(options_.attempts, options_.attemptsPerSecond) {}

std::int64_t SignIn::now() const {
	if(options_.clock) return options_.clock();
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

std::string SignIn::give(Grant grant) {
	if(grant.way != "code" && grant.way != "token")
		throw std::invalid_argument(R"(someone is let in by a "code" or by a "token")");
	if(grant.id.empty() || grant.id.size() > 128) throw std::invalid_argument("a grant says whom it signs in");
	if(!grant.names.is_object()) throw std::invalid_argument("a grant's names are a map");
	std::string secret = newSecret();
	grant.secret = kept(secret);
	book_->keep(std::move(grant), now());
	return secret;
}

std::optional<Grant> SignIn::granted(const std::string& way, const std::string& secret) {
	const Kept shown = kept(secret);
	std::optional<Grant> grant = vault_->grant(shown.place);
	if(!grant || !sameText(grant->secret.hash, shown.hash) || grant->way != way) return std::nullopt;
	if(!book_->standing(shown.place, now())) return std::nullopt;
	return grant;
}

void SignIn::begin(const Grant& grant, SignedIn& who) {
	who.session = newSecret();
	Session session;
	session.secret = kept(who.session);
	session.grant = grant.secret.place;
	session.latest = now() + options_.longestMs;
	const auto standing = book_->standing(grant.secret.place, now());
	if(standing && standing->until != 0) session.latest = std::min(session.latest, standing->until);
	session.until = std::min(now() + options_.sessionMs, session.latest);
	// Room for it is made first, so that it isn't the one that goes
	if(vault_->keepTo(session.grant, options_.sessionsEach - 1)) tellEnded();
	vault_->keep(session);
	who.place = session.secret.place;
	who.until = session.until;
}

void SignIn::renew(Session& session) {
	const std::int64_t further = std::min(now() + options_.sessionMs, session.latest);
	if(session.until >= session.latest || session.until - now() > options_.sessionMs / 2) return;
	session.until = further;
	vault_->keep(session);
}

std::optional<Grant> SignIn::resumed(const std::string& secret, SignedIn& who) {
	const Kept shown = kept(secret);
	std::optional<Session> session = vault_->session(shown.place);
	if(!session || !sameText(session->secret.hash, shown.hash) || session->until <= now()) return std::nullopt;
	std::optional<Grant> grant = vault_->grant(session->grant);
	if(!grant || !book_->standing(session->grant, now())) return std::nullopt;
	renew(*session);
	who.place = session->secret.place;
	who.until = session->until;
	return grant;
}

std::optional<Grant> SignIn::shown(const Proof& proof, bool takesTokens, SignedIn& who) {
	if(proof.secret.empty() || proof.secret.size() > maxSecretBytes) return std::nullopt;
	if(proof.way == "code" || proof.way == "token") return granted(proof.way, proof.secret);
	std::optional<Grant> grant = resumed(proof.secret, who);
	if(!grant && proof.way == "bearer" && takesTokens) grant = granted("token", proof.secret);
	return grant;
}

std::variant<SignedIn, Refusal> SignIn::enter(server::Server& server, const Proof& proof, const std::string& address) {
	const json ways = server.program().server().options.value("signIn", json::object());
	const bool again = proof.way == "bearer" || proof.way == "session";
	if(!again && proof.way != "code" && proof.way != "token")
		return Refusal{
		    .kind = RefusalKind::SignIn, .message = "This server doesn't sign people in that way.", .at = "way"};
	if(!again && !ways.contains(proof.way))
		return Refusal{
		    .kind = RefusalKind::SignIn, .message = "This server takes no " + proof.way + ".", .at = proof.way};
	SignedIn who;
	const std::optional<Grant> grant = shown(proof, ways.contains("token"), who);
	// Only who fails is held up, and only after the proof is looked at: everybody behind one address shares it, and
	// what keeps a secret from being guessed is its 160 random bits, never the wait
	if(!grant) {
		if(failures_.admit(address) == net::Admission::Admitted) return stranger();
		Refusal wait{.kind = RefusalKind::Limit, .message = "Too many attempts: wait a little."};
		wait.later = true;
		return wait;
	}
	who.grant = grant->secret.place;
	who.viewer.id = grant->id;
	who.viewer.way = grant->way;
	who.viewer.names = grant->names;
	who.viewer.grant = who.grant;
	who.viewer.roles = server.rolesOf(who.viewer);
	who.viewer = server.asNow(who.viewer);
	if(who.viewer.roles.empty())
		return Refusal{.kind = RefusalKind::SignIn, .message = "You are known here, but have no role yet."};
	if(who.place.empty() && proof.stays) begin(*grant, who); // unless it came with a session
	return who;
}

void SignIn::leave(const std::string& place) {
	if(place.empty()) return;
	vault_->end(place);
	tellEnded();
}

void SignIn::tellEnded() const {
	for(const auto& ended : ended_) ended();
}

void SignIn::leaveWith(const std::string& secret) {
	const Kept shown = kept(secret);
	const std::optional<Session> session = vault_->session(shown.place);
	if(session && sameText(session->secret.hash, shown.hash)) leave(shown.place);
}

bool SignIn::stands(SignedIn& who) {
	if(!book_->standing(who.grant, now())) return false;
	if(who.place.empty()) return true;
	std::optional<Session> session = vault_->session(who.place);
	if(!session || session->until <= now()) return false;
	renew(*session);
	who.until = session->until;
	return true;
}

bool SignIn::stands(server::Server& server, SignedIn& who) {
	if(!stands(who)) return false;
	if(who.viewer.way == "code") return true;
	const std::vector<std::string> now = server.rolesOf(who.viewer);
	return std::ranges::all_of(who.viewer.roles,
	                           [&](const std::string& role) { return std::ranges::contains(now, role); });
}

} // namespace affresco::signin
