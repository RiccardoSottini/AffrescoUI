#pragma once

/// @file
/// format::FormLayer: which form of the app is shown (the "forms" section), and the switch from one to another.

#include "affresco/core/Json.hpp"
#include "affresco/format/Forms.hpp"
#include "affresco/render/Panel.hpp"

#include "Reads.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

struct ViewEngine;
class ComposedVersions;

/// The form shown: the pinned one, else the first form (in the order written) whose "when" holds, else the root
/// ("full").
///
/// A form is a view of the same state, never a copy of it: the runtime's document has "root" replaced by the form's
/// node (ComposedVersions::setForm()), and the history, the diffs and what agents read stay as written. The choice is
/// made in each update, after UpdateFrame::begin() (so `window` is the window's now): again only when what the "when"s
/// read last time changed (the window's size, a place of the state), the document changed, or a pin asked for it.
/// A switch captures the window for Morph (MorphCause::Form), so the parts with the same id in both forms fly into
/// each other; the update then builds the new form's tree in place of the root, the state as it was. After it, the
/// focus goes to the node with the id the focused one had (else none), each form's scroll positions come back, and
/// Runtime::onFormChanged fires.
///
/// Invariants: without "forms" and without a pin, follow() reads one key of the document and returns: nothing is
/// evaluated or allocated. Main thread only.
class FormLayer {
public:
	/// A layer for an engine.
	/// @param engine The runtime; outlives this object.
	explicit FormLayer(ViewEngine& engine) : engine_(engine) {}

	/// The document's forms, in the order written.
	/// @return Them; empty without "forms".
	[[nodiscard]] std::vector<FormInfo> forms() const;
	/// The form shown.
	/// @return Its name; "full" for the root.
	[[nodiscard]] const std::string& shown() const noexcept { return shown_; }
	/// The form pinned.
	/// @return Its name ("full" for the root); empty when the forms are chosen by their "when".
	[[nodiscard]] const std::string& pinned() const noexcept { return pinned_; }
	/// A place of the built document as the written one names it: while a form is shown, "/root" and below are its
	/// node's, "/forms/<name>/node" and below.
	/// @param built A JSON Pointer into the document as built.
	/// @return It as written; @p built itself when the root is shown or it is outside "/root".
	[[nodiscard]] std::string writtenPointer(std::string_view built) const;
	/// A place of the written document as the built one names it: the reverse of writtenPointer().
	/// @param written A JSON Pointer into the document as written.
	/// @return It as built; @p written itself when it isn't in the form shown.
	[[nodiscard]] std::string builtPointer(std::string_view written) const;
	/// Pins a form, or unpins: the next update shows it (Reconciler::requestReconcile()).
	/// @param name A form of the document, "full", or "auto" to unpin.
	/// @return false for a name the document has no form of.
	bool pin(std::string_view name);
	/// The form the window's size picks, whatever the pin: the one peers are told of and see in pictures.
	/// @return Its name; "full" for the root.
	std::string bySize();
	/// Starts a picture for a peer: until endPicture(), the updates show `form`, or the form the size picks whatever
	/// the person's pin, and the switches to it and back are quiet (no Morph, the focus and scroll positions kept,
	/// no onChanged).
	/// @param form "" or "auto" for the one the size picks, "full" for the root, or a form's name.
	/// @return false for a name the document has no form of (nothing changes).
	bool beginPicture(std::string_view form);
	/// Ends a picture: the next update shows the person's form again, quietly.
	void endPicture();
	/// Chooses the form in an update, after UpdateFrame::begin(), and switches to it if it isn't the one shown.
	/// @param changes What the update changed; a switch adds the `form` variable's place.
	/// @param full Whether the update is a full one (a revision, a request).
	/// @return Whether it switched: the update must then build everything again (a full pass).
	bool follow(StateChanges& changes, bool full);
	/// After the walk of an update that switched: the focus by id and place among that id's nodes (remembered when the
	/// form shown has no node of it), the scroll positions of the form shown, and Runtime::onFormChanged.
	void afterSwitch();
	/// Listens to another form being shown (after the update that shows it).
	/// @param listener Called with nothing; empty for none.
	void onChanged(std::function<void()> listener) { changed_ = std::move(listener); }

private:
	/// The scroll position of a scrolling panel with an id.
	using Scroll = std::pair<std::string, Vec2>;

	/// The version control that puts the form on the runtime's document.
	/// @return It.
	[[nodiscard]] ComposedVersions& composed() const;
	/// The form whose "when" holds first, in the order written, with what decides it in reads_.
	/// @param forms The "forms" section.
	/// @return Its name; "full" if none holds.
	[[nodiscard]] std::string choose(const json& forms);
	/// Evaluates the "when"s in the order written until one holds, reading what they read into reads_.
	/// @param forms The "forms" section.
	/// @return The name of the first that holds; "full" if none does.
	[[nodiscard]] std::string firstHolding(const json& forms);
	/// Adds to reads_ what the computed values it holds read, and those they read.
	void readThrough();
	/// Whether a change touches what the "when"s read last time.
	/// @param changes The change.
	/// @return true if one of its places overlaps one read, or they read what no change announces.
	[[nodiscard]] bool touched(const StateChanges& changes) const;
	/// Shows another form: keeps the focus's id (still the one a switch before lost, if nothing has the focus since)
	/// and the scroll positions of the form shown, captures the window for Morph, puts the form on the runtime's
	/// document and drops what was compiled for the one before.
	/// @param next The form; "full" for the root.
	void show(const std::string& next);
	/// The form to show now: the picture's while one is drawn, else the pin (dropped if a revision removed its form),
	/// else the first form whose `when` holds, else "full".
	/// @param document The document as composed, without a lens.
	/// @param forms Its "forms" section, or nullptr.
	/// @return The form's name.
	[[nodiscard]] std::string wanted(const json& document, const json* forms);
	/// Marks the `form` variable changed after a switch, and hands what that marks to this update.
	/// @param changes The update's changes: gets what the switch marks.
	void markSwitched(StateChanges& changes);
	/// Keeps the scroll positions of the scrolling panels with an id, for the form shown.
	void keepScrolls();

	ViewEngine& engine_;            ///< The runtime.
	std::string shown_{fullName};   ///< See shown().
	std::string pinned_;            ///< See pinned().
	ReadSet reads_;                 ///< What the "when"s read when they were last evaluated.
	bool dirty_ = false;            ///< A pin asks for the choice at the next update.
	bool picture_ = false;          ///< A picture for a peer is being drawn (beginPicture()).
	std::string forced_;            ///< The form the picture shows; empty for the one the size picks.
	bool quiet_ = false;            ///< The switches are a picture's: to its form, or back after it.
	bool switched_ = false;         ///< The update running switched (afterSwitch() runs).
	std::string focused_;           ///< The id of the node focused before the switch, or empty.
	std::size_t focusedPlace_ = 0;  ///< Its place among the nodes of its id: a repeat's copies share their id.
	bool focusLost_ = false;        ///< The last switch found no node of focused_'s id: the next one looks again.
	json before_;                   ///< The runtime's document before the switch, until it is built (setForm()).
	std::function<void()> changed_; ///< See onChanged().
	std::map<std::string, std::vector<Scroll>, std::less<>> scrolls_; ///< Each form's scroll positions, by id.

	static constexpr std::string_view fullName = "full"; ///< The root's name (fullForm).
};

} // namespace affresco::format
