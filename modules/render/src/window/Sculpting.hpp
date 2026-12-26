#pragma once

/// @file
/// Window::Sculpting: the mode Window::sculpt() runs, and detail::SculptLayer, what it draws above everything a
/// screen draws, below a pick, a choice and the question confirm() asks.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace detail {

/// Where the drop line goes for a place among parts: between the one before and the one after, across the axis.
/// Sculpt's drop line; a drawing's keyboard path shows its place with it too.
/// @param others The parts' rectangles, in order; not empty.
/// @param place The place: an index of @p others, or its size for after the last.
/// @param horizontal Whether they run along x.
/// @return The line, in the parts' units.
[[nodiscard]] Rect dropLineAt(const std::vector<Rect>& others, std::size_t place, bool horizontal);

/// The halo's bar: the part's name and what the person can do to it with a click.
struct SculptBar {
	Rect over{};           ///< The part's box, in window units: the bar sits above it, or below near the top.
	std::string name{};    ///< What it is called.
	bool tucked = false;   ///< It is tucked: the first button brings it back instead of putting it away.
	bool cuttable = false; ///< It can be cut out: the bar offers Cut out.
};

/// Where each part of what sculpting draws goes, in window units.
struct SculptLook {
	std::optional<Rect> halo{};          ///< The halo's part, outlined (where it would land, while placed or resized).
	std::optional<Rect> grip{};          ///< Its grip; none when it can't move, or a handle covers that edge.
	std::vector<Rect> siblings{};        ///< Its siblings, or the parts a drag drops among, faintly outlined.
	std::optional<Rect> dropLine{};      ///< Where a drag would drop it; none when not dragging.
	std::optional<Rect> target{};        ///< An empty part a drag would drop it into, lit; none otherwise.
	std::vector<Rect> handles{};         ///< The resize handles, on the edges whose size the document writes.
	std::vector<unsigned> handleEdges{}; ///< The edges each handle drags (1 left, 2 right, 4 top, 8 bottom).
	std::vector<Rect> guides{};          ///< The lines a placement snapped to.
	std::vector<Rect> painted{};         ///< The eraser's stroke so far, tinted.
	std::optional<SculptBar> bar{};      ///< The halo's bar; none while dragging or with no parent part.
};

/// What sculpting draws: the halo, its grip, its bar, its resize handles, the siblings' outlines, the drop line, the
/// lit target, the snapping guides, the eraser's tint and a note at the bottom. It knows rectangles and text, nothing
/// of what built them, and is never hit: the window lays it out after the tree and draws it, and hit tests never reach
/// it (the window asks barActionAt() for a press on the bar). Main thread only.
class SculptLayer final : public Panel {
public:
	/// The most siblings outlined, and parts tinted: past them, the rest are not drawn (a list of thousands).
	static constexpr std::size_t maxOutlines = 256;

	/// Makes the layer, its parts hidden.
	/// @param color The halo's colour; the siblings' outlines are it at 35%.
	explicit SculptLayer(Color color);
	/// Places the parts over a window; the window lays the layer out next (Window::layoutSculpt()).
	/// @param look Where each goes.
	/// @param note The note at the bottom; empty for none.
	/// @param window The window's size.
	void place(const SculptLook& look, const std::string& note, Vec2 window);
	/// The halo's outline, for tests.
	[[nodiscard]] const Panel& halo() const noexcept { return *halo_; }
	/// The grip, for tests.
	[[nodiscard]] const Panel& grip() const noexcept { return *grip_; }
	/// The halo's bar, for tests.
	[[nodiscard]] const Panel& bar() const noexcept { return *bar_; }
	/// The lit target, for tests.
	[[nodiscard]] const Panel& target() const noexcept { return *target_; }
	/// How many resize handles are shown now.
	[[nodiscard]] std::size_t handled() const noexcept { return handled_; }
	/// How many snapping guides are shown now.
	[[nodiscard]] std::size_t guided() const noexcept { return guided_; }
	/// What a press on the bar does.
	/// @param at Where, in window units.
	/// @param tucked Whether the part is tucked (the first button brings it back).
	/// @return Its action, or std::nullopt off the bar's buttons or while the bar is hidden.
	[[nodiscard]] std::optional<SculptAction> barActionAt(Vec2 at, bool tucked) const;
	/// The drop line, for tests.
	[[nodiscard]] const Panel& dropLine() const noexcept { return *drop_; }
	/// The note, a polite live region, for tests.
	[[nodiscard]] const Label& note() const noexcept { return *note_; }
	/// How many siblings are outlined now.
	[[nodiscard]] std::size_t outlined() const noexcept { return outlined_; }
	/// How many parts are tinted now.
	[[nodiscard]] std::size_t tinted() const noexcept { return tinted_; }

private:
	/// Shows the first rectangles of a pool, making panels as needed, and hides the rest.
	/// @param pool The pool.
	/// @param rects Where they go; at most maxOutlines are shown.
	/// @param make Makes one more panel.
	/// @return How many are shown.
	static std::size_t placePool(std::vector<Panel*>& pool, const std::vector<Rect>& rects,
	                             const std::function<Panel&()>& make);

	Color color_;                 ///< The halo's colour.
	Panel* outlineBox_ = nullptr; ///< Holds the siblings' outlines, below the rest; a child, never null.
	Panel* tintBox_ = nullptr;    ///< Holds the eraser's tints, above the outlines; a child, never null.
	Panel* halo_ = nullptr;       ///< The halo's outline; a child, never null.
	Panel* grip_ = nullptr;       ///< The grip; a child, never null.
	/// Places the bar over its part, or hides it.
	/// @param bar The bar, or std::nullopt to hide it.
	/// @param window The window's size.
	void placeBar(const std::optional<SculptBar>& bar, Vec2 window);

	Panel* drop_ = nullptr;        ///< The drop line; a child, never null.
	Panel* target_ = nullptr;      ///< The lit target; a child, never null.
	Panel* bar_ = nullptr;         ///< The halo's bar; a child, never null.
	Label* name_ = nullptr;        ///< The bar's name of the part; bar_'s child, never null.
	Label* put_ = nullptr;         ///< The bar's Put away (or Bring back); bar_'s child, never null.
	Label* remove_ = nullptr;      ///< The bar's Remove; bar_'s child, never null.
	Label* cut_ = nullptr;         ///< The bar's Cut out; bar_'s child, never null.
	Label* note_ = nullptr;        ///< The note; a child, never null.
	std::vector<Panel*> outlines_; ///< The siblings' outlines made so far; outlineBox_'s children.
	std::vector<Panel*> tints_;    ///< The eraser's tints made so far; tintBox_'s children.
	std::vector<Panel*> handles_;  ///< The resize handles made so far; children.
	std::vector<Panel*> guides_;   ///< The snapping guides made so far; children.
	std::size_t outlined_ = 0;     ///< See outlined().
	std::size_t tinted_ = 0;       ///< See tinted().
	std::size_t handled_ = 0;      ///< See handled().
	std::size_t guided_ = 0;       ///< See guided().
};

} // namespace detail

/// Sculpting, while it is on: the halo's part, its siblings and what it lets the person do, a drag, a placement, a
/// resize or a stroke under way, the gestures still to give, the note, and what it draws.
///
/// Invariants: every Panel* points into the window's tree, and forgetInSculpt() drops it before its panel goes;
/// siblings holds part when it has a parent part, and is empty otherwise. Main thread only.
struct Window::Sculpting {
	std::uint64_t id = 0;                               ///< See Window::sculpt().
	SculptOptions options;                              ///< Which panels are parts.
	std::function<void(const SculptGesture&)> gestured; ///< Gets each gesture.
	Panel* part = nullptr;                              ///< The halo's part, or nullptr.
	Panel* parent = nullptr;                            ///< Its parent part, or nullptr.
	std::vector<Panel*> siblings;                       ///< The parts right below parent, part among them.
	std::uint64_t siblingsOf = 0;                       ///< The tree's generation siblings were found in.
	bool horizontal = true;                             ///< Whether the siblings run along x.
	Panel* pressed = nullptr;                           ///< The part a left press began on, until let go.
	Vec2 pressedAt{};                                   ///< Where that press began.
	bool dragging = false;                              ///< The press moved far enough to be a drag.
	std::optional<std::size_t> drop;                    ///< Where a drag drops: an index of among().
	SculptTraits traits;                                ///< What the halo's part lets the person do.
	std::string kind;                                   ///< What lays out its siblings ("row"), for notes and hops.
	/// What a left press on the halo's part does once it moves.
	enum class Grab : std::uint8_t {
		Move,  ///< It moves among parts: its siblings, or those of another part (into).
		Place, ///< It moves to any spot in its parent (SculptTraits::placed).
		Resize ///< An edge or a corner of it moves (edges).
	};
	Grab grab = Grab::Move;                           ///< What the press under way does.
	unsigned edges = 0;                               ///< Resize: the edges dragged, a bit each (edgeBit()).
	Rect from{};                                      ///< Place and Resize: the part's box at the press.
	std::optional<Rect> preview;                      ///< Place and Resize: where it would land now.
	std::vector<Rect> guides;                         ///< Place: the lines it snapped to.
	bool shift = false;                               ///< Shift is held: no snapping; a corner keeps the ratio.
	Vec2 lastAt{};                                    ///< Where the pointer was last, in window units.
	Panel* into = nullptr;                            ///< The part a drag drops into, when not parent.
	std::vector<Panel*> intoParts;                    ///< The parts right below into, the halo's part not one.
	bool intoHorizontal = true;                       ///< Whether intoParts run along x.
	bool outside = false;                             ///< A drag is past the window's edge: its release cuts out.
	std::vector<std::pair<const Panel*, bool>> holds; ///< Which parts a drag passed over lay out parts (traits).
	bool erasing = false;                             ///< A Shift+press began a stroke, not let go yet.
	std::vector<Panel*> painted;                      ///< The parts the stroke went over, in order.
	std::vector<SculptGesture> pending;               ///< Gestures made, whose callbacks are still to run.
	std::string note;                                 ///< The note shown; empty for none.
	std::uint64_t noteTimer = 0;                      ///< Hides the note, or 0.
	std::unique_ptr<detail::SculptLayer> layer;       ///< What it draws.

	/// The part a panel is or is inside, as options.part says, if shown.
	/// @param panel The panel, or nullptr.
	/// @return The part, or nullptr.
	[[nodiscard]] Panel* partOf(Panel* panel) const;
	/// Puts the halo on a part: finds its parent part, its siblings and their axis.
	/// @param panel The part, or nullptr for none.
	/// @return Whether it changed, so the layer is laid out again.
	bool setPart(Panel* panel);
	/// The siblings but the halo's part: the places a move among them drops between.
	[[nodiscard]] std::vector<Panel*> others() const;
	/// Finds the halo's part's parent and siblings again when the tree changed since (a revision may reorder them
	/// in place), unless a press is under way: its drag counts among what it found.
	/// @param generation The tree's generation now (Window::treeGeneration_).
	void refresh(std::uint64_t generation);
	/// Whether a point is on what the halo draws to be pressed (its bar, grip or handles), which lie partly outside
	/// its part: the pointer going there keeps the halo where it is.
	/// @param at The point, in window units.
	/// @return true if it is.
	[[nodiscard]] bool onHalo(Vec2 at) const;
	/// The parts a drag drops among now: intoParts with an into, others() without.
	[[nodiscard]] std::vector<Panel*> among() const;
	/// What a part lets the person do (options.traits).
	/// @param panel The part.
	/// @return Its traits; with no options.traits, none but moving among its siblings, tucking and removing.
	[[nodiscard]] SculptTraits traitsOf(Panel& panel) const;
	/// The nearest part above a panel.
	/// @param panel The panel.
	/// @return It, or nullptr for none.
	[[nodiscard]] Panel* partAbove(const Panel& panel) const;
	/// Whether a part lays out parts, a drag can drop into (SculptTraits::holds); told once per drag.
	/// @param panel The part.
	/// @return true if so.
	bool holdsParts(Panel& panel);
	/// The part a drag over a panel drops into: the nearest part above it that lays out parts, neither the halo's
	/// part nor inside it.
	/// @param hit The panel under the pointer, or nullptr.
	/// @return It, or parent when none is (the drag drops among the siblings).
	[[nodiscard]] Panel* containerAt(Panel* hit);
	/// Sets the part a drag drops into, and the parts right below it.
	/// @param container The part; parent (or nullptr) for among the siblings.
	void setInto(Panel* container);
	/// The part's box relative to its parent panel, and that panel's size.
	/// @param box The box, in window units.
	/// @return The box from the parent panel's top-left corner, and the room.
	[[nodiscard]] std::pair<Rect, Vec2> relative(const Rect& box) const;
	/// Where a placement lands: moved by the pointer's travel, snapped unless Shift is held.
	/// @param travel How far the pointer moved since the press.
	void place(Vec2 travel);
	/// Where a resize lands: the dragged edges moved by the pointer's travel; a corner keeps the ratio with Shift.
	/// @param travel How far the pointer moved since the press.
	void resize(Vec2 travel);
	/// The resize handles of the halo's part, where its traits let it be resized.
	/// @return Each handle's rectangle and the edges it drags (edgeBit()).
	[[nodiscard]] std::vector<std::pair<Rect, unsigned>> handles() const;
	/// The part after the halo's parent in tree order that lays out parts of the same kind, or before it, and that is
	/// neither the halo's part, inside it, nor above it: where Alt+Shift with an arrow moves it.
	/// @param root The window's root.
	/// @param forward Whether after.
	/// @return It, or nullptr for none.
	[[nodiscard]] Panel* hop(Panel& root, bool forward);
	/// Where the halo's part is among its siblings.
	/// @return Its index in siblings, or std::nullopt with no parent part.
	[[nodiscard]] std::optional<std::size_t> index() const;
	/// Where each part of the layer goes now.
	[[nodiscard]] detail::SculptLook look() const;
	/// What the layer shows while the eraser's stroke is under way: the parts painted.
	[[nodiscard]] detail::SculptLook stroke() const;
	/// Adds the parts the halo's are outlined among to what the layer shows: its siblings, or while a drag moves it
	/// the parts it drops among, with the drop line or the empty part it drops into.
	/// @param drawn What the layer shows, added to.
	void lookAmong(detail::SculptLook& drawn) const;
	/// Drops a drag or a stroke under way.
	void cancel();
	/// The parts a stroke tucks: those painted, in tree order, without the top part and without a part painted
	/// inside another.
	/// @param root The window's root.
	/// @param stroke The parts the stroke went over.
	/// @return Them.
	[[nodiscard]] std::vector<Panel*> tucked(Panel& root, std::vector<Panel*> stroke) const;
	/// The part after the halo's in tree order, or before it, round the ends.
	/// @param root The window's root.
	/// @param forward Whether after.
	/// @return It, or nullptr with no part.
	[[nodiscard]] Panel* cycled(Panel& root, bool forward) const;
	/// The place Alt with an arrow moves the halo's part to.
	/// @param key The key.
	/// @param mods Its modifiers.
	/// @return An index of others(), or std::nullopt when the key moves nothing or the part is at that end.
	[[nodiscard]] std::optional<std::size_t> stepped(Key key, Mods mods) const;
	/// The move of the halo's part to a place among the parts a drag drops among (among()).
	/// @param place An index of among(), or its size for after the last.
	/// @return The gesture.
	[[nodiscard]] SculptGesture movedTo(std::size_t place) const;
	/// What the halo's siblings are called in a note: its kind, else "row" or "column" by their axis.
	[[nodiscard]] std::string kindWord() const;
};

} // namespace affresco
