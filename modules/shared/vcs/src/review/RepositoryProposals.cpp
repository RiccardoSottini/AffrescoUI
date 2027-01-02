/// @file
/// vcs::Repository's proposals, a branch each: opening and extending them, listing them for review,
/// previewing, accepting and rejecting them (VERSION_CONTROL.md, "Review: proposals are branches"), and the
/// preview of a past commit of main (VERSION_CONTROL.md, "The history film").

#include "affresco/vcs/Repository.hpp"
#include "affresco/core/Log.hpp"

#include "revisions/Budget.hpp"
#include "revisions/Deltas.hpp"
#include "revisions/Revisions.hpp"
#include "permissions/Permissions.hpp"
#include "Reasons.hpp"

#include <algorithm>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace affresco::vcs {

using expect::fail;

namespace {

/// Applies a JSON Patch operation to the live state the history film shows, if it applies there.
/// @param state The state, changed in place if it applies.
/// @param operation The operation, its paths in the state.
/// @return Whether it applied: one that doesn't (the state moved on since) changes nothing.
bool applied(json& state, json operation) {
	try {
		json changed = state;
		detail::applyOperation(changed, std::move(operation), "the history film's state");
		state = std::move(changed);
		return true;
	} catch(const json::exception&) {
		return false;
	} catch(const DocumentError&) {
		return false;
	}
}

/// A short preview of a value for a reviewer, on one line: text as is, the rest as JSON, each run of white space
/// (line breaks too: a definition's text has them) as one space, cut at 48 bytes without splitting a character.
/// @param value The value.
/// @return The preview.
std::string preview(const json& value) {
	constexpr std::size_t most = 48, kept = 45;
	const std::string raw = value.is_string() ? value.get<std::string>() : value.dump();
	std::string text;
	bool space = false;
	for(const char c : raw) {
		if(c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\v') {
			space = !text.empty();
			continue;
		}
		if(space) text += ' ';
		space = false;
		text += c;
		if(text.size() > most) break; // long enough to be cut
	}
	if(text.size() > most) {
		std::size_t cut = kept;
		while(cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) --cut; // not inside a character
		text = text.substr(0, cut) + "...";
	}
	return text;
}

/// One operation as a line for a reviewer: "set #statusBar/color to @topBar", "remove #badge".
/// @param op The operation.
/// @return The line.
std::string summary(const json& op) {
	const std::string kind = op.value("op", "");
	const std::string path = op.value("path", "");
	if(kind == "remove") return "remove " + path;
	if(kind == "move" || kind == "copy") return kind + " " + op.value("from", "") + " to " + path;
	if(kind == "test") return "check " + path;
	if(kind == "add") return "add at " + path + ": " + preview(op.value("value", json()));
	return "set " + path + " to " + preview(op.value("value", json()));
}

/// A text cut to at most a number of bytes, never inside a character.
/// @param text The text.
/// @param most The most bytes.
/// @return It, or its start.
std::string cutText(std::string_view text, std::size_t most) {
	if(text.size() <= most) return std::string(text);
	std::size_t cut = most;
	while(cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) --cut; // not inside a character
	return std::string(text.substr(0, cut));
}

} // namespace

std::vector<Repository::Commit> Repository::branchOf(const Proposal& proposal) const {
	std::vector<Commit> commits;
	for(std::string id = proposal.head; id != proposal.base; id = objects_.at(id).parents.front())
		commits.insert(commits.begin(), objects_.at(id));
	return commits;
}

// The commits are replayed in order on main's head (unchanged ones keep their ids)
json Repository::replay(Proposal& proposal, std::vector<Commit> commits) {
	json document = mainDocument(), state = committedState(), patch = json::array();
	std::string parent = main_.back();
	int number = mainHead().number;
	std::vector<std::string> touches;
	json run = json::array();
	const bool several = shared(commits);
	std::vector<Commit> stored; // the commits move away: what the parts are judged from
	for(Commit& c : commits) {
		if(c.run.is_array()) run.insert(run.end(), c.run.begin(), c.run.end());
		Prepared next = prepare(c.patch, document, state);
		for(std::string& area : next.touches)
			if(std::ranges::find(touches, area) == touches.end()) touches.push_back(std::move(area));
		state = std::move(next.state);
		c.patch = std::move(next.patch);
		patch.insert(patch.end(), c.patch.begin(), c.patch.end());
		c.parents = {parent};
		c.number = ++number;
		const Commit& kept = store(std::move(c), next.document, &document);
		parent = kept.id;
		if(several) stored.push_back(kept);
		document = std::move(next.document);
	}

	json builtTree;
	const json before = detail::view(rulesDocument(), committedState()),
	           after = detail::view(judged(document, builtTree), state);
	if(run.size() > 1000) fail("revision.run", "a proposal runs at most 1,000 steps");
	if(!run.empty()) rules_.checkRun(after, run); // on the document it will run on
	proposal.parts = several ? partsOf(stored) : json::array(); // each under its own author's rules
	const Verdict verdict = several ? Verdict{Verdict::Kind::Ask, "it holds the parts of several authors", true}
	                                : evaluate(before, after, proposal.author, true, run);
	if(verdict.kind == Verdict::Kind::Deny) fail("revision", verdict.reason);

	proposal.base = main_.back();
	proposal.head = parent;
	proposal.commits = commits.size();
	proposal.patch = std::move(patch);
	proposal.reason = verdict.kind == Verdict::Kind::Ask ? verdict.reason : "proposals are always reviewed";
	proposal.remember = rememberedRules(proposal.author, touches, verdict.askedByRule);
	proposal.touches = std::move(touches);
	proposal.conflicts = json::array();
	proposal.behaviour = rules_.behaviourLines(before, after);
	proposal.impact = rules_.impact(before, after);
	proposal.policy = reviewNeeds(before, after, {}).first;
	proposal.run = std::move(run);
	proposal.person = personNeeds(proposal, before, after);
	proposal.assets = assetChanges(before, after);
	return document;
}

// Rebased on main's head, with the new commit last; what was approved before no longer is
void Repository::extend(Proposal& proposal, const json& revision, const std::string& author, json changes) {
	if(!proposal.undo.is_null())
		fail("revision.proposal", "proposal #" + std::to_string(proposal.id) + " is an undo: it takes no more commits");
	std::vector<Commit> commits = branchOf(proposal);
	Commit added;
	added.author = added.committer = author;
	added.message = detail::messageOf(revision);
	added.time = detail::utcNow();
	added.patch = std::move(changes);
	added.run = runOf(revision);
	added.undo = revision.value("undo", json());
	added.gesture = gesture_;
	const json undo = added.undo;
	commits.push_back(std::move(added));
	// accept() replays them all as one patch: refused now, not once a reviewer has looked at it
	std::size_t operations = 0;
	for(const Commit& c : commits) operations += c.patch.size();
	detail::expectFewEnoughOperations(operations);

	replay(proposal, std::move(commits));
	proposal.undo = undo;
	describeUndoProposal(proposal);
	proposal.approvals.clear();
	proposal.reviewedHeads.clear();
}

std::vector<std::string> Repository::rememberedRules(const std::string& author, const std::vector<std::string>& touches,
                                                     bool askedByRule) {
	std::vector<std::string> rules;
	if(!askedByRule && !touches.empty() && std::ranges::all_of(touches, detail::narrow))
		for(const std::string& area : touches) rules.push_back(detail::channelOf(author) + "(" + area + ")");
	return rules;
}

RevisionResult Repository::push(const json& revision, const std::string& author, const json& changes) {
	const int id = expect::integer(revision["proposal"], "revision.proposal");
	Proposal* proposal = findProposal(id);
	if(!proposal) fail("revision.proposal", "no open proposal " + std::to_string(id));
	if(proposal->author != author && !rules_.severalAuthors())
		fail("revision.proposal",
		     "proposal #" + std::to_string(id) + " is by '" + proposal->author + "': only its author may push to it");
	checkParent(revision);

	Proposal updated = *proposal;
	extend(updated, revision, author, changes);
	*proposal = std::move(updated);
	saveHistory();
	if(previewing_ == id) endPreview(); // what was shown is out of date
	proposalsChanged();
	return {RevisionStatus::Proposed, mainHead().number, proposal->head, id, {}};
}

std::vector<ProposalInfo> Repository::proposals() const {
	std::vector<ProposalInfo> result;
	for(const Proposal& p : proposals_) {
		std::vector<std::string> changes;
		for(const json& op : p.patch) changes.push_back(summary(op));
		ProposalInfo& info = result.emplace_back(
		    ProposalInfo{p.id, "proposal/" + std::to_string(p.id), p.author, p.message, p.base, p.head, p.commits,
			             p.patch.size(), p.touches, p.remember, std::move(changes), p.reason, p.time});
		info.conflicts = p.conflicts;
		info.approvals = p.approvals;
		info.policy = p.policy;
		info.behaviour = p.behaviour;
		info.assets = p.assets;
		info.run = p.run;
		info.person = p.person;
		info.impact = p.impact;
		info.leftOut = p.leftOut;
		info.undo = p.undo;
		info.parts = p.parts;
	}
	return result;
}

std::vector<ClosedProposalInfo> Repository::closedProposals() const { return {closed_.begin(), closed_.end()}; }

json Repository::proposalDiff(int proposal) const {
	const Proposal* open = findProposal(proposal);
	if(!open) fail("diff", "no proposal " + std::to_string(proposal));
	const Prepared next = prepare(open->patch, mainDocument(), committedState(), {.sources = true});
	if(!next.sourceAfter.is_null()) return json::diff(next.sourceBefore, next.sourceAfter); // what accepting applies
	return json::diff(next.before, next.after);
}

// Always a merge commit (like `git merge --no-ff`): the history keeps who approved it, and the branch's commits
std::optional<std::string> Repository::accept(int proposal, const Approval& approval) {
	Proposal* open = findProposal(proposal);
	if(!open) return "AffrescoUI screen: no proposal " + std::to_string(proposal);

	// Refused approvals leave the proposal open
	if(std::optional<std::string> refused = checkApproval(*open, approval)) return refused;
	if(const std::string missing = approve(*open, approval.reviewer); !missing.empty()) {
		open->reason = "approved by " + std::to_string(countedApprovals(open->approvals)) + ", waiting for " + missing;
		saveHistory();
		proposalsChanged();
		return std::nullopt;
	}

	const Proposal taken = *open;
	std::erase_if(proposals_, [proposal](const Proposal& p) { return p.id == proposal; });
	proposalsChanged();

	std::optional<std::string> error;
	std::string merged;
	try {
		// main may have moved since the proposal was built
		Prepared next = [&] {
			try {
				return prepare(taken.patch, mainDocument(), committedState());
			} catch(const DocumentError& failure) {
				const std::string why = detail::reasonOf(failure);
				fail("proposal #" + std::to_string(proposal),
				     "no longer applies on " + describe(mainHead()) + " (" + why + "): ask its author for a new one");
			}
		}();
		if(!taken.parts.empty()) {
			(void)partsOf(branchOf(taken)); // refused if a deny rule covers a part now
		} else if(const Verdict verdict = evaluate(next.before, next.after, taken.author, false);
		          verdict.kind == Verdict::Kind::Deny) {
			fail("revision", verdict.reason);
		}
		if(!taken.run.empty()) rules_.checkRun(next.after, taken.run); // main may have moved: on what it runs on now

		Commit merge;
		merge.parents = {taken.head};
		merge.author = taken.author;
		merge.committer = approval.reviewer;
		merge.message = taken.message;
		merge.time = detail::utcNow();
		merge.proposal = proposal;
		merge.patch = taken.patch;
		if(!taken.run.empty()) merge.run = taken.run; // run once, now, by the host (onCommit)
		merge.undo = taken.undo;                      // what it undid, as its branch's commit says
		merge.gesture = std::ranges::all_of(branchOf(taken), &Commit::gesture); // a gesture's, if all of it is
		merged = land(std::move(merge), std::move(next.document), std::move(next.state)).id;

		if(approval.dontAskAgain) {
			for(const std::string& rule : taken.remember)
				if(std::ranges::find(grants_, rule, &Grant::rule) == grants_.end())
					grants_.push_back({rule, approval.reviewer, proposal, detail::utcNow(), grantsExpire(approval)});
			onReviewChanged();
		}
	} catch(const DocumentError& failure) {
		error = failure.what();
		keepClosed(taken, "failed", *error);
	}
	saveHistory(); // the proposal is closed, merged or not, and grants may have been added
	onDecision({proposal, error, mainHead().number, merged});
	return error;
}

bool Repository::reject(int proposal, std::string_view reason) {
	if(!findProposal(proposal)) return false;

	if(previewing_ == proposal) endPreview();
	keepClosed(*findProposal(proposal), "rejected", reason);
	std::erase_if(proposals_, [proposal](const Proposal& p) { return p.id == proposal; });
	saveHistory();
	proposalsChanged();
	onDecision({proposal,
	            "rejected by the reviewer" + (reason.empty() ? std::string() : ": " + std::string(reason)),
	            mainHead().number,
	            {}});
	return true;
}

void Repository::keepClosed(const Proposal& proposal, std::string_view outcome, std::string_view reason) {
	closed_.push_back({proposal.id, cutText(proposal.author, mostClosedText), cutText(proposal.message, mostClosedText),
	                   cutText(proposal.time, mostClosedText), proposal.base, proposal.head, std::string(outcome),
	                   cutText(reason, mostClosedReason), detail::utcNow()});
	while(closed_.size() > mostClosedProposals) {
		const ClosedProposalInfo oldest = std::move(closed_.front());
		closed_.pop_front();
		dropBranch(oldest);
	}
}

// Every commit main, the open and the other closed proposals reach, along all parents: a merge commit's second
// parent is a merged branch, and a commit's id is its content, so two branches may share one
void Repository::dropBranch(const ClosedProposalInfo& closed) {
	std::vector<std::string> pending{main_.back()};
	for(const Proposal& open : proposals_) pending.push_back(open.head);
	for(const ClosedProposalInfo& kept : closed_) pending.push_back(kept.head);
	std::unordered_set<std::string> reached;
	while(!pending.empty()) {
		const std::string id = std::move(pending.back());
		pending.pop_back();
		const auto commit = objects_.find(id);
		if(commit == objects_.end() || !reached.insert(id).second) continue;
		pending.insert(pending.end(), commit->second.parents.begin(), commit->second.parents.end());
	}
	for(std::string id = closed.head; id != closed.base && !reached.contains(id);) {
		const auto commit = objects_.find(id);
		if(commit == objects_.end() || commit->second.parents.empty()) break;
		std::string parent = commit->second.parents.front();
		objects_.erase(commit);
		id = std::move(parent);
	}
}

// Only the person settles what a merge left out, and their value comes as the proposal's author's own commit
std::optional<std::string> Repository::resolveLeftOut(int proposal, std::string_view path, bool theirs,
                                                      std::string_view reviewer) {
	Proposal* open = findProposal(proposal);
	const std::string name = "proposal #" + std::to_string(proposal);
	if(!open) return "AffrescoUI screen: no " + name;
	const std::string channel = detail::channelOf(reviewer);
	if(channel == detail::channelOf(open->author))
		return "AffrescoUI screen: " + name + " is by '" + open->author + "': its author can't settle what it left out";
	if(channel != personChannel)
		return "AffrescoUI screen: only the person settles what " + name + " left out, not '" + std::string(reviewer) +
		       "'";
	const auto entry = std::ranges::find_if(
	    open->leftOut, [path](const json& part) { return part.is_object() && part.value("path", "") == path; });
	if(entry == open->leftOut.end())
		return "AffrescoUI screen: " + name + " left nothing out at '" + std::string(path) + "'";
	const auto index = entry - open->leftOut.begin();

	if(theirs) {
		const json& value = (*entry)["proposal"];
		const std::string where(path);
		const json op = value.is_null() ? json{{"op", "remove"}, {"path", where}}
		                                : json{{"op", "set"}, {"path", where}, {"value", value}};
		Proposal updated = *open;
		try {
			extend(updated, {{"author", open->author}, {"message", "Take theirs at " + where}}, open->author,
			       json::array({op}));
		} catch(const DocumentError& error) {
			return error.what();
		}
		*open = std::move(updated);
	}
	open->leftOut.erase(open->leftOut.begin() + index);
	saveHistory();
	if(previewing_ == proposal) endPreview(); // what was shown is out of date
	proposalsChanged();
	return std::nullopt;
}

std::optional<std::string> Repository::preview(int proposal) {
	const Proposal* open = findProposal(proposal);
	if(!open) return "AffrescoUI screen: no proposal " + std::to_string(proposal);

	endPreview();
	try {
		Prepared next = prepare(open->patch, document_, state_);
		committedState_ = std::exchange(state_, std::move(next.state));
		committedDocument_ = std::exchange(document_, std::move(next.document));
		committedBuilt_ = std::move(built_);
		built_ = json();
		previewing_ = proposal;
		knownAuthors_ = {}; // what is shown was just worked out: no answer kept says who wrote it
		documentChanged();
	} catch(const DocumentError& error) {
		endPreview();
		return error.what();
	}
	onReviewChanged();
	return std::nullopt;
}

// A commit's preview is the person's alone: reviewers hear of a proposal's preview ending, never of a commit's
void Repository::endPreview() {
	if(!showsPreview()) return;
	const bool proposal = previewing_.has_value();
	previewing_.reset();
	previewedCommit_.reset();
	document_ = std::move(committedDocument_);
	state_ = std::move(committedState_);
	documentChanged();
	if(proposal) onReviewChanged();
}

// Only main's commits: a proposal's are shown by preview(), which keeps what an unaccepted change runs from running
const Repository::Commit* Repository::findOnMain(std::string_view revision) const {
	if(revision.empty() || revision.size() > 128) return nullptr; // no name of a commit on main is longer
	try {
		const Commit& commit = find(json(std::string(revision)));
		const auto place = static_cast<std::size_t>(commit.number);
		const bool onMain = commit.number >= 0 && place < main_.size() && main_[place] == commit.id;
		return onMain ? &commit : nullptr;
	} catch(const DocumentError&) {
		return nullptr;
	}
}

// At most one rebuild of snapshotInterval deltas, and one build of the program
std::optional<json> Repository::documentAt(std::string_view revision) const {
	const Commit* commit = findOnMain(revision);
	if(!commit) return std::nullopt;
	try {
		json storage, tree;
		const json& shown = judged(documentAt(*commit, storage), tree);
		if(&shown == &tree) return tree;
		if(&shown == &storage) return storage;
		return shown;
	} catch(const DocumentError& error) {
		affresco::log(LogLevel::Warning, "AffrescoUI history: can't show " + describe(*commit) + ": " + error.what());
		return std::nullopt;
	}
}

std::optional<json> Repository::sourceAt(std::string_view revision) const {
	const Commit* commit = findOnMain(revision);
	if(!commit) return std::nullopt;
	try {
		json storage;
		return documentAt(*commit, storage);
	} catch(const DocumentError&) {
		return std::nullopt;
	}
}

// Newest first, each later commit's undo on a copy: one that no longer applies leaves the state as the commits after
// it left it, rather than half undone
json Repository::stateAt(const Commit& commit, const json& today) const {
	json state = today;
	for(std::size_t n = main_.size() - 1U; std::cmp_greater(n, commit.number); --n) {
		const json& undo = objects_.at(main_[n]).stateUndo;
		if(!undo.is_array() || undo.empty()) continue;
		json undone = state;
		const bool applies = std::ranges::all_of(undo, [&undone](json op) {
			for(const char* key : {"path", "from"})
				if(op.contains(key)) op[key] = op[key].get<std::string>().substr(std::string_view("/state").size());
			return applied(undone, std::move(op));
		});
		if(applies) state = std::move(undone);
	}
	return state;
}

// The same swap as a proposal's preview, with the state as it was then (stateAt()): today's is kept aside, so that
// whatever changes the state while the past is shown is dropped at the end. From one commit to another, only what
// the commits between did to the state changes, so what the person changed meanwhile stays until the end
bool Repository::previewCommit(std::string_view revision) {
	const Commit* commit = findOnMain(revision);
	if(!commit) return false;
	if(previewedCommit_ == commit->id) return true;
	json document;
	try {
		document = documentOf(*commit);
	} catch(const DocumentError& error) {
		affresco::log(LogLevel::Warning, "AffrescoUI history: can't show " + describe(*commit) + ": " + error.what());
		return false;
	}
	if(previewing_) endPreview(); // a proposal's state is the proposal's: today's comes back first
	if(previewedCommit_) {
		document_ = std::move(document);
		built_ = json();
		// What the commits between did to the state, on what the person changed while the past was shown
		for(json op : detail::delta(stateAt(objects_.at(*previewedCommit_), committedState_),
		                            stateAt(*commit, committedState_)))
			(void)applied(state_, std::move(op)); // a part the person removed meanwhile stays removed
	} else {
		committedState_ = state_;
		committedDocument_ = std::exchange(document_, std::move(document));
		committedBuilt_ = std::exchange(built_, json());
		state_ = stateAt(*commit, committedState_);
	}
	previewedCommit_ = commit->id;
	try {
		documentChanged();
	} catch(const DocumentError& error) {
		affresco::log(LogLevel::Warning, "AffrescoUI history: can't show " + describe(*commit) + ": " + error.what());
		endPreview();
		return false;
	}
	return true;
}

std::vector<std::string> Repository::changeLines(const json& patch) {
	std::vector<std::string> lines;
	for(const json& op : patch) lines.push_back(summary(op));
	return lines;
}

} // namespace affresco::vcs
