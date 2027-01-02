#pragma once

/// @file
/// Morph: every change to a window's tree animates by itself (moved parts fly, new parts grow in, removed parts
/// dissolve, changed text cross-fades), as a picture only: layout, hit-testing and focus never see it.

#include "affresco/render/Color.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Momentum.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace affresco {

class Window;

/// Whether an Application's windows morph (ApplicationOptions::morph, the environment variable AFFRESCOUI_MORPH).
enum class MorphMode {
	Auto, ///< On for windows shown on screen; off for hidden and headless windows.
	On,   ///< On for every window the Application opens.
	Off   ///< Off for every window the Application opens.
};

/// What a part lets animate: the `morph` key of a node (Panel::setMorphPolicy()).
enum class MorphPolicy : std::uint8_t {
	Inherit, ///< No `morph` key: as its nearest ancestor that has one says, else Changes.
	Off,     ///< `false`: it never animates by itself; it moves with its parent.
	Changes, ///< `true`: changes to the document and to the appearance (theme, locale) animate.
	All      ///< `"all"`: the app's own changes (its state, navigation) animate too.
};

/// Why a morph was requested (Morph::capture()).
enum class MorphCause : std::uint8_t {
	Revision,   ///< The document changed: a revision, a proposal accepted, an edit, an undo, a restore.
	Appearance, ///< The theme or the locale changed.
	State,      ///< The app's own state changed.
	Navigation, ///< The app navigated to another screen.
	Scrub,      ///< A person moves through the history: progress comes from outside (Morph::hold()).
	Lens,       ///< A person chose another lens for a collection: always animates, whatever its parts' policies.
	Form,       ///< Another form of the app is shown (its size, the person's pin): always animates, as Lens does.
	Drop        ///< A part with momentum was dropped: animates whatever the parts' policies, as Lens does.
};

/// How a tween's progress follows time.
enum class MorphEasing : std::uint8_t {
	Settle, ///< Eases out with an overshoot of about 4%, then settles: for parts that move or resize.
	Out,    ///< Eases out: for fades and colours.
	InOut,  ///< Eases in, then out.
	Linear  ///< Constant speed.
};

/// How long a window's morphs take and how movers ease (Morph::setTiming()).
struct MorphTiming {
	int ms = 260;                             ///< Duration in milliseconds, 0 to 2,000 (the token `kit.morphMs`).
	MorphEasing easing = MorphEasing::Settle; ///< The movers' curve; fades and colours ease Out.
};

/// A part's own timing, from the object form of its `morph` key: what it gives, while the window's timing
/// (MorphTiming) and the curve of each kind of tween decide the rest.
struct MorphTimingOverride {
	std::optional<std::uint16_t> ms{};   ///< Duration in milliseconds, 0 to 2,000; std::nullopt: the window's.
	std::optional<MorphEasing> easing{}; ///< The curve of every tween of the part; std::nullopt: by kind.
	/// The part's spring: its moves follow the spring of that momentum instead of the timing, so they last as long as
	/// the spring takes to settle (at most 2 s: a slower spring is stiffened); its fades keep the timing.
	/// std::nullopt: its own momentum's (Panel::momentum()), else its ancestors' spring, else none.
	std::optional<Momentum> spring{};
	/// Whether it overrides nothing.
	[[nodiscard]] bool empty() const noexcept { return !ms && !easing && !spring; }
	/// Equal when every member is equal.
	friend bool operator==(const MorphTimingOverride&, const MorphTimingOverride&) = default;
};

/// What a window's Morph did since its statistics were last reset: the tests' exact proof.
struct MorphStatistics {
	std::uint64_t captures = 0;     ///< Snapshots taken before a change (Morph::capture()).
	std::uint64_t morphs = 0;       ///< Morphs started.
	std::uint64_t participants = 0; ///< Parts that took part, over every morph.
	std::uint64_t movers = 0;       ///< Parts that moved or resized.
	std::uint64_t flights = 0;      ///< Movers that changed parent, drawn above the rest.
	std::uint64_t enters = 0;       ///< New parts that grew in.
	std::uint64_t exits = 0;        ///< Removed parts that dissolved.
	std::uint64_t textFades = 0;    ///< Texts that cross-faded.
	std::uint64_t lookBlends = 0;   ///< Colours, radii or border widths that blended.
	std::uint64_t crossFades = 0;   ///< Whole-window cross-fades.
	std::uint64_t frames = 0;       ///< Frames drawn while a morph ran.
	std::uint64_t skipped = 0;      ///< Changes captured that didn't morph (first build, scale changed, ...).
	/// Parts whose backdrop changed, cross-faded from their before picture.
	std::uint64_t backdropFades = 0;
	/// Movers that followed their momentum's spring (MorphTimingOverride::spring, Panel::momentum()) instead of a
	/// curve.
	std::uint64_t springs = 0;
};

/// How a panel is drawn while a morph runs, instead of as laid out: a picture only, which layout and
/// hit-testing never read (Panel::presentation()).
struct Presentation {
	float dx = 0.0f;                    ///< Horizontal offset of the panel and its subtree, in window units.
	float dy = 0.0f;                    ///< Vertical offset of the panel and its subtree, in window units.
	std::optional<Rect> box{};          ///< The rectangle its own paint fills while its size tweens.
	float alpha = 1.0f;                 ///< Opacity multiplied into the subtree's.
	std::optional<Color> background{};  ///< Its background colour, blending.
	std::optional<Color> foreground{};  ///< Its text colour, blending.
	std::optional<Color> border{};      ///< Its border colour, blending.
	std::optional<float> radius{};      ///< Its corner radius, blending.
	std::optional<float> borderWidth{}; ///< Its border width, blending.
	bool flight = false;                ///< Drawn after the rest of the tree, clipped to the window only.
	/// Whether it changes nothing: the panel is drawn as laid out.
	[[nodiscard]] bool idle() const noexcept {
		return dx == 0.0f && dy == 0.0f && !box && alpha == 1.0f && !background && !foreground && !border && !radius &&
		       !borderWidth && !flight;
	}
};

/// A rectangle of the picture shown before a change, drawn while a morph runs: a removed part dissolving, a
/// text's old words fading, or the whole window cross-fading.
struct Ghost {
	Rect from{};        ///< Where it is in the before picture, in window units.
	Rect at{};          ///< Where it is drawn now, in window units.
	float alpha = 1.0f; ///< Its opacity now.
	bool flight = true; ///< Drawn after the rest of the frame, overlays included, clipped to the window only.
};

/// A window's Morph controller (Window::morph()): it captures the tree before a change, plans the tweens after
/// the layout that follows, and runs them until they settle. It is a picture only: when it settles, the frame
/// equals the frame drawn with Morph off.
///
/// Belongs to one Window and runs on its thread (the main thread).
class Morph {
public:
	/// Creates the controller of a window, off.
	/// @param window The window; it owns the controller, which never outlives it.
	explicit Morph(Window& window);
	/// Stops any morph.
	~Morph();

	Morph(const Morph&) = delete;
	Morph& operator=(const Morph&) = delete;
	Morph(Morph&&) = delete;
	Morph& operator=(Morph&&) = delete;

	/// Turns Morph on or off for the window. Turning it off settles a morph that runs.
	/// @param enabled true to turn it on.
	void setEnabled(bool enabled);
	/// Whether Morph is on for the window.
	[[nodiscard]] bool enabled() const noexcept;

	/// Sets how long morphs take and how movers ease (the token `kit.morphMs`).
	/// @param timing The timing; its duration is bounded to 0 to 2,000 ms.
	void setTiming(MorphTiming timing);
	/// How long morphs take and how movers ease.
	[[nodiscard]] MorphTiming timing() const noexcept;

	/// Records what the window shows, before its tree changes. Call it before the change; afterLayout() plans
	/// the morph once the change is laid out. A second capture before that layout keeps the first record, and may
	/// widen its cause: an Appearance cause replaces any other but Scrub, so a theme that a revision or the app's own
	/// change switched still cross-fades the window; and a Revision, Lens or Form cause replaces a State or
	/// Navigation one, so a form that the app's own change switched still flies every part.
	/// @param cause Why the tree is about to change.
	void capture(MorphCause cause);
	/// Makes the parts that enter in the next morph grow from an area rather than from their own centre: a change
	/// that answers a drawing grows from where it was drawn (Window::sketch()). They move and grow from it to their
	/// place, with no fade, and what is inside them rides with them. It holds for the next morph only (planned or
	/// skipped). A picture only: the settled frame is the same.
	/// @param area The area, in window units; nullopt for their own centres again.
	void growFrom(std::optional<Rect> area);
	/// Plans a morph from the last capture, once the window has laid the change out (Window calls it after
	/// each layout pass). Returns at once when nothing was captured.
	void afterLayout();

	/// Whether a morph runs (or is held).
	[[nodiscard]] bool running() const noexcept;
	/// Ends a morph at once: every presentation and ghost cleared, as when it settles by itself.
	void settle();

	/// Holds the morph that runs: from now on its progress comes from setProgress(), not the clock.
	void hold();
	/// Sets a held morph's progress.
	/// @param progress From 0 (the picture before) to 1 (settled).
	void setProgress(double progress);
	/// Lets a held morph run on the clock again, from where it is.
	void release();

	/// What Morph did since the statistics were last reset.
	[[nodiscard]] const MorphStatistics& statistics() const noexcept;
	/// Sets every counter of statistics() to 0.
	void resetStatistics() noexcept;

	/// The ghosts to draw now, in drawing order.
	[[nodiscard]] const std::vector<Ghost>& ghosts() const noexcept;

	/// Whether the next frame must keep a copy of the picture shown before it (the before picture the ghosts
	/// sample), taken before it draws.
	[[nodiscard]] bool wantsBeforePicture() const noexcept;
	/// Tells the controller the renderer took the before picture.
	void beforePictureTaken();

private:
	struct Impl;                 ///< Its state (src/morph/).
	std::unique_ptr<Impl> impl_; ///< Never null.
};

} // namespace affresco
