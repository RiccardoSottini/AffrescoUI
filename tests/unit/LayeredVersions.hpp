#pragma once

/// @file
/// A version control whose layers a test writes (tests/unit/layers_compose.cpp, window/layers_fade.cpp): a
/// repository, with a fixed stack of layers and a composition the test gives, so the runtime's view of the layers is
/// tested before, and apart from, the history's own.

#include <affresco/core/Layers.hpp>
#include <affresco/core/VersionControl.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::test {

/// A repository whose layers() and composeLayers() are the test's: the base, an author "agent", a feature
/// "counter" and each open proposal; composeLayers() gives what compose() makes of main's head source.
class LayeredVersions final : public VersionControl {
public:
	/// A repository of a document.
	/// @param document The document.
	explicit LayeredVersions(json document) : repository_(rules_, std::move(document)) {
		forwarded_ = repository_.onCommit.connect([this](const CommitInfo& commit) { onCommit(commit); });
	}
	/// Stops forwarding.
	~LayeredVersions() override { repository_.onCommit.disconnect(forwarded_); }
	LayeredVersions(const LayeredVersions&) = delete;            ///< Not copyable.
	LayeredVersions& operator=(const LayeredVersions&) = delete; ///< Not copyable.

	/// What a view gives of main's head source: the test's; by default the source as it is.
	std::function<json(json source, const LayerView& view)> compose = [](json source, const LayerView&) {
		return source;
	};
	mutable int compositions = 0;           ///< Calls to composeLayers().
	mutable std::vector<LayerView> asked{}; ///< The views composeLayers() was given.
	std::optional<std::string> refusal{};   ///< Why composeLayers() refuses, when set.

	/// The stack: the base, "agent", "feature:counter", then each open proposal.
	/// @return It.
	[[nodiscard]] std::vector<LayerInfo> layers() const override {
		std::vector<LayerInfo> stack;
		stack.push_back(LayerInfo{.key = std::string(baseLayerKey),
		                          .label = "Base",
		                          .kind = LayerKind::Base,
		                          .hideable = false,
		                          .why = "the base can't be hidden"});
		stack.push_back(
		    LayerInfo{.key = "agent", .label = "Agent changes", .kind = LayerKind::Author, .commits = 1U, .runs = 1U});
		stack.push_back(LayerInfo{
		    .key = std::string(featureLayerPrefix) + "counter", .label = "Counter", .kind = LayerKind::Feature});
		for(const ProposalInfo& proposal : repository_.proposals())
			stack.push_back(LayerInfo{.key = std::string(proposalLayerPrefix) + std::to_string(proposal.id),
			                          .label = "Proposal",
			                          .kind = LayerKind::Proposal,
			                          .commits = 1U,
			                          .proposal = proposal.id});
		return stack;
	}
	/// What compose makes of main's head source, counted.
	/// @param view The view.
	/// @return The document, or the refusal.
	[[nodiscard]] LayerComposition composeLayers(const LayerView& view) const override {
		++compositions;
		asked.push_back(view);
		LayerComposition composition;
		if(refusal) composition.error = refusal;
		else composition.document = compose(repository_.sourceDocument(), view);
		return composition;
	}

	/// The repository.
	/// @return It.
	[[nodiscard]] vcs::Repository& repository() noexcept { return repository_; }

	/// Forwards.
	/// @param observer The observer.
	void setObserver(VersionObserver* observer) override { repository_.setObserver(observer); }
	/// Forwards.
	/// @return The document.
	[[nodiscard]] const json& document() const override { return repository_.document(); }
	/// Forwards.
	/// @return The source.
	[[nodiscard]] const json& sourceDocument() const override { return repository_.sourceDocument(); }
	/// Forwards.
	/// @return The authors.
	[[nodiscard]] json programAuthors() const override { return repository_.programAuthors(); }
	/// Forwards.
	/// @return The state.
	[[nodiscard]] json& state() override { return repository_.state(); }
	/// Forwards.
	/// @return The state.
	[[nodiscard]] const json& state() const override { return repository_.state(); }
	/// Forwards.
	/// @return The head.
	[[nodiscard]] CommitInfo head() const override { return repository_.head(); }
	/// Forwards.
	/// @param revision The revision.
	/// @return The result.
	RevisionResult submit(const json& revision) override { return repository_.submit(revision); }
	/// Forwards.
	/// @param revision The revision.
	/// @return The result.
	RevisionResult propose(const json& revision) override { return repository_.propose(revision); }
	/// Forwards.
	/// @param revision The revision.
	/// @return The error.
	std::optional<std::string> commit(const json& revision) override { return repository_.commit(revision); }
	/// Forwards.
	/// @param revision The revision.
	/// @return The error.
	std::optional<std::string> commitOwnInput(const json& revision) override {
		return repository_.commitOwnInput(revision);
	}
	/// Forwards.
	/// @param revision The revision.
	/// @return The commit.
	[[nodiscard]] CommitInfo resolve(const json& revision) const override { return repository_.resolve(revision); }
	/// Forwards.
	/// @param from A revision.
	/// @param to Another.
	/// @return The diff.
	[[nodiscard]] json diff(const json& from, const json& to) const override { return repository_.diff(from, to); }
	/// Forwards.
	/// @return The proposals.
	[[nodiscard]] std::vector<ProposalInfo> proposals() const override { return repository_.proposals(); }
	/// Forwards.
	/// @param proposal The proposal.
	/// @return Its diff.
	[[nodiscard]] json proposalDiff(int proposal) const override { return repository_.proposalDiff(proposal); }
	/// Forwards.
	/// @param proposal The proposal.
	/// @param approval The approval.
	/// @return The error.
	std::optional<std::string> accept(int proposal, const Approval& approval) override {
		return repository_.accept(proposal, approval);
	}
	/// Forwards.
	/// @param proposal The proposal.
	/// @param reason Why.
	/// @return Whether there was one.
	bool reject(int proposal, std::string_view reason) override { return repository_.reject(proposal, reason); }
	/// Forwards.
	/// @param proposal The proposal.
	/// @return The error.
	std::optional<std::string> preview(int proposal) override { return repository_.preview(proposal); }
	/// Forwards.
	void endPreview() override { repository_.endPreview(); }
	/// Forwards.
	/// @return The proposal previewed.
	[[nodiscard]] std::optional<int> previewing() const override { return repository_.previewing(); }
	/// Forwards.
	/// @param revision A commit on main.
	/// @return The document.
	[[nodiscard]] std::optional<json> documentAt(std::string_view revision) const override {
		return repository_.documentAt(revision);
	}
	/// Forwards.
	/// @param revision A commit on main.
	/// @return Whether it is shown.
	bool previewCommit(std::string_view revision) override { return repository_.previewCommit(revision); }
	/// Forwards.
	/// @return The commit shown.
	[[nodiscard]] std::optional<std::string> previewedCommit() const override { return repository_.previewedCommit(); }
	/// Forwards.
	/// @param author The author.
	/// @return Whether they review.
	[[nodiscard]] bool mayReview(std::string_view author) const override { return repository_.mayReview(author); }
	/// Forwards.
	/// @param mode The mode.
	void setMode(Mode mode) override { repository_.setMode(mode); }
	/// Forwards.
	/// @return The mode.
	[[nodiscard]] Mode mode() const override { return repository_.mode(); }
	/// Forwards.
	/// @return The log.
	[[nodiscard]] std::vector<CommitInfo> log() const override { return repository_.log(); }
	/// Forwards.
	/// @param revision The revision.
	/// @param author The author.
	/// @return The revision.
	[[nodiscard]] json restoreRevision(const json& revision, std::string_view author) const override {
		return repository_.restoreRevision(revision, author);
	}
	/// Forwards.
	/// @param revision The revision.
	/// @param author The author.
	/// @return The revision.
	[[nodiscard]] json revertRevision(const json& revision, std::string_view author) const override {
		return repository_.revertRevision(revision, author);
	}
	/// Forwards.
	/// @return The grants.
	[[nodiscard]] std::vector<Grant> grants() const override { return repository_.grants(); }
	/// Forwards.
	/// @param rule The rule.
	/// @return Whether there was one.
	bool revokeGrant(std::string_view rule) override { return repository_.revokeGrant(rule); }
	/// Forwards.
	/// @param from A revision.
	/// @param name A name.
	/// @return The changes.
	[[nodiscard]] json exportChanges(const json& from, std::string_view name) const override {
		return repository_.exportChanges(from, name);
	}
	/// Forwards.
	/// @param changes The changes.
	/// @return The error.
	std::optional<std::string> importChanges(const json& changes) override {
		return repository_.importChanges(changes);
	}

private:
	format::Rules rules_;        ///< The format's rules.
	vcs::Repository repository_; ///< The repository.
	Connection forwarded_{};     ///< Its onCommit, forwarded.
};

} // namespace affresco::test
