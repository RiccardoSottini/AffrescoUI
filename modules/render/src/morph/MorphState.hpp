#pragma once

/// @file
/// Morph::Impl: the controller's state, shared by its files. MorphCapture.cpp records the tree by morph key,
/// MorphPlan.cpp matches the two records and plans the tweens, and MorphTick.cpp runs them until they settle.

#include "affresco/render/Morph.hpp"
#include "physics/Spring.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace affresco {

class Panel;

namespace detail {

/// No index: no parent, no match, no entry.
inline constexpr std::uint32_t noIndex = std::numeric_limits<std::uint32_t>::max();

/// More parts than this cross-fade the whole window instead (D12).
inline constexpr std::uint64_t mostParticipants = 1500;

/// What a look blend tweens: a panel's colours, radius and border width.
struct MorphLook {
	Color background{};       ///< Panel::color().
	Color foreground{};       ///< Label::textColor(); black for a panel without text.
	Color border{};           ///< Panel::borderColor().
	float radius = 0.0f;      ///< The corners' radius, when they share one (evenRadius).
	float borderWidth = 0.0f; ///< Panel::borderWidth().
	bool evenRadius = true;   ///< Whether every corner has the same radius: only then does the radius blend.
};

/// What a tween changes: the bits of MorphRecord::kinds and MorphEntry::kinds.
struct MorphKind {
	static constexpr std::uint8_t moves = 1U << 0U;        ///< It moves or resizes (a mover).
	static constexpr std::uint8_t flies = 1U << 1U;        ///< It changed parent: drawn above the rest (a flight).
	static constexpr std::uint8_t enters = 1U << 2U;       ///< It is new: it fades in and grows from 0.92.
	static constexpr std::uint8_t entersInside = 1U << 3U; ///< In an enter: moves towards its centre as it grows.
	static constexpr std::uint8_t fadesText = 1U << 4U;    ///< Its text changed: the old words fade out over it.
	static constexpr std::uint8_t blendsLook = 1U << 5U;   ///< A colour, radius, border width or opacity changed.
	static constexpr std::uint8_t exits = 1U << 6U;        ///< Gone (side before): a ghost dissolves where it was.
	/// Its backdrop changed: its before picture fades out over it, as old words do.
	static constexpr std::uint8_t fadesBackdrop = 1U << 7U;
	/// The kinds that fade the part in over a ghost of its before picture.
	static constexpr std::uint8_t fadesOver = fadesText | fadesBackdrop;
	/// The kinds that make a part a participant.
	static constexpr std::uint8_t participating = moves | enters | fadesText | blendsLook | exits | fadesBackdrop;
};

/// A panel as one side of a change shows it: recorded before (capture) and after (the next layout).
struct MorphRecord {
	Panel* panel = nullptr;          ///< The panel; read only on the side after (the side before may be gone).
	std::uint64_t key = 0;           ///< Panel::morphKey(), never 0.
	std::uint64_t parentKey = 0;     ///< The key of the nearest recorded ancestor; 0 for none.
	std::uint64_t itemKey = 0;       ///< Panel::itemKey(): what a lens's change matches it by, when its key isn't; 0.
	std::uint32_t parent = noIndex;  ///< The nearest recorded ancestor's record.
	std::uint32_t match = noIndex;   ///< The other side's record of the same key, when both sides have one.
	std::uint32_t entry = noIndex;   ///< After: its entry in the plan.
	std::uint32_t moving = noIndex;  ///< After: the record of its nearest ancestor that moves.
	std::uint32_t carrier = noIndex; ///< After: the entry of its nearest ancestor that has one.
	Rect drawn{};                    ///< Where its paint is: its frame, or as drawn (box and offsets) mid-morph.
	Rect bounds{};                   ///< Its visible area, moved as drawn mid-morph.
	MorphLook look{};                ///< Its colours, radius and border width, as drawn.
	float alpha = 1.0f;              ///< Its opacity, as drawn.
	std::uint64_t text = 0;          ///< A hash of a label's text and icon; 0 for a panel without text.
	std::uint64_t backdrop = 0;      ///< A hash of its backdrop (Panel::backdrop()); 0 for a panel without one.
	MorphTimingOverride timing{};    ///< Its timing, each part inherited from the nearest ancestor that gives it.
	MorphPolicy policy = MorphPolicy::Changes; ///< Its policy, inherited; never Inherit.
	std::uint8_t kinds = 0;                    ///< What the plan does with it (MorphKind bits).
	bool duplicate = false;                    ///< Its key is on two panels of its side: it is never matched.
	bool absent = true;                        ///< Its key isn't on the other side at all.
	bool inFlight = false;                     ///< Before: a running morph drew it away from its layout.
};

/// One side of a change: its panels by morph key, in tree order (a parent before its children).
struct MorphSide {
	std::vector<MorphRecord> records{};                           ///< The panels.
	std::vector<std::pair<std::uint64_t, std::uint32_t>> byKey{}; ///< (key, record), sorted by key.
	/// Empties it, keeping its memory.
	void clear() noexcept {
		records.clear();
		byKey.clear();
	}
	/// Sorts the keys and marks the records whose key is on two panels.
	void index();
	/// Finds a key.
	/// @param key The key.
	/// @return Its records, empty when the key isn't there, two or more when it is a duplicate.
	[[nodiscard]] std::span<const std::pair<std::uint64_t, std::uint32_t>> find(std::uint64_t key) const noexcept;
};

/// One panel's tweens, planned after a change and set on it at each tick.
struct MorphEntry {
	Panel* panel = nullptr;          ///< The panel; nullptr once it left the tree (relink()).
	std::uint64_t key = 0;           ///< Its key: a panel found again by relink() must still have it.
	std::uint32_t carrier = noIndex; ///< The entry of its nearest ancestor that has one: its offsets add up.
	std::uint32_t enter = noIndex;   ///< For a child of an enter: the enter's entry.
	Rect from{};                     ///< Where it was drawn before.
	Rect to{};                       ///< Its frame now.
	MorphLook lookFrom{};            ///< Its look before.
	MorphLook lookTo{};              ///< Its look now.
	float alphaFrom = 1.0f;          ///< Its opacity before, as a share of its opacity now (0 to 1).
	double ms = 0.0;                 ///< How long its fades and blends take, and its moves without a spring.
	double moveMs = 0.0;             ///< How long its moves take: ms, or its spring's settling time.
	std::optional<Spring> spring{};  ///< Its momentum's spring, which its moves follow instead of moveEasing.
	MorphEasing moveEasing = MorphEasing::Settle; ///< The curve of its moves.
	MorphEasing fadeEasing = MorphEasing::Out;    ///< The curve of its fades and blends.
	std::uint8_t kinds = 0;                       ///< What it does (MorphKind bits).
	Vec2 total{};       ///< Now: the sum of its offset and its ancestors', which its children's offsets build on.
	float scale = 1.0f; ///< Now, for an enter: its scale.
};

/// One ghost's tween.
struct MorphGhostPlan {
	double ms = 0.0;                       ///< How long it takes to dissolve.
	MorphEasing easing = MorphEasing::Out; ///< Its curve.
	std::uint32_t entry = noIndex;         ///< For a text fade: the entry it moves with.
};

} // namespace detail

/// The controller's state (Morph.hpp). Belongs to one Window and runs on its thread.
struct Morph::Impl {
	/// Starts off, for a window.
	/// @param owner The window.
	explicit Impl(Window& owner) noexcept : window(owner) {}
	/// Cancels the timer, whose task points here.
	~Impl();
	Impl(const Impl&) = delete;
	Impl& operator=(const Impl&) = delete;
	Impl(Impl&&) = delete;
	Impl& operator=(Impl&&) = delete;

	/* MorphCapture.cpp */

	/// See Morph::capture().
	/// @param why Why the tree is about to change.
	void capture(MorphCause why);
	/// Records the panels of the window that are shown, by key.
	/// @param side Where to record them; emptied first.
	/// @param presented true to record them as drawn now (a morph in flight), false as laid out.
	/// @param input A panel whose subtree isn't recorded (a focused text input), or nullptr.
	/// @param carried Another one (the part a drag carries, Carry::part()), or nullptr.
	void recordSide(detail::MorphSide& side, bool presented, const Panel* input, const Panel* carried);
	/// The window's focused panel when it takes typed text (a text field or an editor), else nullptr.
	[[nodiscard]] const Panel* focusedInput() const noexcept;
	/// The part the window's carry carries (Carry::part()), which a morph leaves to it, else nullptr.
	[[nodiscard]] const Panel* carriedPart() const noexcept;

	/* MorphPlan.cpp */

	/// See Morph::afterLayout().
	void afterLayout();
	/// Whether the window's size or content scale changed since the capture: its picture no longer fits.
	/// @return true if so.
	[[nodiscard]] bool resized() const noexcept;
	/// Whether a part with a policy takes part in a change of the captured cause.
	/// @param policy The part's policy, as captured.
	/// @return true if it does.
	[[nodiscard]] bool allows(MorphPolicy policy) const noexcept;
	/// Matches the records of the two sides by key; for a lens's change, the parts left by their item key too.
	void match();
	/// Decides what each part does, and counts the parts that take part.
	/// @return How many take part.
	[[nodiscard]] std::uint64_t classify();
	/// Decides what one panel that is on both sides does.
	/// @param record Its record after the change.
	/// @param old Its record before.
	void classifyKept(detail::MorphRecord& record, const detail::MorphRecord& old);
	/// Decides what one panel that is new does.
	/// @param record Its record.
	void classifyNew(detail::MorphRecord& record);
	/// Marks the topmost panels of each removed subtree that dissolve.
	/// @return How many.
	[[nodiscard]] std::uint64_t classifyGone();
	/// Builds the tweens of every part, and the ghosts.
	void buildEntries();
	/// Builds one part's tween.
	/// @param record Its record after the change.
	/// @return The tween.
	[[nodiscard]] detail::MorphEntry entryOf(const detail::MorphRecord& record) const;
	/// Sets the duration and the curves of a part's tweens.
	/// @param own The part's captured timing.
	/// @param entry Its tween.
	void timeEntry(const MorphTimingOverride& own, detail::MorphEntry& entry) const noexcept;
	/// Counts a planned part in the statistics.
	/// @param kinds What it does (MorphKind bits).
	/// @param entry Its tween, timed.
	void count(std::uint8_t kinds, const detail::MorphEntry& entry) noexcept;
	/// Plans one ghost of the whole window, instead of a tween per part.
	void planCrossFade();
	/// Counts the morph that starts, and runs it from its change: what time has passed since is already flown.
	void start();
	/// Gives up the capture: the change doesn't morph.
	void skip();

	/* MorphTick.cpp */

	/// Sets every presentation and ghost for a time since the start.
	/// @param elapsedMs Milliseconds since the start.
	void apply(double elapsedMs);
	/// Sets one entry's presentation.
	/// @param entry The entry.
	/// @param elapsedMs Milliseconds since the start.
	void applyEntry(detail::MorphEntry& entry, double elapsedMs);
	/// Sets the ghosts' alpha and places.
	/// @param elapsedMs Milliseconds since the start.
	void applyGhosts(double elapsedMs);
	/// One tick of the timer: the next frame of the morph, or its end.
	void tick();
	/// Sets the timer for the next tick.
	void arm();
	/// Cancels the timer.
	void disarm() noexcept;
	/// Ends the morph: every presentation and ghost cleared, the timer stopped, one frame requested.
	void finish();
	/// Clears every presentation the morph set.
	void clearPresentations();
	/// Gives up the entry of a part a drag carries now, whose presentation is the carry's from now on.
	void leaveCarried() noexcept;
	/// After the tree changed (panels came, went or moved): forgets the entries' panels that are no longer in it.
	void relink();
	/// How far the morph is, from the clock or the scrub.
	/// @return Milliseconds since the start.
	[[nodiscard]] double elapsed() const noexcept;

	Window& window;               ///< The window that owns the controller.
	bool enabled = false;         ///< See Morph::enabled().
	MorphTiming timing{};         ///< See Morph::timing().
	MorphStatistics statistics{}; ///< See Morph::statistics().
	std::vector<Ghost> ghosts{};  ///< See Morph::ghosts().

	/* The capture */
	bool pending = false;                    ///< A capture waits for the next layout.
	MorphCause cause = MorphCause::Revision; ///< Why (the pending capture's).
	bool wantsPicture = false;               ///< See Morph::wantsBeforePicture().
	float capturedScale = 1.0f;              ///< The window's content scale at the capture.
	int capturedWidth = 0;                   ///< The window's width at the capture.
	int capturedHeight = 0;                  ///< The window's height at the capture.
	double capturedSeconds = 0.0;            ///< The clock at the capture: when the change came, the flight's start.
	std::uint64_t skippedKey = 0;            ///< The key of the focused text input at the capture; 0 for none.
	std::uint64_t carriedKey = 0;            ///< The key of the part carried at the capture; 0 for none.
	std::optional<Rect> growArea{}; ///< See Morph::growFrom(); cleared when the next morph starts or is skipped.
	detail::MorphSide previous{};   ///< The panels before the change.
	detail::MorphSide current{};    ///< The panels after it.

	/* The morph */
	bool active = false;                              ///< A morph runs or is held (Morph::running()).
	bool held = false;                                ///< Progress comes from setProgress() (Morph::hold()).
	double heldProgress = 0.0;                        ///< setProgress()'s progress, 0 to 1.
	double startSeconds = 0.0;                        ///< The clock the flight runs from: its change's.
	double longestMs = 0.0;                           ///< The longest tween: the morph ends then.
	std::uint64_t timer = 0;                          ///< The tick's timer; 0 for none.
	std::uint64_t generation = 0;                     ///< The window's tree generation the entries' panels are from.
	std::vector<detail::MorphEntry> entries{};        ///< The parts' tweens, in tree order.
	std::vector<detail::MorphGhostPlan> ghostPlans{}; ///< The ghosts' tweens, as ghosts.
	std::vector<const Panel*> links{}; ///< relink()'s panels that have a presentation, kept for its memory.
};

} // namespace affresco
