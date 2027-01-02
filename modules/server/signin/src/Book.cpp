/// @file
/// Chains of grants, checked link by link (Book.hpp).

#include "affresco/signin/Book.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>
#include <exception>
#include <set>
#include <utility>

namespace affresco::signin {

namespace {

constexpr std::size_t mostKnown = 10'000; ///< Chains remembered.

/// Whether a grant is part of the one before it: what it signs in as is never its own to say. @param grant It.
/// @param before The one before. @return true if so.
bool follows(const Grant& grant, const Grant& before) {
	return grant.parent == before.secret.place && grant.way == before.way && grant.id == before.id &&
	       grant.names == before.names && !grant.to.empty();
}

} // namespace

Book::Book(std::shared_ptr<Vault> vault) : vault_(std::move(vault)) {}

void Book::keep(Grant grant, std::int64_t now) {
	grant.made = now;
	std::string before;
	if(!grant.parent.empty()) {
		const std::vector<Grant> parents = chain(grant.parent);
		if(parents.empty() || parents.size() >= server::maxGrants || !follows(grant, parents.back()))
			throw std::runtime_error("this grant isn't part of the one it names");
		before = parents.back().signature;
	}
	grant.signature = signatureOf(grant, before, vault_->key());
	vault_->keep(grant);
}

std::vector<Grant> Book::chain(const std::string& place) const {
	std::vector<Grant> grants;
	std::string next = place;
	do {
		std::optional<Grant> grant = vault_->grant(next);
		if(!grant || grants.size() == server::maxGrants) return {};
		next = grant->parent;
		grants.push_back(std::move(*grant));
	} while(!next.empty());
	std::ranges::reverse(grants);
	std::string before;
	const Grant* last = nullptr;
	for(const Grant& grant : grants) {
		if(!sha256::sameSecret(signatureOf(grant, before, vault_->key()), grant.signature)) return {};
		if(last && !follows(grant, *last)) return {};
		before = grant.signature;
		last = &grant;
	}
	return grants;
}

server::Standing Book::judged(const std::vector<Grant>& grants) {
	server::Standing standing;
	for(const Grant& grant : grants) {
		server::Link link;
		link.grant = grant.secret.place;
		link.to = grant.to.empty() ? grant.id : grant.to;
		link.by = grant.by;
		link.roles = grant.roles;
		if(grant.may) link.may = std::set<std::string>(grant.may->begin(), grant.may->end());
		if(!grant.when.empty()) link.when = server::readCondition(grant.when);
		link.on = {grant.on.begin(), grant.on.end()};
		if(grant.until != 0) standing.until = standing.until == 0 ? grant.until : std::min(standing.until, grant.until);
		standing.counted = standing.counted || grant.runs != 0;
		standing.links.push_back(std::move(link));
	}
	return standing;
}

std::shared_ptr<const server::Standing> Book::standing(const std::string& grant, std::int64_t now) {
	try {
		const std::scoped_lock lock(mutex_);
		if(const std::int64_t endings = vault_->endings(); endings != seen_) {
			stand_.clear();
			seen_ = endings;
		}
		auto known = stand_.find(grant);
		if(known == stand_.end()) {
			const std::vector<Grant> grants = chain(grant);
			if(grants.empty()) return nullptr;
			if(stand_.size() >= mostKnown) stand_.clear();
			known = stand_.emplace(grant, std::make_shared<const server::Standing>(judged(grants))).first;
		}
		if(known->second->until != 0 && known->second->until <= now) return nullptr;
		return known->second;
	} catch(const std::exception&) { // it can't be read, so it lets nobody in
		return nullptr;
	}
}

std::vector<Count> Book::counts(const std::vector<Grant>& grants) {
	std::vector<Count> counts;
	for(const Grant& one : grants)
		if(one.runs != 0) counts.push_back({one.secret.place, one.runs});
	return counts;
}

bool Book::spend(const std::string& grant) {
	const std::vector<Grant> grants = chain(grant);
	return !grants.empty() &&
	       vault_->spend(counts(grants)); // one that another process has just taken back counts nothing
}

void Book::giveBack(const std::string& grant) { vault_->giveBack(counts(chain(grant))); }

std::int64_t Book::endings() { return vault_->endings(); }

} // namespace affresco::signin
