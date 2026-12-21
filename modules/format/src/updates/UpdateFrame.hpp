#pragma once

/// @file
/// format::UpdateFrame: what an update does around the walk over the panels, before it (the morph's capture, the
/// screen, the window, the theme, the locale, the default font, the icon) and after it (watches, the title, the menu
/// bar, the focus ring, the morph's timing, onUpdated), each part only when what it read changed.

#include "Reads.hpp"
#include "Tracker.hpp"

#include "affresco/render/Morph.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco::format {

struct Engine;

/// The work of an update that isn't the walk over the panels. The window-wide values (the theme, the locale,
/// the icon, the title, the menu bar, the focus ring) are readers of the Tracker: each is evaluated again only when a
/// place it read changed, or on a change of everything.
///
/// It also decides when the window's Morph captures what it shows (Morph::capture()): once, before the panels
/// change, for the strongest cause asked for since the update before (requestMorph()), or as the theme or the locale
/// changes. Never on the first build, without a window, with Morph off, or while handlers are suspended (a picture's
/// preview flips, verify mode's full pass), and at most once until the window has run its deferred tasks, which it
/// does before it lays the change out: a theme or a locale that changes in the meantime only makes that morph the
/// window's cross-fade.
///
/// Invariants: begin() and end() run once per update, around Reconciler::updateRoot(); the window it keeps is the one
/// the last begin() saw; each part's reads are those of its last evaluation. The theme, the locale and the icon are
/// evaluated as the tracker runs them, before the walk; the title, the menu bar and the focus ring after it, in end().
/// Callers: the reconciler (begin(), end()), the `context` and `keybindings` variables (contextBuilt(), keysBuilt()),
/// Runtime (lastChanges()), and what asks for a morph (requestMorph(), requestOwnMorph(), countMorphAll()). Main thread
/// only.
class UpdateFrame {
public:
	/// The frame of an engine's updates, its parts added to the engine's tracker.
	/// @param engine The runtime, its tracker built; outlives this object.
	explicit UpdateFrame(Engine& engine);
	/// Takes its parts out of the tracker.
	~UpdateFrame();
	UpdateFrame(const UpdateFrame&) = delete;
	UpdateFrame& operator=(const UpdateFrame&) = delete;
	UpdateFrame(UpdateFrame&&) = delete;
	UpdateFrame& operator=(UpdateFrame&&) = delete;

	/// Before the walk: keeps the screen an outlet shows, marks the window changed if it did, makes the globals
	/// and built variables stale on a change of everything, and gives the window its default font.
	/// @param changes What changed since the last update; what begin() marks joins them.
	/// @return Whether the window's size, scale, colour scheme or other values changed since the update before (not
	/// on the first).
	bool begin(StateChanges& changes);
	/// After the walk: runs the "watch" handlers whose values changed, shows the title, the menu bar and the
	/// focus ring if what they read changed, marks the `keybindings` and `context` variables changed if the panels
	/// they were built from did, and tells the application (Runtime::onUpdated).
	/// @param changes What changed in the update.
	/// @param full Whether the walk visited everything.
	void end(const StateChanges& changes, bool full);

	/// The places the last update changed.
	/// @return They, or nullopt if it may have changed anything (a full update).
	[[nodiscard]] std::optional<std::span<const std::string>> lastChanges() const noexcept;
	/// Asks for a morph of the next update's change: the update captures what the window shows before it changes
	/// anything. Requests before one update become one capture, for the strongest cause (a revision first).
	/// @param cause Why the panels are about to change.
	void requestMorph(MorphCause cause) noexcept;
	/// Has the window's Morph capture what it shows now, for a change decided inside an update after begin(), before
	/// the panels change (a form switched by the window's size): as a request before the update would.
	/// @param cause Why the panels are about to change.
	void captureNow(MorphCause cause) { captureMorph(cause); }
	/// As requestMorph(), for the app's own changes (its state, navigation): only while a panel says `morph: "all"`,
	/// so that an app without one pays nothing.
	/// @param cause MorphCause::State or MorphCause::Navigation.
	void requestOwnMorph(MorphCause cause) noexcept {
		if(morphAllPanels_ != 0U) requestMorph(cause);
	}
	/// Follows how many panels say `morph: "all"`, as a panel's policy changes or the panel goes away.
	/// @param before Whether the panel said it.
	/// @param after Whether it says it now.
	void countMorphAll(bool before, bool after) noexcept;

	/// The `keybindings` variable was built from the panels as they are now.
	/// @param fingerprint keysFingerprint() of those panels.
	void keysBuilt(std::size_t fingerprint) noexcept { keysBuiltFrom_ = fingerprint; }
	/// The `context` variable was built from the panels as they are now.
	/// @param overlay Whether an overlay was shown.
	void contextBuilt(bool overlay) noexcept { overlayBuiltFrom_ = overlay; }

private:
	/// A window-wide value read outside the panels.
	enum class Part : std::uint8_t { Theme, Locale, Icon, Title, MenuBar, FocusRing };
	/// How many parts there are.
	static constexpr std::size_t partCount = 6;

	/// One part as a reader of the tracker.
	class PartReader final : public Reader {
	public:
		/// A part of a frame.
		/// @param owner The frame.
		/// @param part The part.
		PartReader(UpdateFrame& owner, Part part) noexcept : frame_(owner), part_(part) {}
		/// Evaluates the part (the theme, the locale, the icon), or has end() do it (the others).
		/// @param changes The changes of the update running.
		void update(const StateChanges& changes) override;
		/// Its order: the parts' order, after the variables marks reach.
		/// @return The order.
		[[nodiscard]] std::uint64_t order() const noexcept override { return static_cast<std::uint64_t>(part_) + 1u; }
		/// Its name, for errors.
		/// @return The name.
		[[nodiscard]] std::string name() const override;

		ReaderId id = 0;  ///< Its handle in the tracker.
		bool due = false; ///< Whether end() evaluates it.

	private:
		UpdateFrame& frame_; ///< The frame.
		Part part_;          ///< The part.
	};

	/// Evaluates a part, recording what it reads in the tracker.
	/// @param part The part.
	/// @throws DocumentError If the icon can't be shown (the revision is refused, as an image node's would be).
	void evaluate(Part part);
	/// Marks `keybindings` and `context` changed if the panels they were built from changed since, and asks
	/// for an update then.
	void checkPanels();
	/// Has the window's Morph capture what it shows, unless a capture can't be right now (see the class). After a
	/// capture, until the window runs its tasks, only a theme or a locale that the change switched (a revision, a state
	/// step or a navigation) names the cause again (Morph::capture()).
	/// @param cause Why the panels are about to change; std::nullopt for no morph.
	void captureMorph(std::optional<MorphCause> cause);
	/// Gives the window's Morph the document's timing (the token `kit.morphMs`) when its looks changed since it last
	/// did; nothing while Morph is off, so an app without it reads no token.
	void followMorphTiming();
	/// Gives the window the document's light (the tokens `kit.lightAngle`, `kit.lightHeight` and `kit.lightWarmth`)
	/// when its looks changed since it last did.
	void followLight();

	Engine& engine_;                                         ///< The runtime.
	std::array<std::optional<PartReader>, partCount> parts_; ///< The parts, by Part.
	std::string window_;                                     ///< The window's values last seen.
	std::vector<std::string> lastChanges_;                   ///< See lastChanges().
	bool lastAll_ = true;                                    ///< lastChanges() is everything.
	std::size_t keysBuiltFrom_ = 0;                          ///< See keysBuilt().
	bool overlayBuiltFrom_ = false;                          ///< See contextBuilt().
	std::size_t records_ = 0;                                ///< The records there were at the last end().
	std::optional<MorphCause> pendingMorph_;                 ///< See requestMorph(): taken by the next begin().
	std::size_t morphAllPanels_ = 0;                         ///< See countMorphAll().
	std::uint64_t morphLooks_ = 0;                           ///< DocumentContext::looks() its timing was read at.
	std::uint64_t lightLooks_ = 0;                           ///< DocumentContext::looks() its light was read at.
	std::optional<MorphCause> morphCaptured_{};              ///< Captured, why: the window hasn't run its tasks since.
	bool built_ = false;                                     ///< An update ended: the first build is over.
};

} // namespace affresco::format
