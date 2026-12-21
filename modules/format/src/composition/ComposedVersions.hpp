#pragma once

/// @file
/// format::ComposedVersions: a document's version control as the runtime sees it, with the enabled features
/// merged in (Composition.hpp), and the person's lenses on it (LensLayer.hpp).

#include "affresco/core/VersionControl.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

/// Version control whose document is the composed screen: everything else is the inner one's.
///
/// History, diffs and reviews stay on the document as written, each feature whole in its record; the runtime builds
/// what document() returns. When the document changes, the live state gains the state of each feature just enabled
/// and loses that of each one disabled or removed, then the observer is told.
///
/// A lens is the person's view of one collection, never the document's: the runtime's document has the node written
/// at the collection's address replaced by a use of the lens, and nothing else sees that (the history, diffs, reviews,
/// sourceDocument(), unlensed()).
class ComposedVersions final : public VersionControl, private VersionObserver {
public:
	/// Wraps a version control.
	/// @param inner The version control, which must outlive this.
	explicit ComposedVersions(VersionControl& inner);

	/// Stops observing the inner version control.
	~ComposedVersions() override;

	ComposedVersions(const ComposedVersions&) = delete;            ///< Not copyable.
	ComposedVersions& operator=(const ComposedVersions&) = delete; ///< Not copyable.

	/// @copydoc affresco::VersionControl::setObserver
	void setObserver(VersionObserver* observer) override { observer_ = observer; }
	/// The composed screen, or the inner document when it has nothing to compose; through the view of the layers, if
	/// any (setLayerView()); with the lenses on it, if any, and the form shown in place of "root", if it isn't the
	/// root.
	[[nodiscard]] const json& document() const override;
	/// The document the runtime builds, without the lenses: the composed screen, or the inner document.
	/// @return It.
	[[nodiscard]] const json& unlensed() const { return composing_ ? composed_ : inner_.document(); }
	/// Shows collections through lenses: each address's node is replaced by its use (lensUse()), which keeps
	/// the node's id and layout keys. Each collection is known by its node's id (collectionIdentity()) from when it
	/// was first given: when the person's document changes, a collection that moved is followed to its new address,
	/// and one that went away is left out; both are told (onLensMoved()). A preview (a proposal's, a past commit's)
	/// only hides a lens whose collection it doesn't show there: it never moves or drops one.
	/// @param lenses Address (a JSON Pointer to a node with a repeat) to the node that replaces it; empty for none.
	/// @return The document with the lenses before on it, its values where they were; null if there were none (the
	///         document was unlensed()).
	[[nodiscard]] json setLenses(std::map<std::string, json, std::less<>> lenses);
	/// The lenses on: address to the node that replaces the one written there.
	/// @return They.
	[[nodiscard]] const std::map<std::string, json, std::less<>>& lenses() const noexcept { return lenses_; }
	/// Listens to a lens following its collection to another address, or being left out because its collection
	/// went away (an accepted revision, an undo), after lenses() says so.
	/// @param listener Given the address it had and the one it has now, empty if it was left out; empty for none.
	void onLensMoved(std::function<void(const std::string& from, const std::string& to)> listener) {
		lensMoved_ = std::move(listener);
	}
	/// Shows a form in place of "root": the runtime's document has "root" replaced by the form's "node" (with the
	/// lenses on it), and nothing else sees that, as for lenses. A form the document doesn't have (any more) is left
	/// out: form() is then empty.
	/// @param form The form's name (a key of "forms"); empty for the root.
	/// @return The document before, its values where they were; null if it was unlensed().
	[[nodiscard]] json setForm(std::string form);
	/// The form shown in place of "root".
	/// @return Its name; empty for the root.
	[[nodiscard]] const std::string& form() const noexcept { return form_; }
	/// Shows the app through a view of its layers (affresco/core/Layers.hpp): the runtime's document is the inner
	/// one without the hidden layers and with the shown proposals (composeLayers(), its program built), then the
	/// features but the hidden ones, then the lenses and the form. The person's view only, as lenses are: the history,
	/// diffs, reviews, sourceDocument() and the live state stay as they are, and so do the data's models (its records
	/// are state). A key that names no layer is left out, a preview shows itself without the view, and each document
	/// the inner one changes to is shown through the view again. A view other than the one shown but for its fade
	/// tells the observer, as a revision does (documentChanged()); one that differs only in its fade is only kept.
	/// @param view The view; the empty one for main's head.
	/// @return Why it can't be shown (a layer that can't be hidden, layers that don't compose): nothing changed then;
	///         std::nullopt when it is shown.
	[[nodiscard]] std::optional<std::string> setLayerView(LayerView view);
	/// The view of the layers shown (setLayerView()).
	/// @return It; empty for main's head.
	[[nodiscard]] const LayerView& layerView() const noexcept { return layerView_; }
	/// The top pending layer the document built now shows: a proposal drawn without landing, so what runs is
	/// sandboxed as a preview's is (Engine::previewing()).
	/// @return Its proposal's id; std::nullopt when the view shows none, or a preview or main's head is drawn instead.
	[[nodiscard]] std::optional<int> shownProposal() const noexcept {
		if(layered_.is_null() || layerView_.shown.empty()) return std::nullopt;
		return layerView_.shown.back();
	}
	/// Draws the view of the layers, or main's head while a picture for agents is drawn: the view is kept, and the
	/// observer told as for setLayerView() when the document changes.
	/// @param drawn false to draw main's head, true to draw the view again.
	void setLayersDrawn(bool drawn);
	/// Listens to the layers changing (layers()): a commit landing, a proposal opening or closing.
	/// @param listener Called after the document is built again; empty for none.
	void onLayersChanged(std::function<void()> listener) { layersChanged_ = std::move(listener); }
	/// The document as versioned.
	/// @return The inner one's.
	[[nodiscard]] const json& sourceDocument() const override { return inner_.sourceDocument(); }
	/// Who last wrote each definition.
	/// @return The inner one's.
	[[nodiscard]] json programAuthors() const override { return inner_.programAuthors(); }
	/// @copydoc affresco::VersionControl::state()
	[[nodiscard]] json& state() override { return inner_.state(); }
	/// The features the composition merged: those whose program runs (lisp::effectiveProgram()).
	/// @return Their names.
	[[nodiscard]] const std::vector<std::string>& mergedFeatures() const noexcept { return merged_; }
	/// @copydoc affresco::VersionControl::state() const
	[[nodiscard]] const json& state() const override { return inner_.state(); }
	/// @copydoc affresco::VersionControl::head
	[[nodiscard]] CommitInfo head() const override { return inner_.head(); }
	/// @copydoc affresco::VersionControl::assets
	[[nodiscard]] std::vector<AssetInfo> assets() const override { return inner_.assets(); }
	/// @copydoc affresco::VersionControl::assetBytes
	[[nodiscard]] std::shared_ptr<const std::string> assetBytes(std::string_view name) const override {
		return inner_.assetBytes(name);
	}
	/// @copydoc affresco::VersionControl::attach
	Attached attach(std::string_view name, std::string_view type, std::string bytes, json details) override {
		return inner_.attach(name, type, std::move(bytes), std::move(details));
	}
	/// @copydoc affresco::VersionControl::attachment
	[[nodiscard]] std::optional<AttachmentInfo> attachment(std::string_view id) const override {
		return inner_.attachment(id);
	}
	/// @copydoc affresco::VersionControl::submit
	RevisionResult submit(const json& revision) override { return inner_.submit(revision); }
	/// @copydoc affresco::VersionControl::propose
	RevisionResult propose(const json& revision) override { return inner_.propose(revision); }
	/// @copydoc affresco::VersionControl::commitOwnInput
	std::optional<std::string> commitOwnInput(const json& revision) override { return inner_.commitOwnInput(revision); }
	/// @copydoc affresco::VersionControl::readable
	[[nodiscard]] std::optional<json> readable(std::string_view author) const override {
		return inner_.readable(author);
	}
	/// @copydoc affresco::VersionControl::commit
	std::optional<std::string> commit(const json& revision) override { return inner_.commit(revision); }
	/// @copydoc affresco::VersionControl::resolve
	[[nodiscard]] CommitInfo resolve(const json& revision) const override { return inner_.resolve(revision); }
	/// @copydoc affresco::VersionControl::restoreRevision
	[[nodiscard]] json restoreRevision(const json& revision, std::string_view author) const override {
		return inner_.restoreRevision(revision, author);
	}
	/// @copydoc affresco::VersionControl::revertRevision
	[[nodiscard]] json revertRevision(const json& revision, std::string_view author) const override {
		return inner_.revertRevision(revision, author);
	}
	/// @copydoc affresco::VersionControl::undoPlan
	[[nodiscard]] UndoPlan undoPlan(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override {
		return inner_.undoPlan(revision, author, options);
	}
	/// @copydoc affresco::VersionControl::undoRevision
	[[nodiscard]] json undoRevision(const json& revision, std::string_view author,
	                                const UndoOptions& options = {}) const override {
		return inner_.undoRevision(revision, author, options);
	}
	/// @copydoc affresco::VersionControl::diff
	[[nodiscard]] json diff(const json& from, const json& to) const override { return inner_.diff(from, to); }
	/// @copydoc affresco::VersionControl::stateOperations
	[[nodiscard]] json stateOperations(const json& from, const json& to) const override {
		return inner_.stateOperations(from, to);
	}
	/// @copydoc affresco::VersionControl::blame
	[[nodiscard]] CommitInfo blame(std::string_view target) const override { return inner_.blame(target); }
	/// @copydoc affresco::VersionControl::proposals
	[[nodiscard]] std::vector<ProposalInfo> proposals() const override { return inner_.proposals(); }
	/// @copydoc affresco::VersionControl::closedProposals
	[[nodiscard]] std::vector<ClosedProposalInfo> closedProposals() const override { return inner_.closedProposals(); }
	/// @copydoc affresco::VersionControl::proposalDiff
	[[nodiscard]] json proposalDiff(int proposal) const override { return inner_.proposalDiff(proposal); }
	/// @copydoc affresco::VersionControl::accept
	std::optional<std::string> accept(int proposal, const Approval& approval) override {
		return inner_.accept(proposal, approval);
	}
	/// @copydoc affresco::VersionControl::reject
	bool reject(int proposal, std::string_view reason) override { return inner_.reject(proposal, reason); }
	/// @copydoc affresco::VersionControl::resolveLeftOut
	std::optional<std::string> resolveLeftOut(int proposal, std::string_view path, bool theirs,
	                                          std::string_view reviewer) override {
		return inner_.resolveLeftOut(proposal, path, theirs, reviewer);
	}
	/// @copydoc affresco::VersionControl::preview
	std::optional<std::string> preview(int proposal) override { return inner_.preview(proposal); }
	/// @copydoc affresco::VersionControl::endPreview
	void endPreview() override { inner_.endPreview(); }
	/// @copydoc affresco::VersionControl::previewing
	[[nodiscard]] std::optional<int> previewing() const override { return inner_.previewing(); }
	/// The inner version control's document at a commit, with its features merged in as document() merges them.
	/// @param revision A commit on main.
	/// @return The document, or std::nullopt.
	[[nodiscard]] std::optional<json> documentAt(std::string_view revision) const override;
	/// @copydoc affresco::VersionControl::previewCommit
	bool previewCommit(std::string_view revision) override { return inner_.previewCommit(revision); }
	/// @copydoc affresco::VersionControl::previewedCommit
	[[nodiscard]] std::optional<std::string> previewedCommit() const override { return inner_.previewedCommit(); }
	/// @copydoc affresco::VersionControl::layers
	[[nodiscard]] std::vector<LayerInfo> layers() const override { return inner_.layers(); }
	/// @copydoc affresco::VersionControl::composeLayers
	[[nodiscard]] LayerComposition composeLayers(const LayerView& view) const override {
		return inner_.composeLayers(view);
	}
	/// @copydoc affresco::VersionControl::mayReview
	[[nodiscard]] bool mayReview(std::string_view author) const override { return inner_.mayReview(author); }
	/// @copydoc affresco::VersionControl::setMode
	void setMode(Mode mode) override { inner_.setMode(mode); }
	/// @copydoc affresco::VersionControl::mode
	[[nodiscard]] Mode mode() const override { return inner_.mode(); }
	/// @copydoc affresco::VersionControl::grants
	[[nodiscard]] std::vector<Grant> grants() const override { return inner_.grants(); }
	/// @copydoc affresco::VersionControl::revokeGrant
	bool revokeGrant(std::string_view rule) override { return inner_.revokeGrant(rule); }
	/// @copydoc affresco::VersionControl::log
	[[nodiscard]] std::vector<CommitInfo> log() const override { return inner_.log(); }
	/// @copydoc affresco::VersionControl::exportChanges
	[[nodiscard]] json exportChanges(const json& from, std::string_view name) const override {
		return inner_.exportChanges(from, name);
	}
	/// @copydoc affresco::VersionControl::importChanges
	std::optional<std::string> importChanges(const json& changes) override { return inner_.importChanges(changes); }
	/// @copydoc affresco::VersionControl::coordination
	[[nodiscard]] json coordination() const override { return inner_.coordination(); }

private:
	/// Recomposes the screen and brings the live state in line with the features, then tells the observer.
	void documentChanged() override;
	/// As documentChanged(), passing on what changed: as it is when nothing is composed, or only the state
	/// changed (the composed screen is then kept, the same object); everything when composing, since a place of the
	/// document as written isn't one of the composed screen. The screen of before lives until the observer returns.
	/// @param change What the inner version control says changed.
	void documentChangedWith(const DocumentChange& change) override;
	/// Tells the observer, after taking a shown proposal that closed out of the view of the layers.
	void proposalsChanged() override;
	/// The view of the layers a document is built through.
	struct Layering {
		LayerView view{};                                ///< The view asked, without the keys no layer has.
		json document = nullptr;                         ///< What composeLayers() gave, built; null for the inner one.
		std::set<std::string, std::less<>> leftOut{};    ///< The features hidden.
		std::optional<std::string> error = std::nullopt; ///< Why the view can't be shown, if it can't.
	};
	/// Works out what a view of the layers shows now: nothing during a preview, or while it isn't drawn.
	/// @param view The view.
	/// @param strict Whether a layer that can't be hidden is an error (the person's input), or only left out (a
	///        revision landed since).
	/// @return It.
	[[nodiscard]] Layering layering(const LayerView& view, bool strict) const;
	/// Keeps the layers a view hides that can be hidden (layering()): in the layering's view, and its features in
	/// leftOut. A key no layer has, or a proposal's, is left out.
	/// @param view The view.
	/// @param known The layers (layers()).
	/// @param strict As layering()'s.
	/// @param layers The layering; its error, for a layer that can't be hidden when strict.
	/// @return What composeLayers() is asked to hide: the layers kept but the features.
	[[nodiscard]] static LayerView keepHidden(const LayerView& view, const std::vector<LayerInfo>& known, bool strict,
	                                          Layering& layers);
	/// Builds the document composeLayers() gives for a view (a program's tree built), with main's models.
	/// @param asked The view composeLayers() is asked for.
	/// @param layers The layering: its document, or its error.
	void buildLayers(const LayerView& asked, Layering& layers) const;
	/// Recomposes the screen from the inner document, through the view of the layers, then puts the lenses on it. The
	/// view keeps only the shown proposals still open.
	void recompose();
	/// Recomposes the screen from a layering of the inner document, then puts the lenses on it.
	/// @param layers The layering (layering()).
	void recompose(Layering layers);
	/// Tells whether the view of the layers changes the document built now.
	/// @return true if it hides or shows anything.
	[[nodiscard]] bool layered() const noexcept { return !layered_.is_null() || !leftOut_.empty(); }
	/// Puts the lenses on the document built (lensed_): after following each collection the person's document moved
	/// (refind()), unless a preview shows it; those whose collection isn't at their address are left off. Then the
	/// form in place of "root", leaving it out if the document doesn't have it.
	void relens();
	/// The document built with each lens on whose collection is at its address.
	/// @return It; null if none is.
	[[nodiscard]] json withLenses() const;
	/// Follows each lens's collection to where the person's document has it now: a collection that moved takes its
	/// lens with it, and one that went away (or whose new place another lens has) drops it.
	/// @return Each lens moved, its address before and now (empty if dropped).
	std::vector<std::pair<std::string, std::string>> refind();
	/// Gives the live state each enabled feature's state it lacks, and drops that of features gone.
	/// @return The places of the state it changed.
	std::vector<std::string> syncState();

	VersionControl& inner_;                               ///< The version control wrapped.
	VersionObserver* observer_ = nullptr;                 ///< Who is told about changes.
	json composed_;                                       ///< The composed screen, if composing is needed.
	bool composing_ = false;                              ///< Whether document() is composed_.
	std::set<std::string> featureStates_;                 ///< The state keys features own now.
	std::vector<std::string> merged_;                     ///< See mergedFeatures().
	std::vector<Connection> forwarded_;                   ///< The inner signals forwarded to this one's.
	std::map<std::string, json, std::less<>> lenses_;     ///< See lenses().
	std::map<std::string, json, std::less<>> identities_; ///< By address: each lens's collection as first given.
	std::string form_;                                    ///< See form().
	LayerView layerView_;                                 ///< See layerView().
	json layered_;                                        ///< What the view gives, built; null for the inner document.
	std::set<std::string, std::less<>> leftOut_;          ///< The features the view hides.
	bool layersDrawn_ = true;                             ///< See setLayersDrawn().
	std::function<void()> layersChanged_;                 ///< See onLayersChanged().
	json lensed_; ///< The document with the lenses and the form on, when either is; null for none.
	std::function<void(const std::string&, const std::string&)> lensMoved_; ///< See onLensMoved().
};

} // namespace affresco::format
