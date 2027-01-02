#pragma once

/// @file
/// vcs::Repository: Git-like version control for any JSON document and its live state.

#include "affresco/core/DocumentRules.hpp"
#include "affresco/core/Portable.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/vcs/Leases.hpp"
#include "affresco/vcs/Roles.hpp"

#include <cstddef>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::vcs {

namespace detail {
class HistoryStore;
class RevisionBudget;
} // namespace detail

/// Keeps a JSON document and its live state under version control (see VERSION_CONTROL.md).
///
/// Commits are stored by their SHA-256, which covers the document, the parents, the author and committer, the time
/// and the patch, so a commit id stands for exactly one history. "main" only grows. Proposals are branches on top of
/// main, rebuilt on main's head whenever their author pushes to them, and merged with a merge commit (like
/// `git merge --no-ff`), so the history records who approved what.
///
/// Knows nothing about what the document describes: the DocumentRules say what is valid, where "#id" nodes are, and
/// the permission rules. A rule is judged by the change's effect (the document before and after), never by the
/// paths its patch happens to use.
///
/// The history lives in memory unless openHistory() gives it a folder: then every change is written there, and the
/// next openHistory() of that folder brings it back (VERSION_CONTROL.md, "History on disk").
class Repository final : public VersionControl {
public:
	/// Most proposals one channel may have open at once, so a peer can't flood the reviewer.
	static constexpr std::size_t maxOpenProposals = 16;
	/// Most closed proposals the history keeps (closedProposals()): past it, the oldest goes, with its branch.
	static constexpr std::size_t mostClosedProposals = 50;
	/// The longest reason a closed proposal keeps, in bytes; a longer one is cut.
	static constexpr std::size_t mostClosedReason = 1024;
	/// The longest author, message or time a closed proposal keeps, in bytes; a longer one is cut.
	static constexpr std::size_t mostClosedText = 4096;
	/// How many commits apart, along first parents, commits keep their whole document: a commit is rebuilt from
	/// at most this many deltas. Chosen by measurement (VERSION_CONTROL.md, "History in proportion to the changes").
	static constexpr int snapshotInterval = 64;

	/// Puts a document under version control as revision 0.
	/// @param rules The document's rules; must outlive the repository.
	/// @param document The document; its "state" becomes the live state.
	/// @throws DocumentError If the document is not valid.
	Repository(const DocumentRules& rules, json document);
	/// Closes the history folder, if one is open, and releases its lock.
	~Repository() override;

	/// What openHistory() found.
	struct OpenedHistory {
		bool loaded = false;            ///< The history was read from the folder; otherwise a new one started there.
		std::string memoryOnly;         ///< Why changes aren't written, for example another program holds the lock;
		                                ///< empty if they are.
		std::filesystem::path setAside; ///< Where the old history went, if it began with another version of the
		                                ///< document (the screen file changed): a new one starts.
	};

	/// Keeps the history in a folder from now on: loads the history written there, or starts one. Call it
	/// before the first change.
	///
	/// A history that began with another version of the document is moved aside and a new one starts. If another
	/// program holds the folder's lock, the history is read but never written (OpenedHistory::memoryOnly says so).
	/// @param directory The folder, e.g. "~/.affrescoui/kanban.history". Created if needed.
	/// @return What it found.
	/// @throws DocumentError If the history there is damaged (what() names the file; nothing is loaded), or its last
	/// revision can't be shown, or if this repository already changed or already has a folder.
	OpenedHistory openHistory(const std::filesystem::path& directory);

	/// The document a history on disk began with: the screen's file as it was then, its parts merged in. Nothing is
	/// written or moved.
	/// @param directory The history's folder.
	/// @return It, or std::nullopt if no history is there.
	/// @throws DocumentError If the history is damaged.
	[[nodiscard]] static std::optional<json> beginningOf(const std::filesystem::path& directory);

	/// @copydoc affresco::VersionControl::setObserver
	void setObserver(VersionObserver* observer) override { observer_ = observer; }

	/* Working copy */
	[[nodiscard]] const json& document() const override { return built_.is_null() ? document_ : built_; }
	[[nodiscard]] const json& sourceDocument() const override { return document_; }
	[[nodiscard]] json programAuthors() const override;
	/// @copydoc affresco::VersionControl::commitOwnInput
	std::optional<std::string> commitOwnInput(const json& revision) override;
	/// commit() of a person's gesture on the running app (Screen::sculpt()): the commit is marked as one, and a
	/// definition it rewrites keeps the authority of whoever wrote it before (programAuthors()), as moving or tucking a
	/// part never makes the code around it the person's. Only the host's own code calls this, from the person's input.
	/// @param revision The revision, by the person.
	/// @return The error, or std::nullopt if committed.
	std::optional<std::string> commitGesture(const json& revision);
	/// propose() of a person's gesture, in the Plan mode: as commitGesture(), its merge keeps the authority of each
	/// definition it rewrites.
	/// @param revision The revision, by the person.
	/// @return As propose().
	RevisionResult proposeGesture(const json& revision);
	[[nodiscard]] json& state() override { return state_; }
	[[nodiscard]] const json& state() const override { return state_; }
	[[nodiscard]] CommitInfo head() const override { return info(mainHead()); }
	/// main's head as a document with its live state in it, what a patch from diff() applies to, previewed or
	/// not.
	/// @return The document.
	[[nodiscard]] json committedView() const;

	/* Assets (VERSION_CONTROL.md, "Assets"; RepositoryAssets.cpp) */

	/// The channel of the person: the only reviewer who may accept a change that brings assets or runs steps
	/// (the screen's own review steps and Screen::acceptProposal accept as "user").
	static constexpr std::string_view personChannel = "user";

	/// The working copy's assets: its "assets" section (the proposal's while one is previewed).
	/// @return Them, sorted by name.
	[[nodiscard]] std::vector<AssetInfo> assets() const override;
	/// An asset's bytes, as the working copy names it: from memory, or read from the history folder and checked
	/// against its SHA-256.
	/// @param name The asset's name.
	/// @return Its bytes, or nullptr if there is no such asset or its bytes can't be read (logged).
	[[nodiscard]] std::shared_ptr<const std::string> assetBytes(std::string_view name) const override;
	/// Keeps a file the person gave the app, for this run, until a revision's asset names it. Checked as an
	/// asset is (type, first bytes, DocumentRules::checkAsset); beyond maxAttachments or maxAttachmentBytes the oldest
	/// go first.
	/// @param name The file's own name, made a valid asset name.
	/// @param type Its media type.
	/// @param bytes Its bytes.
	/// @param details What the host measured, merged with what checkAsset() says.
	/// @return The attachment, or why it was refused.
	Attached attach(std::string_view name, std::string_view type, std::string bytes, json details) override;
	/// An attachment still waiting.
	/// @param id Its id.
	/// @return It, or std::nullopt.
	[[nodiscard]] std::optional<AttachmentInfo> attachment(std::string_view id) const override;

	/* Changes */
	RevisionResult submit(const json& revision) override;
	/// Submits a revision that only a reviewer may land: it opens a proposal even where the rules would apply it
	/// (deny rules still refuse it). A change set's repair goes this way (VERSION_CONTROL.md, "Self-repairing change
	/// sets").
	/// @param revision The revision, as for submit(); it can't push to a proposal.
	/// @return Proposed or rejected, never applied.
	RevisionResult propose(const json& revision) override;
	/// A merge of another version of the document into main (proposeMerge()).
	struct MergeRequest {
		json base;               ///< The common ancestor: the version both main and @ref theirs came from.
		json theirs;             ///< The other version, whose changes since @ref base are merged.
		std::string author;      ///< Who proposes it ("agent/claude-code"), judged as any author is.
		std::string message;     ///< The proposal's title.
		bool personOnly = false; ///< Only a reviewer of personChannel may accept it.
		/// The assets that come with it, as a revision's "assets" (`[{"name", "type", "text" | "data"}]`), or
		/// null.
		json assets = json();
		/// Operations appended after the merge's own (a package's new state keys), or null.
		json extra = json();
	};
	/// What proposeMerge() did: a RevisionResult, and the merge's conflicts.
	struct MergeProposed : RevisionResult {
		/// The conflicts, as `[{"path", "reason", "base", "main", "proposal"}]`, "main" being main's value and
		/// "proposal" theirs: what a proposal leaves out, or, when nothing merged cleanly, why none was opened.
		json conflicts = json::array();
	};
	/// Merges another version of the document into main's source, as a proposal (VERSION_CONTROL.md,
	/// "Rebasing"): what merged cleanly is its patch, and each conflict is kept in ProposalInfo::leftOut, where main's
	/// value stays. A proposal with parts left out can still be accepted; it goes through propose(), so the document
	/// rules, the deny rules and the limits apply whoever the author is. The live state is never merged.
	/// @param request The versions, the author and the title.
	/// @return Proposed; or Rejected, with why: "nothing to merge: main already has it", "nothing merges cleanly"
	/// (with the conflicts' paths), or what propose() refused.
	[[nodiscard]] MergeProposed proposeMerge(const MergeRequest& request);
	/// propose(), opened for only the person to accept (ProposalInfo::personOnly): for a change that drops
	/// the person's own edits, which no other reviewer may decide for them.
	/// @param revision The revision, as for propose().
	/// @return Proposed or rejected, never applied.
	RevisionResult proposeForPerson(const json& revision);
	std::optional<std::string> commit(const json& revision) override;

	/* Following another repository: the app's home, when this one is on another device (RepositoryFollow.cpp) */

	/// Takes a revision made here to the repository this one follows, which judges it.
	/// @return What to answer whoever made it: Proposed, or Rejected with why.
	using Forward = std::function<RevisionResult(const json& revision)>;
	/// Makes this repository follow another: from now on submit(), propose() and commit() hand each revision to
	/// @p forward and change nothing here, and main moves only by commitFollowed(). commit() then answers no error for
	/// a revision taken: it isn't on main, but it is on its way.
	/// @param forward Where revisions go.
	/// @param authors The followed repository's programAuthors() at the version this one began with, before the runtime
	/// loads the program again (format::Mirror::set()).
	void follow(Forward forward, json authors);
	/// Lands a version the followed repository already judged and landed: it is applied and checked as a document, but
	/// no permission or change rule judges it again. Morph, the observer and onCommit see a revision as any other.
	/// @param revision The revision, by whoever wrote it there. Its "assets" sections name bytes given with
	/// keepBytes().
	/// @param authors The followed repository's programAuthors() at that version: programAuthors() gives them here.
	/// @return The error, or std::nullopt if it landed. A version refused leaves everything as it was.
	std::optional<std::string> commitFollowed(const json& revision, json authors);
	/// Keeps an asset's bytes, for a followed version whose "assets" section names them.
	/// @param bytes The bytes.
	/// @return Their SHA-256.
	std::string keepBytes(std::string bytes);
	/// Whether the bytes of an asset are here.
	/// @param sha256 Their SHA-256.
	/// @return true if they are.
	[[nodiscard]] bool hasBytes(std::string_view sha256) const;
	[[nodiscard]] CommitInfo resolve(const json& revision) const override { return info(find(revision)); }
	[[nodiscard]] json restoreRevision(const json& revision, std::string_view author) const override;
	[[nodiscard]] json revertRevision(const json& revision, std::string_view author) const override;
	/// @copydoc affresco::VersionControl::undoPlan
	/// A three-way merge by node id (detail::merge()) of the commit's document, main's head and the commit's first
	/// parent's: what no later commit changed is undone, the rest is a conflict to choose for (VERSION_CONTROL.md,
	/// "Undo that keeps what came later"). Only a change to a model is never undone this way.
	[[nodiscard]] UndoPlan undoPlan(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override;
	/// @copydoc affresco::VersionControl::undoRevision
	/// The revision has a "parent" (main's head) and an "undo" mark, `{"of", "drop", "then"}`, which commit() and
	/// submit() check against the undo worked out again (checkUndo()). It isn't judged by the rules here: the call
	/// that lands it is. Errors start with "revert:": the plan's blocked text, the conflicts left to choose, or "main
	/// moved since you looked" when the choices were made on another head.
	[[nodiscard]] json undoRevision(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override;
	[[nodiscard]] json diff(const json& from, const json& to) const override;
	/// @copydoc affresco::VersionControl::stateOperations
	[[nodiscard]] json stateOperations(const json& from, const json& to) const override;
	[[nodiscard]] json impact(const json& from, const json& to) const override;
	[[nodiscard]] CommitInfo blame(std::string_view target) const override;

	/* Review */
	[[nodiscard]] std::vector<ProposalInfo> proposals() const override;
	/// The proposals closed without being merged, oldest first, at most mostClosedProposals: kept on disk with the
	/// history, each one's branch with it.
	[[nodiscard]] std::vector<ClosedProposalInfo> closedProposals() const override;
	[[nodiscard]] json proposalDiff(int proposal) const override;
	std::optional<std::string> accept(int proposal, const Approval& approval) override;
	bool reject(int proposal, std::string_view reason) override;
	std::optional<std::string> resolveLeftOut(int proposal, std::string_view path, bool theirs,
	                                          std::string_view reviewer) override;
	std::optional<std::string> preview(int proposal) override;
	void endPreview() override;
	[[nodiscard]] std::optional<int> previewing() const override { return previewing_; }
	/// @copydoc affresco::VersionControl::documentAt(std::string_view) const
	[[nodiscard]] std::optional<json> documentAt(std::string_view revision) const override;
	/// The document of a commit as it was written, where documentAt() gives what is judged of it.
	/// @param revision The commit's name.
	/// @return It, or std::nullopt if the commit isn't on main or can't be rebuilt.
	[[nodiscard]] std::optional<json> sourceAt(std::string_view revision) const;
	/// @copydoc affresco::VersionControl::previewCommit
	bool previewCommit(std::string_view revision) override;
	/// @copydoc affresco::VersionControl::previewedCommit
	[[nodiscard]] std::optional<std::string> previewedCommit() const override { return previewedCommit_; }
	[[nodiscard]] bool mayReview(std::string_view author) const override;
	/// Tells whether an author's undo that takes out or rebuilds later changes lands without a proposal: a
	/// declared reviewer's, or the person's where the screen declares no permissions (there everyone may review,
	/// but an agent's such undo is still the person's choice).
	/// @param author The undo's author.
	/// @return true if it lands as its rules allow.
	[[nodiscard]] bool mayTakeOut(std::string_view author) const;
	/// @copydoc affresco::VersionControl::setMode
	void setMode(Mode mode) override;
	/// Sets the mode until the program quits, without keeping it in the history: what a host's command line
	/// asks for. The history keeps the mode a reviewer last chose (setMode()), which the next start uses.
	/// @param mode The mode.
	void setModeForThisRun(Mode mode);
	[[nodiscard]] Mode mode() const override { return mode_; }
	[[nodiscard]] std::vector<Grant> grants() const override;
	bool revokeGrant(std::string_view rule) override;

	/* History */
	[[nodiscard]] std::vector<CommitInfo> log() const override;
	[[nodiscard]] json exportChanges(const json& from, std::string_view name) const override;
	/// What a version of the app is made of, to be shared as one package (VERSION_CONTROL.md, "Sharing a
	/// version: packages"): main's document now and the one its first commit holds, and nothing about who made it or
	/// what they keep (no commit id, author, time or message; never the live state).
	/// @return `{"base", "document", "delta", "state", "assets"}`: the first commit's document and main's now, the
	/// delta that turns the document back into the base (add, remove and replace), the `/state/<key>` keys the commits
	/// add that the base's `state` doesn't have (each with the value the last such operation gave; a key added and
	/// then removed isn't there), and the names of the assets the document lists and the base doesn't.
	[[nodiscard]] json versionParts() const;
	std::optional<std::string> importChanges(const json& changes) override;
	/// Tells whether a change set was already applied to this history: importChanges() keeps the id of each
	/// one it applies (the SHA-256 of its JSON), on disk too, so a host can apply a plugin once.
	/// @param changes The change set.
	/// @return true if it was.
	[[nodiscard]] bool hasImported(const json& changes) const;
	/// What the screen would be after importChanges(), without committing or changing anything: how a change
	/// set's proof is checked before it is applied.
	/// @param changes The change set.
	/// @return The document with the live state in "state", as the permission rules see it.
	/// @throws DocumentError If the change set is malformed, or a revision doesn't apply or is refused (named).
	[[nodiscard]] json tryChanges(const json& changes) const;
	/// Records a change set as applied without applying it (see hasImported()): a repaired change set, whose
	/// revision is already on main as the merged repair.
	/// @param changes The change set.
	void recordImported(const json& changes);

	/* Policy (VERSION_CONTROL.md, "Budgets" and "Data rules") */
	/// What the rules say about a revision, without applying it.
	struct Judgement {
		std::string decision; ///< "allow", "ask" or "deny" (also for a revision that can't apply).
		std::string reason;   ///< Why it asks or is denied: the rule, budget or data rule that matched.
	};
	/// Judges a revision as submit() would, on main's head, and changes nothing: what policy tests run.
	/// @param revision The revision, with its "author".
	/// @return The judgement.
	[[nodiscard]] Judgement judge(const json& revision) const;
	[[nodiscard]] std::optional<json> readable(std::string_view author) const override;
	/// Whether a data rule keeps anything from an author, so that readableOf() gives less than it is given.
	/// @param author The author.
	/// @return It.
	[[nodiscard]] bool limitsReads(std::string_view author) const;
	/// What an author may read of a part of the app: a document, `{"state": ...}`, `{"data": {"<collection>": ...}}`.
	/// @param view The part, its members named as a data rule's paths are.
	/// @param author The author.
	/// @return It, without what a data rule keeps from the author; as it is when none limits its reads.
	[[nodiscard]] json readableOf(json view, std::string_view author) const;
	/// diff() of the two versions as an author may read them.
	/// @param from A revision.
	/// @param to Another.
	/// @param author The author.
	/// @return JSON Patch, from what readableOf() gives of the one to what it gives of the other.
	/// @throws DocumentError If a revision isn't one.
	[[nodiscard]] json readableDiff(const json& from, const json& to, std::string_view author) const;
	/// Why an author may not write something the person's use of the app writes, with no revision to review: a deny
	/// rule or a data rule covers what it changes.
	/// @param author The author.
	/// @param before The part it changes, named as readableOf() takes it.
	/// @param after The same part after.
	/// @return The reason, "permission denied: ...", or std::nullopt.
	[[nodiscard]] std::optional<std::string> writeDenial(const std::string& author, const json& before,
	                                                     const json& after) const;
	/// Who plays which role ("role:<name>" in rules), for this run.
	/// @return The roles.
	[[nodiscard]] Roles& roles() noexcept { return roles_; }
	/// Who plays which role, for this run.
	/// @return The roles.
	[[nodiscard]] const Roles& roles() const noexcept { return roles_; }

	/* Several agents at once (VERSION_CONTROL.md, "Roles" and "Leases"; LeasesRepository.cpp) */
	/// The most peers kept at once; more join, but can't lease.
	static constexpr std::size_t maxPeers = 256;
	void join(const void* connection, std::string_view author) override;
	void leave(const void* connection) override;
	RevisionResult submitFrom(const void* connection, const json& revision) override;
	std::optional<std::string> lease(const void* connection, std::string_view holder, std::string_view target,
	                                 int seconds) override;
	bool release(const void* connection, std::string_view target) override;
	std::optional<std::string> endLease(std::string_view target, std::string_view by) override;
	std::optional<std::string> setRole(std::string_view author, std::string_view role, std::string_view by) override;
	[[nodiscard]] json coordination() const override;

private:
	/// What a proposal opened by proposeMerge() carries beyond its revision.
	struct Opening {
		json leftOut = json::array(); ///< The merge's conflicts (Proposal::leftOut).
		bool personOnly = false;      ///< Proposal::personOnly.
	};
	/// submit() and propose().
	/// @param revision The revision.
	/// @param alwaysReview true for propose(): open a proposal even where the rules allow the change.
	/// @param opening What a proposal it opens carries beyond the revision (proposeMerge()).
	/// @return What happened.
	RevisionResult submitRevision(const json& revision, bool alwaysReview, const Opening& opening);
	/// Checks a change set's envelope: its format, version and list of revisions.
	/// @param changes The change set.
	/// @throws DocumentError If it isn't one this version reads.
	static void checkChanges(const json& changes);
	/// A commit object. It keeps how its document differs from its first parent's, not the document: every
	/// snapshotInterval-th commit along first parents (and revision 0) also keeps the whole document, and any other is
	/// rebuilt from the nearest one (documentOf()), so the history grows with the changes, not with the document.
	struct Commit {
		/// @var author
		/// Who wrote it.
		/// @var committer
		/// Who applied it.
		/// @var message
		/// Why.
		std::string id;                               ///< SHA-256 of what it is (idOf()); not of the delta.
		std::vector<std::string> parents;             ///< main's commit first.
		std::string author, committer, message, time; ///< Who wrote it, who applied it, why, when.
		int number = 0;                               ///< Position on main, or after the base on a proposal branch.
		int proposal = 0;                             ///< The proposal a merge commit merged.
		std::string tree;                             ///< The SHA-256 of its document's JSON, which the id covers.
		json patch = json::array(); ///< As submitted (with "#id" paths): what rebases and change sets replay.
		json delta;                 ///< Its document from its first parent's (detail::delta()); null without a parent,
		                            ///< or when loaded from a history written before deltas (then it has a snapshot).
		std::shared_ptr<const json> snapshot; ///< Its whole document, if it keeps one (shared by equal documents).
		int sinceSnapshot = 0;                ///< Commits back to the nearest snapshot along first parents.
		/// What undoes its change to the live state: JSON Patch on "/state". Null if it changed none, or if it
		/// was read from disk (the live state starts again with every run, so only the document is reverted then).
		json stateUndo;
		/// The parts of the live state it changed, as it left them, with no value for a part it removed. They are
		/// `[{"path", "value"?}]`. A revert needs them as they are, as it needs the parts of the document.
		json stateAfter;
		json run; ///< The steps it runs once when it lands on main (the revision's "run"), or null; the id covers it.
		bool ownInput = false; ///< The person's own input made it (commitOwnInput()); the id covers it.
		/// A person's gesture made it (commitGesture()): a definition it rewrites keeps its earlier author's
		/// authority (programAuthors()). The id covers it; it only ever lowers authority, and only for the person's.
		bool gesture = false;
		/// What it undid, when it is an undo (undoRevision()): `{"of", "drop", "then"}`, or null. The id covers
		/// it when present. It describes, it never authorises: no rule reads it.
		json undo;
		/// Its deltas rebuilt the document its tree names once (rebuild()): the deltas and the snapshot they
		/// start from never change, so they give that document again.
		mutable bool rebuiltOnce = false;
	};

	/// An open proposal: a branch from `base` to `head`.
	struct Proposal {
		/// @var author
		/// Who opened it.
		/// @var message
		/// Its title.
		/// @var base
		/// main's commit it is built on.
		/// @var touches
		/// What it changes (ProposalInfo::touches).
		int id = 0;                                 ///< Unique for the repository's lifetime.
		std::string author, message, time;          ///< Who opened it, its title, when.
		std::string base, head;                     ///< main's commit it is built on, and its newest commit.
		std::size_t commits = 0;                    ///< Commits on the branch.
		json patch = json::array();                 ///< Every commit's operations, in order: what accept replays.
		std::vector<std::string> touches, remember; ///< See ProposalInfo.
		std::string reason;                         ///< Why it waits.
		json conflicts = json::array();     ///< Where it conflicts with main (detail::merge()); see ProposalInfo.
		std::vector<std::string> approvals; ///< The reviewers who approved it so far, each once.
		/// Heads it had before rebases that replayed its commits unchanged: an approval of one of them still
		/// holds.
		std::vector<std::string> reviewedHeads;
		std::vector<std::string> behaviour; ///< What it changes in behaviour (DocumentRules::behaviourLines()).
		json impact;                        ///< The layers it touches (DocumentRules::impact()).
		std::string policy;                 ///< What the review policy asks of it, for reviewers.
		json run = json::array();           ///< Its commits' "run" steps, in order: what the merge commit runs.
		json assets = json::array();        ///< The assets it brings, changes or removes (ProposalInfo::assets).
		std::vector<std::string> person;    ///< Why only the person may accept it (personNeeds()); empty if not.
		/// The parts of a merge that conflicted and were left out (proposeMerge()), in the conflicts' shape.
		/// Kept as recorded when the proposal rebases: unlike conflicts, they never block it.
		json leftOut = json::array();
		bool personOnly = false; ///< Opened for only the person to accept (MergeRequest::personOnly).
		json undo; ///< Its commit's undo mark (Commit::undo), when it is an undo waiting for review; else null.
		json parts = json::array(); ///< Its authors' parts, if it has several (ProposalInfo::parts).
	};

	/// Asset bytes a revision brings, kept in blobs_ only while it is checked: unless keep() is called, they
	/// go again when this goes (a refused revision leaves nothing behind).
	class StagedBlobs {
	public:
		/// Stages into a repository's blobs.
		/// @param blobs The repository's blobs.
		explicit StagedBlobs(std::unordered_map<std::string, std::shared_ptr<const std::string>>& blobs)
		    : blobs_(blobs) {}
		StagedBlobs(const StagedBlobs&) = delete;
		StagedBlobs& operator=(const StagedBlobs&) = delete;
		/// Takes back what wasn't kept.
		~StagedBlobs() {
			for(const std::string& id : added_) blobs_.erase(id);
		}
		/// Adds bytes, unless the repository has them already.
		/// @param id Their SHA-256.
		/// @param bytes The bytes.
		void add(const std::string& id, std::shared_ptr<const std::string> bytes) {
			if(blobs_.emplace(id, std::move(bytes)).second) added_.push_back(id);
		}
		/// Keeps them: the revision landed or became a proposal.
		void keep() noexcept { added_.clear(); }

	private:
		std::unordered_map<std::string, std::shared_ptr<const std::string>>& blobs_; ///< The repository's blobs.
		std::vector<std::string> added_;                                             ///< What this added, by SHA-256.
	};

	/// An attachment waiting for a revision to name it.
	struct PendingAttachment {
		AttachmentInfo info;                      ///< What agents see.
		std::string sha256;                       ///< Its bytes' SHA-256.
		std::shared_ptr<const std::string> bytes; ///< Its bytes.
	};

	/// A revision applied to a copy, not yet committed.
	struct Prepared {
		/// @var before
		/// What rules see before it (detail::view): the document, with the live state at "/state".
		/// @var document
		/// The new document.
		/// @var sourceBefore
		/// For a program: its source as versioned, before; else null.
		json before, after;                    ///< As rules see them (detail::view): the live state at "/state".
		json document, state;                  ///< The new document and live state.
		json sourceBefore, sourceAfter;        ///< For a program: as versioned, before and after; else null.
		json patch = json::array();            ///< Its operations as plain JSON Patch ("set" became replace or add).
		std::vector<std::string> touches;      ///< What its operations touch (detail::area), each once.
		json built;                            ///< For a program: what the new document builds; else null.
		std::vector<std::string> programState; ///< Places of the live state the program's change set or took out.
		/// The document's top-level sections its operations changed, each once, in the order first changed;
		/// never "state" (the live state is apart from the document). std::nullopt if one changed the whole document,
		/// or when prepare() didn't make it.
		std::optional<std::vector<std::string>> sections;
		/// The document is the one prepare() started from, unchanged, so `document` was left null and `built`
		/// too (PrepareOptions::keepUnchanged).
		bool documentKept = false;
	};

	/// What prepare() fills in beyond what every caller reads.
	struct PrepareOptions {
		bool sources = false; ///< Fill in Prepared::sourceBefore and sourceAfter (for a program).
		/// Leave Prepared::document (and built) null when the operations changed only the live state, instead of
		/// a copy of the document prepare() started from (Prepared::documentKept): for callers that land it on main.
		bool keepUnchanged = false;
		/// How many of the first operations put back what an earlier document held (an undo's): the nodes they
		/// add are as they were, so none gets an id (DocumentRules::nameNodes), nor a replaced node's.
		std::size_t restoring = 0;
	};

	/// What the permission rules say about a change.
	struct Verdict {
		/// What to do with a change.
		enum class Kind { Allow, Ask, Deny } kind; ///< Apply it, propose it or refuse it.
		std::string reason;                        ///< For Ask and Deny.
		bool askedByRule = false;                  ///< An "ask" rule matched: "don't ask again" can't cover it.
	};

	/// main's newest commit.
	[[nodiscard]] const Commit& mainHead() const { return objects_.at(main_.back()); }
	/// Whether something else than main's head is shown: a proposal's preview or a commit's (main's head's
	/// document, state and tree are then kept aside).
	[[nodiscard]] bool showsPreview() const noexcept { return previewing_ || previewedCommit_; }
	/// main's head's document (the preview has its own).
	[[nodiscard]] const json& mainDocument() const { return showsPreview() ? committedDocument_ : document_; }
	/// The live state as committed (the preview has its own).
	[[nodiscard]] const json& committedState() const { return showsPreview() ? committedState_ : state_; }
	/// main's head's document as rules read it: what a program builds in it (the preview has its own).
	/// @return The document.
	[[nodiscard]] const json& rulesDocument() const {
		if(showsPreview()) return committedBuilt_.is_null() ? committedDocument_ : committedBuilt_;
		return document();
	}
	/// A document as rules read it: what its program builds.
	/// @param source The document as versioned.
	/// @param storage Holds the tree when there is one.
	/// @return The tree, or @p source if it builds nothing.
	/// @throws DocumentError If it can't be built, naming the definition.
	const json& judged(const json& source, json& storage) const;
	/// An operation as history keeps it: a keyword edit inside a definition becomes a replace of its text.
	/// @param operation The operation, as written.
	/// @param view The document as it is before the operation, with the live state as its "state".
	/// @param storage Holds the new operation when there is one.
	/// @return The new operation, or @p operation if it is as it should be.
	/// @throws DocumentError If it can't be done.
	const json& rewriteProgramEdit(const json& operation, const json& view, json& storage) const;
	/// What a document builds, as judged() gives it, taking main's head's from what is kept (built_, or
	/// committedBuilt_ during a preview) instead of building it again.
	/// @param document The document as versioned.
	/// @param storage Holds the tree when one is built.
	/// @return The tree, or @p document if it builds nothing.
	/// @throws DocumentError If it can't be built, naming the definition.
	const json& treeOf(const json& document, json& storage) const;
	/// Makes a revision on a program be judged by what it builds, before and after, and carries a change of a
	/// definition's initial state over to the live state. Nothing happens for a document that holds no program.
	/// @param result The revision so far: `before` (the source as rules see it), `state` after its operations,
	/// `sections`, `documentKept`; gets `before` as built, `built`, `programState` and, if asked, the sources.
	/// @param document The document before it.
	/// @param newDocument The document after it.
	/// @param after The view after it, which gets what the program builds.
	/// @param sources Whether to fill in result.sourceBefore (result.sourceAfter is the caller's).
	/// @return What the new document builds, or nullptr if it holds no program or builds nothing.
	/// @throws DocumentError If the source doesn't build, or the state wouldn't stay an object.
	const json* judgeProgram(Prepared& result, const json& document, const json& newDocument, json& after,
	                         bool sources) const;
	/// Applies a patch's operations one at a time (prepare()'s first part).
	/// @param patch The JSON Patch.
	/// @param result Gets the normalised patch and what it touches.
	/// @param after The view, changed in place.
	/// @param budget The revision's budget.
	/// @param places Gets each applied operation as {"op", "path", "from"?}, its paths resolved.
	/// @param restoring How many of the first operations put back what an earlier document held: they name no node.
	/// @throws DocumentError If an operation can't apply.
	void applyPatch(const json& patch, Prepared& result, json& after, detail::RevisionBudget& budget, json& places,
	                std::size_t restoring) const;
	/// Checks the document after a patch and fills in the rest of the result (prepare()'s second part).
	/// @param result The revision so far.
	/// @param document The document prepare() started from.
	/// @param after The view after the operations; moved into result.after.
	/// @param places The operations applied (applyPatch()).
	/// @param options What to fill in.
	/// @throws DocumentError If the result isn't valid.
	void finishPrepared(Prepared& result, const json& document, json& after, const json& places,
	                    const PrepareOptions& options) const;
	/// The document rules on a change: checkOwnChange() for the person's own, checkChangeWith() for any other.
	/// @param before The view before it.
	/// @param after The view after it.
	/// @param change What the applied patch touched.
	void judgeChange(const json& before, const json& after, const DocumentChange& change) const;
	/// Works out built_ again, from document_.
	/// @throws DocumentError If it can't be built.
	void refreshBuilt();
	/// A commit's document: main's head's as it is, any other rebuilt from the nearest snapshot.
	/// @param commit The commit.
	/// @return The document.
	/// @throws HistoryError If a delta read from disk doesn't rebuild the document its id names.
	[[nodiscard]] json documentOf(const Commit& commit) const;
	/// A commit's document, as documentOf() gives it, without a copy where the repository keeps it whole.
	/// @param commit The commit.
	/// @param storage Holds the document when it has to be rebuilt.
	/// @return main's head's document, the commit's snapshot, or storage.
	/// @throws HistoryError If a delta read from disk doesn't rebuild the document its id names.
	[[nodiscard]] const json& documentAt(const Commit& commit, json& storage) const;
	/// Rebuilds a commit's document from the nearest snapshot along first parents, and checks it against the
	/// commit's tree.
	/// @param objects The commits, by id.
	/// @param commit The commit.
	/// @return The document.
	/// @throws HistoryError If the deltas don't rebuild the document the commit names (a damaged history).
	[[nodiscard]] static json rebuild(const std::unordered_map<std::string, Commit>& objects, const Commit& commit);
	/// How a commit's document differs from its first parent's.
	/// @param commit A commit with a parent.
	/// @return Its delta (worked out from the documents for a commit loaded from a history without deltas).
	[[nodiscard]] json deltaOf(const Commit& commit) const;
	/// How a commit's document differs from its first parent's, as deltaOf() gives it, without a copy of the
	/// delta the commit keeps.
	/// @param commit A commit with a parent.
	/// @param storage Holds the delta when it has to be worked out (a history without deltas).
	/// @return The commit's delta, or storage.
	[[nodiscard]] const json& deltaAt(const Commit& commit, json& storage) const;
	/// Records how a commit changed the live state, so that a revert can undo it (Commit::stateUndo), when its
	/// patch reaches the live state.
	/// @param commit The commit, about to be stored.
	/// @param before The live state before it.
	/// @param after The live state after it.
	static void recordStateChange(Commit& commit, const json& before, const json& after);
	/* Undo that keeps what came later (RepositoryUndo.cpp) */

	/// What working out an undo gives: the plan, and what the revision needs.
	struct UndoWork;
	/// The undo undoRevision() last worked out, and what it was worked out from, so that checkUndo() needn't
	/// work the same one out again when the revision lands (sameUndo()).
	struct WorkedUndo {
		std::string head;     ///< main's head it was worked out on.
		std::string of;       ///< The commit it undoes.
		json dropped;         ///< The paths it drops, as its mark lists them.
		std::size_t then = 0; ///< How many operations at the end of the patch are "then".
		json patch;           ///< The patch.
		json state;           ///< The live state it read, when the commit changed the live state; else null.
	};
	/// Works out an undo: the plan, and the patch when it can be done (VERSION_CONTROL.md, "Undo that keeps
	/// what came later"). Changes nothing.
	/// @param revision The commit to undo.
	/// @param author Who would undo it.
	/// @param options The choices.
	/// @param judged true to judge it as undoPlan() does (the format's rules, the deny rules, the open proposals);
	/// false for undoRevision() and checkUndo(), whose revision the call that lands it judges.
	/// @return The work.
	/// @throws DocumentError If there is no such commit.
	[[nodiscard]] UndoWork workOutUndo(const json& revision, std::string_view author, const UndoOptions& options,
	                                   bool judged) const;
	/// The newest commit after one on main that changed a path, or what holds it, or something inside it.
	/// @param pointer The path (a JSON Pointer).
	/// @param target The commit on main to stop at.
	/// @return Its number, or 0 if none did.
	[[nodiscard]] int newestChange(const std::string& pointer, const Commit& target) const;
	/// Sorts the merge's conflicts into the plan's: gone, or one to choose for.
	/// @param work The work so far.
	/// @param conflicts The merge's conflicts.
	static void sortConflicts(UndoWork& work, const json& conflicts);
	/// Finds the later commits that changed each conflict, walking main back from its head to the commit
	/// undone once (at most maxUndoWalk commits, at most maxUndoListed conflicts), and fills the plan's "later",
	/// "untouched" and each conflict's "commits".
	/// @param work The work so far.
	void traceLater(UndoWork& work) const;
	/// Fills the plan's "later" from the later commits traceLater() found (at most maxUndoListed).
	/// @param work The work so far.
	void listLater(UndoWork& work) const;
	/// Sets each conflict's choice from the options, and the plan's outcome.
	/// @param work The work so far.
	/// @param options The choices.
	static void chooseConflicts(UndoWork& work, const UndoOptions& options);
	/// Adds the undo of the commit's change to the live state, when every part it changed is as it left them
	/// (else they are all kept), to the patch, and lists them in the plan.
	/// @param work The work so far.
	void undoState(UndoWork& work) const;
	/// Judges the undo as undoPlan() does: the format's rules and the deny rules for the author; fills the
	/// plan's changes, impact, warnings and open proposals it would make conflict.
	/// @param work The work, its outcome "clean" or "ready".
	/// @param author Who would undo it.
	void judgeUndo(UndoWork& work, std::string_view author) const;
	/// The commit numbers later commits changed a conflict in, for messages.
	/// @param work The work.
	/// @param path The conflict's path.
	/// @return Its numbers, oldest first (empty if it wasn't traced).
	[[nodiscard]] static std::vector<int> laterNumbers(const UndoWork& work, const std::string& path);
	/// The error of an undo with conflicts nobody chose for: up to 4 of them, with the later revisions.
	/// @param work The work, its outcome "choose".
	/// @param undone The commit undone, described.
	/// @return The error's text.
	[[nodiscard]] static std::string openConflicts(const UndoWork& work, const std::string& undone);
	/// The undo's message: the person's, or `Revert "<message>"` and the later revisions it drops.
	/// @param work The work.
	/// @param options The choices.
	/// @return The message.
	[[nodiscard]] static std::string undoMessage(const UndoWork& work, const UndoOptions& options);
	/// Checks a revision that carries an undo mark: only the keys undoRevision() writes, and a patch that is the
	/// undo of the commit it names as main is now, with the dropped paths it names, then its "then" operations.
	/// @param revision The revision, an object with "undo".
	/// @param author Its author.
	/// @throws DocumentError `revision.undo: ...` if not.
	void checkUndo(const json& revision, const std::string& author) const;
	/// Tells whether checkUndo() may take the undo undoRevision() last worked out for the one it checks: the
	/// same main head, commit undone, dropped paths, "then" count and patch, and the same live state where the commit
	/// changed it. The full work would then give that patch again, from the same inputs.
	/// @param remembered The undo last worked out.
	/// @param mark The revision's undo mark, checked.
	/// @param patch The revision's patch.
	/// @return true if it may.
	[[nodiscard]] bool sameUndo(const WorkedUndo& remembered, const json& mark, const json& patch) const;
	/// Checks the shape of an undo mark: `{"of": <64 hex digits>, "drop": [paths], "then": <whole number>}`.
	/// @param mark The mark.
	/// @param where Where it is, for the error.
	/// @throws DocumentError If it isn't one.
	static void checkUndoMark(const json& mark, const std::string& where);
	/// Tells whether an undo mark takes out what later changes built, or rebuilds one: then an author who may
	/// not take it out (mayTakeOut()) only proposes it, and it is never remembered.
	/// @param mark The mark, or null.
	/// @return true if so.
	[[nodiscard]] static bool undoNeedsReview(const json& mark);
	/// Describes an undo waiting for review: never remembered, and its reason says what it takes out
	/// (undoNeedsReview()). Changes nothing for any other proposal.
	/// @param proposal The proposal, its undo mark set.
	static void describeUndoProposal(Proposal& proposal);
	/// Operations as lines for a reviewer, as proposals show them.
	/// @param patch The operations.
	/// @return One line each.
	[[nodiscard]] static std::vector<std::string> changeLines(const json& patch);
	/// Most conflicts and later commits an undo's plan lists; the rest are counted.
	static constexpr std::size_t maxUndoListed = 64;
	/// Most commits an undo's plan walks back through to find who built on what it undoes.
	static constexpr std::size_t maxUndoWalk = 65536;
	/// Describes a commit.
	/// @param commit The commit.
	/// @return Its public description.
	[[nodiscard]] static CommitInfo info(const Commit& commit);
	/// Names a commit for messages.
	/// @param commit The commit.
	/// @return e.g. "revision 3 (a3f9c21)".
	[[nodiscard]] static std::string describe(const Commit& commit);

	/// Finds a commit by revision number, id prefix, "main", "HEAD", "proposal/<id>", with "~n".
	/// @param revision The name.
	/// @return The commit.
	/// @throws DocumentError If there is none or the prefix is ambiguous.
	[[nodiscard]] const Commit& find(const json& revision) const;
	/// The live state as it was when a commit of main landed, as far as this run knows: the state given, with what
	/// each later commit did to it undone, newest first (Commit::stateUndo). A later commit read from disk changed
	/// none in this run; a later commit whose undo no longer applies (the state moved on since) is left as it is.
	/// @param commit A commit on main.
	/// @param today The live state now (committedState()).
	/// @return The state.
	[[nodiscard]] json stateAt(const Commit& commit, const json& today) const;
	/// Finds a commit on main by name, for the history film (previewCommit(), documentAt()).
	/// @param revision An id or a unique prefix of one, "HEAD", "main" or "HEAD~n".
	/// @return The commit, or nullptr if there is none on main by that name.
	[[nodiscard]] const Commit* findOnMain(std::string_view revision) const;
	/// Finds a commit by name, without "~n" (see find()).
	/// @param name "HEAD", "main", "proposal/<id>", or a commit's id or the start of one.
	/// @return The commit.
	/// @throws DocumentError If there is none or the start of an id is ambiguous.
	[[nodiscard]] const Commit& named(const std::string& name) const;
	/// blame() for a path of the live state: the last commit on main whose patch reached it.
	/// @param pointer "/state" or a path inside it.
	/// @return The commit, or revision 0 if none did.
	[[nodiscard]] CommitInfo blameState(const std::string& pointer) const;
	/// Finds an open proposal.
	/// @param id Its id.
	/// @return It, or nullptr.
	[[nodiscard]] Proposal* findProposal(int id);
	/// Finds an open proposal.
	/// @param id Its id.
	/// @return It, or nullptr.
	[[nodiscard]] const Proposal* findProposal(int id) const;
	/// Gives the first writer of a definition's text back the entries the person is credited with: a restore or
	/// a revert by the person brings back what someone else wrote, which doesn't become theirs.
	/// @param program The program main's head runs (lisp::effectiveProgram()).
	/// @param credited The authors: `{file: {name: author}}`.
	void keepFirstWriters(const json& program, json& credited) const;
	/// Who wrote a definition as main stood before one of its commits: the newest earlier commit that changed it,
	/// passing over the person's gestures (Commit::gesture), or the screen file.
	/// @param number The commit's position on main.
	/// @param file The definition's file.
	/// @param name The definition's name.
	/// @return The author.
	[[nodiscard]] std::string writerBefore(std::size_t number, const std::string& file, const std::string& name) const;
	/// Credits the author of the proposal shown with every definition it changes.
	/// @param credited The authors: `{file: {name: author}}`.
	void creditPreviewed(json& credited) const;
	/// Credits a feature's entries that the app's file or the person is credited with to the feature
	/// (`feature:<name>`), except what the app's own file shipped of a feature that was never installed
	/// (installedFeatures()), which stays the file's.
	/// @param credited The authors: `{file: {name: author}}`.
	void creditFeatures(json& credited) const;
	/// The features installed at any time on main: a record that held an origin key (holdsFeatureOrigin()) in
	/// the screen file, on main's head or in the proposal shown, or a commit that wrote or removed one.
	/// @return Their names.
	[[nodiscard]] std::set<std::string> installedFeatures() const;
	/// What programAuthors() reads, named: main's head's id, and the proposal or the past commit shown.
	/// @return The key its answer is kept under.
	[[nodiscard]] std::string historyKey() const;
	/// Hashes a commit and stores it with its delta, and a snapshot if one is due (storing the same content
	/// twice gives the same commit).
	/// @param commit The commit, without its id, tree, delta or snapshot.
	/// @param document Its document.
	/// @param parentDocument Its first parent's document, or nullptr for revision 0.
	/// @return The stored commit.
	const Commit& store(Commit commit, const json& document, const json* parentDocument);
	/// store(), for a commit that lands on main from its head (document_): when it says which sections changed,
	/// only those are written out, hashed and diffed (detail::TreeHash), and none for a change of the live state only.
	/// The tree, id, delta and snapshot are store()'s, byte for byte (verify mode works them out in full too).
	/// @param commit The commit, its first parent main's head.
	/// @param document Its document.
	/// @param sections Its top-level sections that may differ from main's head's, or nullptr if any may.
	/// @return The stored commit.
	const Commit& storeOnMain(Commit commit, const json& document, const std::vector<std::string>* sections);
	/// store()'s second part: the id, then the delta and snapshot of a commit not stored before.
	/// @param commit The commit, with its tree.
	/// @param document Its document.
	/// @param parentDocument Its first parent's document, or nullptr for revision 0.
	/// @param sections The top-level sections that may differ from the parent's, or nullptr if any may.
	/// @return The stored commit.
	const Commit& keep(Commit commit, const json& document, const json* parentDocument,
	                   const std::vector<std::string>* sections);
	/// Puts a commit on main and makes it the working copy. Ends any preview.
	/// @param commit The commit; main's head becomes its first parent.
	/// @param document The document after it.
	/// @param state The live state after it.
	/// @return The stored commit.
	/// @throws DocumentError If the observer refuses it; then nothing changed.
	const Commit& land(Commit commit, json document, json state);
	/// Puts a revision's commit on main, as land() does, and tells the observer what it changed: the places
	/// its checked patch names (for a program, those of what it builds), or only the state's when the document is
	/// the same. The document and the tree of before live until the observer returns.
	/// @param commit The commit; main's head becomes its first parent.
	/// @param next The revision, as prepare() made it from main's head (moved from).
	/// @param described Whether @p next and the commit's patch say what changed; otherwise the observer hears
	/// everything (a merge), as land() makes it; an import's revisions say everything too.
	/// @return The stored commit.
	/// @throws DocumentError If the observer refuses it; then nothing changed, and the observer heard everything.
	const Commit& landRevision(Commit commit, Prepared& next, bool described = true);
	/// Tells the observer of a revision landRevision() made live: what it changed, and the document or tree of
	/// before, which live until it returns.
	/// @param change What changed; a program's places of the document are filled in from what it builds.
	/// @param next The revision (its tree is moved from).
	/// @param described Whether @p next says what changed; otherwise the tree is built again here.
	/// @param oldDocument The document of before, or nullptr if the revision changed only the live state.
	/// @param oldBuilt The tree of before, or null.
	/// @throws DocumentError If the observer refuses it.
	void announceLanded(DocumentChange& change, Prepared& next, bool described, const json* oldDocument,
	                    const json& oldBuilt);
	/// What a revision changes, from its patch: the places of the live state it names, and the places of the
	/// document (for a program, filled in by landRevision()). An undo (revertRevision()) and a restore
	/// (restoreRevision(), by the message it writes) change everything: they may take back the live state too.
	/// @param commit The commit, its patch as history keeps it (paths resolved).
	/// @param next The revision.
	/// @return The change.
	[[nodiscard]] static DocumentChange changeOf(const Commit& commit, const Prepared& next);
	/// What a patch changes: the places of the live state and of the document its operations name (a move's
	/// source too; a copy's stays), and the sections; plus the places of the live state a program's change set.
	/// @param patch The operations.
	/// @param programState Places of the live state the program's change set or took out.
	/// @return The change; everything if an operation names the whole document.
	[[nodiscard]] static DocumentChange changeFrom(const json& patch, const std::vector<std::string>& programState);
	/// Tells the observer about a new version, its tree already in built_.
	/// @param change What changed.
	/// @throws DocumentError If the observer refuses it.
	void documentChangedWith(const DocumentChange& change);

	/// Resolves a "#id/rest" path to the node's JSON Pointer followed by "/rest".
	/// @param view The document as it is when the operation runs.
	/// @param path A JSON Pointer or an "#id" path.
	/// @param where Its place in the revision, for errors.
	/// @return A JSON Pointer.
	/// @throws DocumentError If no node has that id.
	[[nodiscard]] std::string resolvePath(const json& view, const std::string& path, const std::string& where) const;
	/// The format's hint for a path that finds nothing, for an error.
	/// @param view The document the path was read in.
	/// @param path The path as written.
	/// @return " (<hint>)", or "" if there is none.
	[[nodiscard]] std::string hintFor(const json& view, const std::string& path) const;
	/// Makes an operation, its paths resolved, ready to apply and to store: "set" becomes "replace" or "add",
	/// and the nodes it adds get ids (DocumentRules::nameNodes), unless it puts back what was there.
	/// @param op The operation, changed in place.
	/// @param written The operation as the revision wrote it.
	/// @param view The document as it is when the operation runs.
	/// @param names Whether the nodes it adds get ids: false for an undo's, which puts nodes back as they were.
	/// @return The operation to store in the commit: as written, with its kind and its value as applied.
	[[nodiscard]] json normalise(json& op, const json& written, const json& view, bool names) const;
	/// Applies one operation to a view.
	/// @param view The document, changed in place.
	/// @param op The operation, its paths resolved.
	/// @param written The operation as the revision wrote it, for the error.
	/// @param where Its place in the revision.
	/// @throws DocumentError If it doesn't apply: names the operation, the path and a hint.
	void apply(json& view, json op, const json& written, const std::string& where) const;
	/// Names the first of an operation's paths that finds nothing, with the format's hint, for an error.
	/// @param view The document the operation failed on.
	/// @param paths The operation's "from" and "path", each as [written, resolved] (nulls where it has none).
	/// @return " at <path> (<hint>)", or "" if each path finds something.
	[[nodiscard]] std::string pathsHint(const json& view, const json& paths) const;
	/// Checks a revision's "parent" against main's head.
	/// @param revision The revision.
	/// @throws DocumentError If the screen has moved on (a conflict).
	void checkParent(const json& revision) const;
	/// Resolves the "#id" paths of one operation to JSON Pointers, and notes the areas it touches.
	/// @param op The operation; its "path" and "from" are replaced.
	/// @param kind Its "op".
	/// @param view The document as rules see it, before the operation.
	/// @param where Its place, for errors.
	/// @param touches The areas the patch touches so far; gets this operation's new ones.
	/// @throws DocumentError If a path isn't text, or names no node.
	void resolvePaths(json& op, const std::string& kind, const json& view, const std::string& where,
	                  std::vector<std::string>& touches) const;
	/// Applies a patch to a copy, one operation at a time, and checks the format's rules. Changes nothing.
	/// @param patch The JSON Patch.
	/// @param document The document to start from.
	/// @param state The live state to start from.
	/// @param options What to fill in beyond what every caller reads.
	/// @return The views and the new document and state.
	/// @throws DocumentError If it can't apply or the result isn't valid.
	[[nodiscard]] Prepared prepare(const json& patch, const json& document, const json& state,
	                               const PrepareOptions& options) const;
	/// prepare() with the default PrepareOptions. @param patch The JSON Patch. @param document The document to
	/// start from. @param state The live state to start from. @return The views and the new document and state.
	/// @throws DocumentError If it can't apply or the result isn't valid.
	[[nodiscard]] Prepared prepare(const json& patch, const json& document, const json& state) const;
	/// Judges a change by the permission rules: deny, then ask, then allow and grants, then the mode.
	/// @param before The view before.
	/// @param after The view after.
	/// @param author Who makes it.
	/// @param reviewed false for changes that are never reviewed (the app's own, merges): only deny rules apply.
	/// @param run Its "run" steps, or null: with them, or with assets (personNeeds()), only the person accepts it.
	/// @return The verdict.
	[[nodiscard]] Verdict evaluate(const json& before, const json& after, const std::string& author, bool reviewed,
	                               const json& run = json()) const;
	/// Refuses a patch that names a path its author may not read (a "test" or "copy" would tell its value).
	/// @param patch The operations, as submitted.
	/// @param author Who sends it.
	/// @throws DocumentError If it names one.
	void checkReadable(const json& patch, const std::string& author) const;
	/// A connected peer (join()).
	struct Peer {
		const void* connection = nullptr; ///< Its connection.
		int id = 0;                       ///< Its number, which its leases name.
		std::string author;               ///< The author it last wrote as.
	};
	/// The peer on a connection.
	/// @param connection The connection.
	/// @return It, or nullptr.
	[[nodiscard]] const Peer* peerOn(const void* connection) const;
	/// Whether a change touches a lease someone else holds: by another connection than the one submitting, or
	/// with none submitting (a merge, a policy test), by another holder than the author.
	/// @param before The view before.
	/// @param after The view after.
	/// @param author The author.
	/// @return Why it is refused, naming the holder, or std::nullopt.
	[[nodiscard]] std::optional<std::string> leaseDenial(const json& before, const json& after,
	                                                     const std::string& author) const;
	/// Whether an author's rules let it change a part at all, so it may lease it.
	/// @param target "#id" or a JSON Pointer.
	/// @param author The author.
	/// @return Why not, or std::nullopt.
	[[nodiscard]] std::optional<std::string> leaseBeyondRules(std::string_view target, const std::string& author);
	/// A proposal's commits, oldest first, copied.
	/// @param proposal The proposal.
	/// @return Its branch's commits.
	[[nodiscard]] std::vector<Commit> branchOf(const Proposal& proposal) const;
	/// Keeps a proposal that closed without being merged (closedProposals()), its texts cut to their bounds; past
	/// mostClosedProposals the oldest goes, and with it its branch's commits that nothing else reaches.
	/// @param proposal The proposal, no longer open.
	/// @param outcome "rejected" or "failed".
	/// @param reason Why.
	void keepClosed(const Proposal& proposal, std::string_view outcome, std::string_view reason);
	/// Forgets the commits of a closed proposal's branch that no other branch, open or closed, nor main reaches.
	/// @param closed The closed proposal, no longer kept.
	void dropBranch(const ClosedProposalInfo& closed);
	/// Builds a proposal's branch on main's head from commits, and describes it again: its patch, what it
	/// touches, why it waits and what its review needs. Keeps its approvals; clears its conflicts.
	/// @param proposal The proposal.
	/// @param commits The commits, oldest first; their parents and numbers are set here.
	/// @return The document its new head has.
	/// @throws DocumentError If the commits don't apply, or a deny rule refuses them.
	json replay(Proposal& proposal, std::vector<Commit> commits);
	/// Builds a proposal's branch again on main's head, with one more commit, and describes it.
	/// @param proposal The proposal.
	/// @param revision The new commit's revision (its message and "run").
	/// @param author Who adds it: the proposal's author, unless the document rules let others (severalAuthors()).
	/// @param changes Its operations, as changesOf() gave them.
	/// @throws DocumentError If its commits no longer apply, or a deny rule refuses them.
	void extend(Proposal& proposal, const json& revision, const std::string& author, json changes);
	/// Judges each commit of a branch under its own author's rules, on the document as it was before it
	/// (RepositoryParts.cpp).
	/// @param commits The branch's commits, oldest first.
	/// @return Proposal::parts.
	/// @throws DocumentError If one doesn't apply to main, or a deny rule refuses it.
	[[nodiscard]] json partsOf(const std::vector<Commit>& commits) const;
	/// Works out a loaded proposal's parts (Proposal::parts), which the history doesn't keep.
	/// @param proposal The proposal.
	void describeParts(Proposal& proposal) const;
	/// Whether several authors wrote a branch. @param commits Its commits. @return true if so.
	[[nodiscard]] static bool shared(const std::vector<Commit>& commits);
	/// Why somebody may not accept a proposal because of who wrote it. @param proposal The proposal.
	/// @param reviewer Who. @return The reason, or std::nullopt.
	[[nodiscard]] std::optional<std::string> checkOthers(const Proposal& proposal, const std::string& reviewer) const;
	/// Why a reviewer may not accept a proposal of several authors: they wrote a part that asks for review, or every
	/// part; or main moved since the parts were judged.
	/// @param proposal The proposal.
	/// @param reviewer The reviewer.
	/// @return The reason, or std::nullopt.
	[[nodiscard]] std::optional<std::string> checkParts(const Proposal& proposal, const std::string& reviewer) const;
	/// How many reviewers approved, those the document rules count as one counted once.
	/// @param approvals The reviewers.
	/// @return The count.
	[[nodiscard]] std::size_t countedApprovals(const std::vector<std::string>& approvals) const;
	/// The "don't ask again" rules a proposal offers: one per part it touches, for its author's channel, unless
	/// an "ask" rule matched or a part is broader than one node or area.
	/// @param author The proposal's author.
	/// @param touches What it touches (detail::area).
	/// @param askedByRule Whether an "ask" rule matched it.
	/// @return The rules, e.g. "agent(#board)"; empty if it can't be remembered.
	[[nodiscard]] static std::vector<std::string>
	rememberedRules(const std::string& author, const std::vector<std::string>& touches, bool askedByRule);
	/// Pushes a revision onto its author's open proposal ("proposal" in the revision).
	/// @param revision The revision.
	/// @param author Its author.
	/// @param changes Its operations, as changesOf() gave them.
	/// @return What happened.
	/// @throws DocumentError If there is no such proposal, it isn't the author's, or the result is refused.
	RevisionResult push(const json& revision, const std::string& author, const json& changes);
	/* Review at scale (RepositoryReview.cpp) */

	/// Rebases the open proposals that main left behind (VERSION_CONTROL.md, "Rebasing"); one that conflicts
	/// keeps its branch and gets its conflicts.
	/// @return true if any proposal changed.
	bool rebaseProposals();
	/// Rebases one proposal onto main's head through a three-way merge (detail::merge()).
	/// @param proposal The proposal.
	/// @return true if it changed.
	bool rebase(Proposal& proposal);
	/// Replaces a proposal's branch with one commit that turns main's head into a merged document, plus its
	/// operations on the live state. Its approvals are dismissed: what it does is no longer what was reviewed.
	/// @param proposal The proposal.
	/// @param merged The merged document.
	/// @throws DocumentError If the commit doesn't apply, or a rule refuses it.
	void squash(Proposal& proposal, const json& merged);
	/// The operations that turn main's head into a merged document: keys in the merged order (detail::delta()),
	/// and none in the live state, which a merge never changes.
	/// @param merged The merged document.
	/// @return The operations.
	/// @throws DocumentError If there are more than a proposal may hold.
	[[nodiscard]] json patchToward(const json& merged) const;
	/// Checks an approval before it counts: never the author's own, pinned to the head reviewed (or one the
	/// proposal rebased from unchanged), and a "don't ask again" that can be granted for as long as it asks.
	/// @param proposal The proposal.
	/// @param approval The approval.
	/// @return Why it is refused, or std::nullopt.
	[[nodiscard]] std::optional<std::string> checkApproval(const Proposal& proposal, const Approval& approval) const;
	/// Records an approval and tells what the review policy still needs before the proposal merges.
	/// @param proposal The proposal.
	/// @param reviewer Who approves.
	/// @return What is missing ("1 more approval"), or "" if it may merge (also when it no longer applies: accept()
	/// then closes it with the reason).
	[[nodiscard]] std::string approve(Proposal& proposal, const std::string& reviewer);
	/// What the review policy asks of a change, and what is still missing.
	/// @param before The view before.
	/// @param after The view after.
	/// @param approvals The reviewers who approved it.
	/// @return {what it asks, what is missing ("" if nothing)}.
	[[nodiscard]] std::pair<std::string, std::string> reviewNeeds(const json& before, const json& after,
	                                                              const std::vector<std::string>& approvals) const;
	/// When the grants of an approval expire: after its duration or the policy's "grantsLast", the shorter.
	/// @param approval The approval.
	/// @return UTC, ISO 8601; empty if they don't.
	[[nodiscard]] std::string grantsExpire(const Approval& approval) const;
	/// Tells whether a grant has expired.
	/// @param grant The grant.
	/// @return true if it has.
	[[nodiscard]] static bool expired(const Grant& grant);

	/// Tells the observer that the working copy changed.
	/// @throws DocumentError If the observer refuses it.
	void documentChanged();
	/// Tells the observer and onReviewChanged that the proposals changed.
	void proposalsChanged();

	/* History on disk (RepositoryHistory.cpp) */

	/// What the refs file holds: main's head, the open and the closed proposals, the grants, the mode and the
	/// change sets applied.
	struct Refs;
	/// A commit's id: the SHA-256 of what it is (store() and the history on disk use it): its tree, parents,
	/// author, committer, time, patch, proposal and message. Not its delta or snapshot, which say how it is kept.
	/// @param commit The commit; its id is ignored.
	/// @return 64 hex digits.
	[[nodiscard]] static std::string idOf(const Commit& commit);
	/// A commit as it is written to disk.
	/// @param commit The commit.
	/// @return Everything its id covers, with the document named by its id (its tree), then its delta, and whether
	/// its document is written as an object of its own (a snapshot).
	[[nodiscard]] static json objectOf(const Commit& commit);
	/// Reads a document object and checks it against its id.
	/// @param store The history.
	/// @param id The document's id: the SHA-256 of its JSON.
	/// @param namedIn The file that names it, for errors.
	/// @param documents The documents read so far, by id: commits that share a document read it once.
	/// @return The document, shared by the commits that name it.
	/// @throws DocumentError If it is missing, malformed, or its content doesn't match its id.
	[[nodiscard]] static std::shared_ptr<const json>
	readDocument(detail::HistoryStore& store, const std::string& id, const std::filesystem::path& namedIn,
	             std::unordered_map<std::string, std::shared_ptr<const json>>& documents);
	/// Refuses a commit of a history that says it is the person's own input and can't be: by another channel, or
	/// beyond the program (commitOwnInput()).
	/// @param commit The commit.
	/// @throws DocumentError If it can't be.
	static void checkOwnCommit(const Commit& commit);
	/// Reads a commit object, and its document if it is a snapshot, and checks them against their ids. A
	/// commit's delta isn't covered by its id: rebuild() checks the documents deltas give against their trees.
	/// @param store The history.
	/// @param id The commit's id.
	/// @param namedIn The file that names it, for errors.
	/// @param documents The documents read so far, by id (see readDocument()).
	/// @return The commit, not yet numbered.
	/// @throws DocumentError If it is missing, malformed, or its content doesn't match its id.
	[[nodiscard]] static Commit readObject(detail::HistoryStore& store, const std::string& id,
	                                       const std::filesystem::path& namedIn,
	                                       std::unordered_map<std::string, std::shared_ptr<const json>>& documents);
	/// Reads every commit the heads lead to, numbers them, and counts each one's distance to a snapshot.
	/// @param store The history.
	/// @param heads main's head, then the open and the closed proposals' heads.
	/// @return The commits, by id.
	/// @throws DocumentError If one is missing or damaged.
	[[nodiscard]] static std::unordered_map<std::string, Commit> readCommits(detail::HistoryStore& store,
	                                                                         std::vector<std::string> heads);
	/// Counts each commit's distance to the nearest snapshot along first parents (Commit::sinceSnapshot).
	/// @param objects The commits read, by id; sinceSnapshot is -1 for those not counted yet.
	static void countFromSnapshots(std::unordered_map<std::string, Commit>& objects);
	/// Reads the refs file and checks its checksum.
	/// @param store The history.
	/// @return What it holds; the proposals have no commits or patch yet (completeProposal()).
	/// @throws DocumentError If it is damaged.
	[[nodiscard]] static Refs readRefs(detail::HistoryStore& store);
	/// Reads the open proposals from the refs file.
	/// @param proposals Their list.
	/// @param nextProposal The next proposal's id: each one's is below it, and used once.
	/// @return The proposals, without their commits and patch.
	/// @throws DocumentError If one is malformed.
	[[nodiscard]] static std::vector<Proposal> readProposals(const json& proposals, int nextProposal);
	/// Reads one proposal from the refs file.
	/// @param entry Its entry.
	/// @param where Its place in the file, for errors.
	/// @return The proposal, without its commits and patch.
	/// @throws DocumentError If it is malformed.
	[[nodiscard]] static Proposal readProposal(const json& entry, const std::string& where);
	/// Reads the closed proposals from the refs file (absent from histories written before they were kept).
	/// @param closed Their list.
	/// @param nextProposal The next proposal's id: each one's is below it.
	/// @param open The open proposals: no closed one has an open one's id.
	/// @return The closed proposals, oldest first.
	/// @throws DocumentError If one is malformed, too long, or there are more than mostClosedProposals.
	[[nodiscard]] static std::deque<ClosedProposalInfo> readClosed(const json& closed, int nextProposal,
	                                                               const std::vector<Proposal>& open);
	/// Checks that each closed proposal's head leads to its base on main along first parents.
	/// @param closed The closed proposals.
	/// @param objects The commits.
	/// @param main main's commits, oldest first.
	/// @param file The refs file, for errors.
	/// @throws DocumentError If one doesn't.
	static void checkClosed(const std::deque<ClosedProposalInfo>& closed,
	                        const std::unordered_map<std::string, Commit>& objects,
	                        const std::vector<std::string>& main, const std::filesystem::path& file);
	/// Finds a proposal's commits on its branch, and replays their patches into it.
	/// @param proposal The proposal.
	/// @param objects The commits.
	/// @param main main's commits, oldest first.
	/// @param file The refs file, for errors.
	/// @throws DocumentError If its branch doesn't lead from its head to its base on main.
	static void completeProposal(Proposal& proposal, const std::unordered_map<std::string, Commit>& objects,
	                             const std::vector<std::string>& main, const std::filesystem::path& file);
	/// Works out again what a proposal read from the refs file touches, and what "don't ask again" would grant
	/// for it, from the patch its branch replays: accept() grants what it remembers, and the refs file may have been
	/// written by hand. The live state it was made on isn't kept, so the base's "state" stands in for it; if the patch
	/// doesn't apply on that, nothing is remembered (it can still be accepted).
	/// @param proposal The proposal, completed (completeProposal()).
	/// @param base Its base commit's document.
	void recheckProposal(Proposal& proposal, const json& base) const;
	/// Replaces the history with the one in a folder, if it began with the same document.
	/// @param store The folder.
	/// @return false, changing nothing, if it began with another document.
	/// @throws DocumentError If it is damaged, or its head can't be shown; then nothing changed.
	bool loadHistory(detail::HistoryStore& store);
	/// Lands a loaded head upgraded to the current format version (DocumentRules::upgrade()) as one commit
	/// by "format" on top of it, so the history on disk is never rewritten. The observer hasn't heard of it yet.
	/// @param upgraded The head's document, upgraded.
	void upgradeHead(json upgraded);
	/// The refs file's content: main's head, the open and the closed proposals, the grants, the mode and the
	/// change sets applied.
	/// @return It, without its checksum.
	[[nodiscard]] json refsJson() const;
	/// Writes a commit, and its document if it is a snapshot the folder doesn't have yet.
	/// @param commit The commit; its parents are on disk already.
	/// @throws DocumentError If either can't be written, or is more than a history reads back.
	void writeCommit(const Commit& commit);
	/// Writes the commits of main and of the open and closed proposals that the folder doesn't have yet, parents
	/// first.
	/// @throws DocumentError If one can't be written.
	void writeCommits();
	/// Writes the commits the folder doesn't have yet, then the refs. A failure is logged, and the next change
	/// tries again: the change itself stays.
	void saveHistory() noexcept;

	/* Assets (RepositoryAssets.cpp) */
	/// A revision's changes as it is stored: an "add /assets/<name>" for each of its assets, then its patch and
	/// compact edits. The assets' bytes are checked (type, first bytes, DocumentRules::checkAsset) and staged.
	/// @param revision The revision.
	/// @param staged Gets the bytes it brings.
	/// @return The operations.
	/// @throws DocumentError If an asset is malformed, too large or not what its type says, or there are no changes.
	[[nodiscard]] json changesOf(const json& revision, StagedBlobs& staged) const;
	/// A revision's "run" steps.
	/// @param revision The revision.
	/// @return The steps (a list of at most 1,000 objects), or null without them.
	/// @throws DocumentError If it isn't such a list.
	[[nodiscard]] static json runOf(const json& revision);
	/// Checks the assets a change leaves: each entry that changed names bytes the history has, of its size, of
	/// a type its bytes are; at most maxAssets.
	/// @param before The view before.
	/// @param after The view after.
	/// @throws DocumentError If one doesn't.
	void checkManifest(const json& before, const json& after) const;
	/// Why only the person may accept a change: the assets it brings, changes or removes, its "run" steps,
	/// and the format's DocumentRules::personLines().
	/// @param before The view before.
	/// @param after The view after.
	/// @param run Its steps, or null.
	/// @return The lines; empty if any reviewer may.
	[[nodiscard]] std::vector<std::string> personNeeds(const json& before, const json& after, const json& run) const;
	/// Why only the person may accept a proposal: personNeeds() for its steps, and that it was opened for the
	/// person (Proposal::personOnly).
	/// @param proposal The proposal.
	/// @param before The view before.
	/// @param after The view after.
	/// @return The lines; empty if any reviewer may.
	[[nodiscard]] std::vector<std::string> personNeeds(const Proposal& proposal, const json& before,
	                                                   const json& after) const;
	/// The assets a change brings, changes or removes, for review.
	/// @param before The view before.
	/// @param after The view after.
	/// @return `[{"name", "type", "size"}]`, with `"removed": true` for those it removes.
	[[nodiscard]] static json assetChanges(const json& before, const json& after);
	/// Bytes by their SHA-256: in memory, else read from the history folder and checked.
	/// @param id The SHA-256.
	/// @return The bytes, or nullptr if there are none.
	[[nodiscard]] std::shared_ptr<const std::string> blob(const std::string& id) const;
	/// Checks bytes are of a type (first bytes, then DocumentRules::checkAsset), once per bytes and type.
	/// @param name The asset's name, for errors.
	/// @param type The type.
	/// @param id The bytes' SHA-256.
	/// @param bytes The bytes.
	/// @return What checkAsset() measured.
	/// @throws DocumentError If they aren't.
	json checkBytes(const std::string& name, const std::string& type, const std::string& id,
	                const std::string& bytes) const;
	/// Writes the bytes in memory the history folder doesn't have yet.
	/// @throws DocumentError If they can't be written.
	void writeBlobs();
	/// Checks that the history folder has the bytes a document's assets name, of their size.
	/// @param store The folder.
	/// @param document The document.
	/// @param where Its commit's file, for errors.
	/// @throws DocumentError If some are missing.
	static void expectBlobs(detail::HistoryStore& store, const json& document, const std::filesystem::path& where);

	const DocumentRules& rules_;          ///< What is valid and who may change what.
	VersionObserver* observer_ = nullptr; ///< The renderer.
	/// Asset bytes by SHA-256: those revisions brought, and those read from the history folder.
	mutable std::unordered_map<std::string, std::shared_ptr<const std::string>> blobs_;
	mutable std::unordered_map<std::string, json> checkedBlobs_; ///< "<sha256> <type>" checked, and its details.
	detail::HistoryStore* loading_ = nullptr;    ///< The folder being loaded (openHistory()), before it is history_.
	std::vector<PendingAttachment> attachments_; ///< The person's files, oldest first.
	int nextAttachment_ = 1;                     ///< The next attachment's number.

	std::unordered_map<std::string, Commit> objects_; ///< Every commit, by id.
	std::vector<std::string> main_;                   ///< main's commits, oldest first: main_[n] is revision n.

	json document_;               ///< main's head, or the proposal being previewed.
	json state_ = json::object(); ///< The live state.
	json built_;                  ///< What document_'s program builds; null if it has none.
	struct TreeCache;             ///< main's head as section texts (detail::TreeHash), defined where it is used.
	/// Deletes a TreeCache where its type is complete, so this header needn't know it.
	struct TreeCacheDeleter {
		/// Deletes it. @param cache The cache.
		void operator()(TreeCache* cache) const noexcept;
	};
	/// main's head's text by sections, for storeOnMain(); made at the first commit stored on main, never on
	/// load.
	std::unique_ptr<TreeCache, TreeCacheDeleter> treeCache_;
	/// Verify mode (AFFRESCOUI_VERIFY_UPDATES=1 as the repository is made): storeOnMain() and judgeProgram()
	/// work out in full what they took a shorter way to, and log any difference ("store check:", "build check:").
	bool verifyShortcuts_ = environmentVariable("AFFRESCOUI_VERIFY_UPDATES") == "1";

	std::vector<Proposal> proposals_;       ///< Open proposals, oldest first.
	std::deque<ClosedProposalInfo> closed_; ///< Proposals closed without being merged, oldest first (keepClosed()).
	int nextProposal_ = 1;                  ///< Next proposal id.
	std::optional<int> previewing_;         ///< Proposal shown in place of main's head.
	std::optional<std::string> previewedCommit_; ///< Commit of main shown in place of its head (previewCommit()).
	json committedState_;                        ///< The live state, kept aside during a preview.
	json committedDocument_;                     ///< main's head's document, kept aside during a preview.
	json committedBuilt_;                        ///< What that builds, kept aside during a preview.
	Mode mode_ = Mode::Default;                  ///< The mode in force: see setMode() and setModeForThisRun().
	Mode keptMode_ = Mode::Default;     ///< The mode the history keeps: the one a reviewer last chose (setMode()).
	std::vector<Grant> grants_;         ///< "Don't ask again" rules.
	bool importing_ = false;            ///< Commits are announced once the whole change set is in.
	mutable bool ownInput_ = false;     ///< The revision being prepared is the person's own (commitOwnInput()).
	Forward forward_;                   ///< See follow().
	bool following_ = false;            ///< The revision being prepared was judged elsewhere (commitFollowed()).
	json followedAuthors_;              ///< See commitFollowed(); null for a repository that follows none.
	bool gesture_ = false;              ///< The revision being prepared is a person's gesture (commitGesture()).
	std::vector<std::string> imported_; ///< The change sets applied, by id (hasImported()), oldest first.
	std::unique_ptr<detail::HistoryStore> history_; ///< The folder the history is kept in, if any (openHistory()).
	Roles roles_;                                   ///< Who plays which role, for this run (never kept in the history).
	Leases leases_{rules_};                         ///< Parts held by connected peers, for this run.
	std::vector<Peer> peers_;                       ///< Who is connected, oldest first, at most maxPeers.
	int nextPeer_ = 1;                              ///< The next peer's number.
	const void* submitting_ = nullptr;              ///< The connection whose revision is judged now (submitFrom()).
	/// An answer of programAuthors(), and what it was worked out for.
	struct KnownAuthors {
		std::string key; ///< historyKey() then.
		json authors;    ///< The answer; null: none kept.
	};
	/// programAuthors()'s last answer: a walk over the whole of main, asked for again on every reload of the
	/// program. Forgotten when a preview begins and when a history is loaded (historyKey()).
	mutable KnownAuthors knownAuthors_;
	/// The undo undoRevision() last worked out; checkUndo() takes it.
	mutable std::optional<WorkedUndo> workedUndo_;
	/// Verify mode (AFFRESCOUI_VERIFY_UPDATES=1 as the repository is made): checkUndo() works every undo out in
	/// full even when it may take the remembered one, and logs any difference.
	bool verifyUndo_ = environmentVariable("AFFRESCOUI_VERIFY_UPDATES") == "1";
};

} // namespace affresco::vcs
