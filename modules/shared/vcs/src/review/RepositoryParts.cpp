/// @file
/// vcs::Repository: proposals of several authors. Each author's part is judged under that author's own rules, and
/// nobody accepts a part they wrote (VERSION_CONTROL.md, "Several authors on one proposal").

#include "affresco/vcs/Repository.hpp"

#include "permissions/Permissions.hpp"
#include "revisions/Revisions.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace affresco::vcs {

using expect::fail;

bool Repository::shared(const std::vector<Commit>& commits) {
	return std::ranges::any_of(commits, [&](const Commit& c) { return c.author != commits.front().author; });
}

// What a part does is what it changes in the document as the part before left it: an author's own rules never judge
// what somebody else wrote
json Repository::partsOf(const std::vector<Commit>& commits) const {
	json parts = json::array();
	json document = mainDocument(), state = committedState();
	for(const Commit& commit : commits) {
		Prepared next = prepare(commit.patch, document, state);
		const Verdict verdict = evaluate(next.before, next.after, commit.author, true, commit.run);
		if(verdict.kind == Verdict::Kind::Deny) fail("revision", verdict.reason);
		const bool asks = verdict.kind == Verdict::Kind::Ask;
		parts.push_back({{"author", commit.author},
		                 {"message", commit.message},
		                 {"touches", next.touches},
		                 {"decision", asks ? "ask" : "allow"},
		                 {"reason", verdict.reason}});
		document = std::move(next.document);
		state = std::move(next.state);
	}
	return parts;
}

void Repository::describeParts(Proposal& proposal) const {
	const std::vector<Commit> commits = branchOf(proposal);
	if(!shared(commits)) return;
	proposal.remember.clear();
	try {
		if(proposal.base == main_.back()) proposal.parts = partsOf(commits);
	} catch(const DocumentError&) { // NOLINT(bugprone-empty-catch): every part asks then, below
	}
	if(!proposal.parts.empty()) return;
	for(const Commit& commit : commits)
		proposal.parts.push_back({{"author", commit.author},
		                          {"message", commit.message},
		                          {"touches", json::array()},
		                          {"decision", "ask"},
		                          {"reason", "it can't be judged again as it was written"}});
}

std::optional<std::string> Repository::checkParts(const Proposal& proposal, const std::string& reviewer) const {
	const std::string name = "AffrescoUI screen: permission denied: proposal #" + std::to_string(proposal.id);
	if(proposal.base != main_.back()) return name + " was judged on an older version: its authors must push again";
	bool others = false;
	for(const json& part : proposal.parts) {
		const bool own = rules_.sameAuthor(reviewer, part["author"].get_ref<const std::string&>());
		others = others || !own;
		if(own && part["decision"].get_ref<const std::string&>() != "allow")
			return std::string(name)
			    .append(": '")
			    .append(reviewer)
			    .append("' may not accept the part they wrote (")
			    .append(part["reason"].get_ref<const std::string&>())
			    .append(")");
	}
	if(!others) return name + ": '" + reviewer + "' wrote every part of it";
	return std::nullopt;
}

std::size_t Repository::countedApprovals(const std::vector<std::string>& approvals) const {
	std::vector<std::string_view> counted;
	for(const std::string& reviewer : approvals)
		if(std::ranges::none_of(counted, [&](std::string_view one) { return rules_.sameAuthor(one, reviewer); }))
			counted.emplace_back(reviewer);
	return counted.size();
}

} // namespace affresco::vcs
