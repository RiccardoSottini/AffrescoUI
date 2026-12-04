#pragma once

/// @file
/// @brief format::ComposedVersions: a document's version control as the runtime sees it, with the enabled features
/// merged in (Composition.hpp).

#include "affresco/core/VersionControl.hpp"

#include <set>
#include <string>
#include <vector>

namespace affresco::format {

/// @brief Version control whose document is the composed screen: everything else is the inner one's.
///
/// History, diffs and reviews stay on the document as written, each feature whole in its record; the runtime builds
/// what document() returns. When the document changes, the live state gains the state of each feature just enabled
/// and loses that of each one disabled or removed, then the observer is told.
class ComposedVersions final : public VersionControl, private VersionObserver {
public:
	/// @brief Wraps a version control.
	/// @param inner The version control, which must outlive this.
	explicit ComposedVersions(VersionControl& inner);

	/// @brief Stops observing the inner version control.
	~ComposedVersions() override;

	ComposedVersions(const ComposedVersions&) = delete;            ///< Not copyable.
	ComposedVersions& operator=(const ComposedVersions&) = delete; ///< Not copyable.

	/// @brief Sets who is told about changes to the composed document.
	/// @param observer The observer, or nullptr to stop.
	void setObserver(VersionObserver* observer) override { observer_ = observer; }
	/// @brief The composed screen, or the inner document when it has nothing to compose.
	[[nodiscard]] const json& document() const override;
	/// @brief The document as versioned.
	/// @return The inner one's.
	[[nodiscard]] const json& sourceDocument() const override { return inner_.sourceDocument(); }
	/// @brief Who last wrote each definition.
	/// @return The inner one's.
	[[nodiscard]] json programAuthors() const override { return inner_.programAuthors(); }
	/// @brief The live state, the inner one's: changed freely by actions, patched by revisions.
	[[nodiscard]] json& state() override { return inner_.state(); }
	/// @brief The features the composition merged: those whose program runs (lisp::effectiveProgram()).
	/// @return Their names.
	[[nodiscard]] const std::vector<std::string>& mergedFeatures() const noexcept { return merged_; }
	/// @brief The live state, the inner one's.
	[[nodiscard]] const json& state() const override { return inner_.state(); }
	/// @brief main's head, the inner one's.
	[[nodiscard]] CommitInfo head() const override { return inner_.head(); }
	/// @brief The working copy's assets, the inner one's, sorted by name.
	[[nodiscard]] std::vector<AssetInfo> assets() const override { return inner_.assets(); }
	/// @brief An asset's bytes, from the inner one.
	/// @param name The asset's name (without "asset:").
	/// @return Its bytes, or nullptr if there is no such asset or its bytes can't be read.
	[[nodiscard]] std::shared_ptr<const std::string> assetBytes(std::string_view name) const override {
		return inner_.assetBytes(name);
	}
	/// @brief Keeps a file the person gave the app as an attachment, in the inner one.
	/// @param name The file's own name.
	/// @param type Its media type.
	/// @param bytes Its bytes.
	/// @param details What the host measured: `duration`, `width`, `height`.
	/// @return The attachment, or why it was refused.
	Attached attach(std::string_view name, std::string_view type, std::string bytes, json details) override {
		return inner_.attach(name, type, std::move(bytes), std::move(details));
	}
	/// @brief An attachment still waiting, from the inner one.
	/// @param id Its id.
	/// @return It, or std::nullopt if there is none.
	[[nodiscard]] std::optional<AttachmentInfo> attachment(std::string_view id) const override {
		return inner_.attachment(id);
	}
	/// @brief Applies, proposes or rejects a revision through the inner one.
	/// @param revision The revision.
	/// @return What happened.
	RevisionResult submit(const json& revision) override { return inner_.submit(revision); }
	/// @brief Proposes a revision through the inner one, whatever the rules would let it do.
	/// @param revision The revision.
	/// @return What happened.
	RevisionResult propose(const json& revision) override { return inner_.propose(revision); }
	/// @brief Commits a change of the program that the person made by their own input, through the inner one.
	/// @param revision The revision.
	/// @return Why it was refused; std::nullopt if it landed.
	std::optional<std::string> commitOwnInput(const json& revision) override { return inner_.commitOwnInput(revision); }
	/// @brief The document as an author may read it, from the inner one.
	/// @param author The author.
	/// @return The document as the author may read it; std::nullopt if it reads everything.
	[[nodiscard]] std::optional<json> readable(std::string_view author) const override {
		return inner_.readable(author);
	}
	/// @brief Commits a revision from the application itself through the inner one: not reviewed, but deny rules apply.
	/// @param revision The revision.
	/// @return The error, or std::nullopt if committed.
	std::optional<std::string> commit(const json& revision) override { return inner_.commit(revision); }
	/// @brief Finds a commit in the inner one, like `git rev-parse`.
	/// @param revision A number on main, a commit id or prefix, "main", "HEAD", "HEAD~n" or "proposal/<id>".
	/// @return The commit.
	[[nodiscard]] CommitInfo resolve(const json& revision) const override { return inner_.resolve(revision); }
	/// @brief Builds a revision that brings the whole document back to a commit, like `git restore --source`.
	/// @param revision The commit to go back to.
	/// @param author The new revision's author.
	/// @return The revision.
	[[nodiscard]] json restoreRevision(const json& revision, std::string_view author) const override {
		return inner_.restoreRevision(revision, author);
	}
	/// @brief Builds a revision that undoes one commit on main and keeps everything after it, like `git revert`.
	/// @param revision The commit to undo.
	/// @param author The new revision's author.
	/// @return The revision.
	[[nodiscard]] json revertRevision(const json& revision, std::string_view author) const override {
		return inner_.revertRevision(revision, author);
	}
	/// @brief What undoing one commit on main would do, and what the person must choose first, from the inner one.
	/// @param revision The commit to undo.
	/// @param author Who would undo it (whose permissions apply).
	/// @param options The choices made so far.
	[[nodiscard]] UndoPlan undoPlan(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override {
		return inner_.undoPlan(revision, author, options);
	}
	/// @brief Builds a revision that undoes one commit on main and keeps the later changes the options keep.
	/// @param revision The commit to undo.
	/// @param author The new revision's author.
	/// @param options What to do with the later changes that conflict.
	/// @return The revision.
	[[nodiscard]] json undoRevision(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override {
		return inner_.undoRevision(revision, author, options);
	}
	/// @brief A JSON Patch from one commit's document to another's, like `git diff`.
	/// @param from The older commit.
	/// @param to The newer commit.
	[[nodiscard]] json diff(const json& from, const json& to) const override { return inner_.diff(from, to); }
	/// @brief The commit on main that last changed a node or a value, like `git blame`.
	/// @param target A node ("#board") or a path ("/colors/accent").
	[[nodiscard]] CommitInfo blame(std::string_view target) const override { return inner_.blame(target); }
	/// @brief The open proposals, oldest first.
	[[nodiscard]] std::vector<ProposalInfo> proposals() const override { return inner_.proposals(); }
	/// @brief What accepting a proposal would change now, as a JSON Patch from main's head.
	/// @param proposal The proposal's id.
	[[nodiscard]] json proposalDiff(int proposal) const override { return inner_.proposalDiff(proposal); }
	/// @brief Merges a proposal into main through the inner one.
	/// @param proposal The proposal's id.
	/// @param approval Who accepts, what they saw, and whether to stop asking for changes like it.
	/// @return The error, or std::nullopt.
	std::optional<std::string> accept(int proposal, const Approval& approval) override {
		return inner_.accept(proposal, approval);
	}
	/// @brief Closes a proposal without merging it; its author is told why.
	/// @param proposal The proposal's id.
	/// @param reason What to do differently.
	/// @return false if there is no such proposal.
	bool reject(int proposal, std::string_view reason) override { return inner_.reject(proposal, reason); }
	/// @brief Settles one part a merge left out of a proposal, as the person chooses, in the inner one.
	/// @param proposal The proposal's id.
	/// @param path The part's path.
	/// @param theirs true for the proposal's value, false to keep main's.
	/// @param reviewer Who settles it.
	/// @return The error, or std::nullopt.
	std::optional<std::string> resolveLeftOut(int proposal, std::string_view path, bool theirs,
	                                          std::string_view reviewer) override {
		return inner_.resolveLeftOut(proposal, path, theirs, reviewer);
	}
	/// @brief Shows a proposal live, as accepting it would, until endPreview() or a commit.
	/// @param proposal The proposal's id.
	/// @return The error, or std::nullopt.
	std::optional<std::string> preview(int proposal) override { return inner_.preview(proposal); }
	/// @brief Goes back to main's head after preview().
	void endPreview() override { inner_.endPreview(); }
	/// @brief The proposal being previewed, if any.
	[[nodiscard]] std::optional<int> previewing() const override { return inner_.previewing(); }
	/// @brief Whether an author may review.
	/// @param author The author's full name.
	[[nodiscard]] bool mayReview(std::string_view author) const override { return inner_.mayReview(author); }
	/// @brief Sets how much reviewers are asked.
	/// @param mode The mode.
	void setMode(Mode mode) override { inner_.setMode(mode); }
	/// @brief How much reviewers are asked.
	[[nodiscard]] Mode mode() const override { return inner_.mode(); }
	/// @brief The "don't ask again" grants, oldest first.
	[[nodiscard]] std::vector<Grant> grants() const override { return inner_.grants(); }
	/// @brief Withdraws a grant.
	/// @param rule The grant's rule.
	/// @return false if there is no such grant.
	bool revokeGrant(std::string_view rule) override { return inner_.revokeGrant(rule); }
	/// @brief main's commits, oldest first.
	[[nodiscard]] std::vector<CommitInfo> log() const override { return inner_.log(); }
	/// @brief Exports a change set, portable to other copies of the same document.
	/// @param from Commits on main after this one are included.
	/// @param name The change set's name.
	/// @return The change set.
	[[nodiscard]] json exportChanges(const json& from, std::string_view name) const override {
		return inner_.exportChanges(from, name);
	}
	/// @brief Applies a change set on top of the current document, all or nothing.
	/// @param changes A change set from exportChanges().
	/// @return The error, or std::nullopt if every revision applied.
	std::optional<std::string> importChanges(const json& changes) override { return inner_.importChanges(changes); }
	/// @brief Who is connected and with which role, and the leases running, from the inner one.
	[[nodiscard]] json coordination() const override { return inner_.coordination(); }

private:
	/// @brief Recomposes the screen and brings the live state in line with the features, then tells the observer.
	void documentChanged() override;
	/// @brief As documentChanged(), passing on what changed: as it is when nothing is composed, or only the state
	/// changed (the composed screen is then kept, the same object); everything when composing, since a place of the
	/// document as written isn't one of the composed screen. The screen of before lives until the observer returns.
	/// @param change What the inner version control says changed.
	void documentChangedWith(const DocumentChange& change) override;
	/// @brief Tells the observer.
	void proposalsChanged() override;
	/// @brief Recomposes the screen from the inner document.
	void recompose();
	/// @brief Gives the live state each enabled feature's state it lacks, and drops that of features gone.
	/// @return The places of the state it changed.
	std::vector<std::string> syncState();

	VersionControl& inner_;               ///< The version control wrapped.
	VersionObserver* observer_ = nullptr; ///< Who is told about changes.
	json composed_;                       ///< The composed screen, if composing is needed.
	bool composing_ = false;              ///< Whether document() is composed_.
	std::set<std::string> featureStates_; ///< The state keys features own now.
	std::vector<std::string> merged_;     ///< See mergedFeatures().
	std::vector<Connection> forwarded_;   ///< The inner signals forwarded to this one's.
};

} // namespace affresco::format
