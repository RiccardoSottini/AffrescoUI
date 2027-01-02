/// @file
/// Grants handed on and taken back (SignIn.hpp).

#include "Secrets.hpp"

#include "affresco/signin/SignIn.hpp"

#include <affresco/server/Moments.hpp>

#include <algorithm>
#include <exception>
#include <set>
#include <utility>

namespace affresco::signin {

namespace {

using server::Refusal;
using server::RefusalKind;

/// Refuses what is more than the giver has. @param message Why. @param at The place in what was asked. @return It.
Refusal beyond(std::string message, std::string at) {
	return {.kind = RefusalKind::Rule, .message = std::move(message), .at = std::move(at)};
}

/// The first thing asked for that the giver may not do themselves. @param server The server. @param giver They, as
/// they are now. @param standing Their grants. @param asked The grant. @return The refusal, or std::nullopt.
std::optional<Refusal> tooMuch(server::Server& server, const server::Viewer& giver,
                               const server::Standing& standing, const Grant& asked) {
	for(const std::string& role : asked.roles)
		if(!std::ranges::contains(giver.roles, role))
			return beyond("You can't hand on the role \"" + role + "\": you don't have it.", "roles");
	server::Viewer holder = giver;
	if(!asked.roles.empty()) holder.roles = asked.roles;
	for(const std::string& action : asked.may.value_or(std::vector<std::string>{})) {
		const bool known = action == "read" || action == "propose" || server.offers(holder, action);
		if(!known || !standing.allows(action))
			return beyond("You can't hand on \"" + action + "\": it isn't yours to do.", "may");
	}
	if(asked.until != 0 && standing.until != 0 && asked.until > standing.until)
		return beyond("It would outlast what you have yourself, which ends " + server::momentText(standing.until) + ".",
		              "until");
	return std::nullopt;
}

/// The least runs that a chain allows. @param grants It. @return They; 0 if none of it counts them.
std::int64_t runsOf(const std::vector<Grant>& grants) {
	std::int64_t least = 0;
	for(const Grant& grant : grants)
		if(grant.runs != 0) least = least == 0 ? grant.runs : std::min(least, grant.runs);
	return least;
}

/// Why a chain can't be made longer by a grant. @param chain It. @param asked The grant. @param now The time, in ms
/// since 1970. @return The refusal, or std::nullopt.
std::optional<Refusal> tooLong(const std::vector<Grant>& chain, const Grant& asked, std::int64_t now) {
	if(chain.size() >= server::maxGrants) return beyond("This was handed on as often as a grant may be.", "to");
	if(const std::int64_t least = runsOf(chain); least != 0 && asked.runs > least)
		return beyond("You may run " + std::to_string(least) + " yourself.", "runs");
	if(asked.until != 0 && asked.until <= now)
		return Refusal{.kind = RefusalKind::Shape, .message = "This has ended already.", .at = "until"};
	return std::nullopt;
}

/// A grant as whoever gave it sees it. @param grant It. @param used How many runs it counted. @return It.
json described(const Grant& grant, std::int64_t used) {
	json made = {{"place", grant.secret.place}, {"to", grant.to}, {"by", grant.by}, {"about", grant.note}};
	if(!grant.roles.empty()) made["roles"] = grant.roles;
	if(grant.may) made["may"] = *grant.may;
	if(!grant.when.empty()) made["when"] = grant.when;
	if(grant.until != 0) made["until"] = grant.until;
	if(grant.runs != 0) {
		made["runs"] = grant.runs;
		made["used"] = used;
	}
	return made;
}

} // namespace

std::variant<HandedOn, Refusal> SignIn::handOn(server::Server& server, const server::Viewer& viewer,
                                               const json& asked) {
	const auto standing = viewer.grant.empty() ? nullptr : book_->standing(viewer.grant, now());
	const server::Viewer giver = server.asNow(viewer);
	const std::vector<Grant> chain = standing ? book_->chain(viewer.grant) : std::vector<Grant>{};
	if(chain.empty() || giver.roles.empty()) return stranger();
	Grant made;
	try {
		made = askedFor(asked);
		if(!made.when.empty()) {
			const std::set<std::string> on = server::modelsOf(server.program(), server::readCondition(made.when));
			if(on.empty())
				return Refusal{.kind = RefusalKind::Shape, .message = "No record has these fields.", .at = "when"};
			made.on.assign(on.begin(), on.end());
		}
	} catch(const DocumentError& error) {
		return Refusal{.kind = RefusalKind::Shape, .message = error.what()};
	}
	if(std::optional<Refusal> refusal = tooMuch(server, giver, *standing, made)) return std::move(*refusal);
	if(std::optional<Refusal> refusal = tooLong(chain, made, now())) return std::move(*refusal);
	if(vault_->handedOn(viewer.grant) >= GrantLimits::handedOn)
		return Refusal{.kind = RefusalKind::Limit,
		               .message = "Take one back first: you have handed on as many as you may."};
	const Grant& last = chain.back();
	made.way = last.way;
	made.id = last.id;
	made.names = last.names;
	made.parent = last.secret.place;
	made.by = last.to.empty() ? last.id : last.to;
	const std::string secret = newSecret();
	made.secret = kept(secret);
	HandedOn given{
	    .secret = secret, .place = made.secret.place, .until = made.until == 0 ? standing->until : made.until};
	book_->keep(std::move(made), now());
	return given;
}

json SignIn::handedOn(const server::Viewer& viewer) {
	json found = json::array();
	if(viewer.grant.empty() || !book_->standing(viewer.grant, now())) return found;
	const std::vector<Grant> all = vault_->grants();
	std::vector<std::string> from = {viewer.grant};
	for(std::size_t i = 0; i < from.size(); ++i) // each level after the one before it
		for(const Grant& grant : all)
			if(!grant.parent.empty() && grant.parent == from[i]) {
				from.push_back(grant.secret.place);
				found.push_back(described(grant, grant.runs == 0 ? 0 : vault_->used(grant.secret.place)));
			}
	return found;
}

bool SignIn::takeBack(const server::Viewer& viewer, const std::string& place) {
	if(viewer.grant.empty() || viewer.grant == place || !book_->standing(viewer.grant, now())) return false;
	const std::vector<Grant> chain = book_->chain(place);
	const bool theirs =
	    std::ranges::any_of(chain, [&](const Grant& grant) { return grant.secret.place == viewer.grant; });
	return theirs && takeBack(place);
}

bool SignIn::takeBack(const std::string& place) {
	const bool there = vault_->takeBack(place);
	tellEnded();
	return there;
}

} // namespace affresco::signin
