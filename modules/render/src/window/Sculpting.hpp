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

/// Where each part of what sculpting draws goes, in window units.
struct SculptLook {
	std::optional<Rect> halo{};     ///< The halo's part, outlined; none for no halo.
	std::optional<Rect> grip{};     ///< Its grip; none when it can't move.
	std::vector<Rect> siblings{};   ///< Its siblings, faintly outlined.
	std::optional<Rect> dropLine{}; ///< Where a drag would drop it; none when not dragging.
	std::vector<Rect> painted{};    ///< The eraser's stroke so far, tinted.
};

/// What sculpting draws: the halo, its grip, the siblings' outlines, the drop line, the eraser's tint and a note at
/// the bottom. It knows rectangles and text, nothing of what built them, and is never hit: the window lays it out
/// after the tree and draws it, and hit tests never reach it. Main thread only.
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

	Color color_;                  ///< The halo's colour.
	Panel* outlineBox_ = nullptr;  ///< Holds the siblings' outlines, below the rest; a child, never null.
	Panel* tintBox_ = nullptr;     ///< Holds the eraser's tints, above the outlines; a child, never null.
	Panel* halo_ = nullptr;        ///< The halo's outline; a child, never null.
	Panel* grip_ = nullptr;        ///< The grip; a child, never null.
	Panel* drop_ = nullptr;        ///< The drop line; a child, never null.
	Label* note_ = nullptr;        ///< The note; a child, never null.
	std::vector<Panel*> outlines_; ///< The siblings' outlines made so far; outlineBox_'s children.
	std::vector<Panel*> tints_;    ///< The eraser's tints made so far; tintBox_'s children.
	std::size_t outlined_ = 0;     ///< See outlined().
	std::size_t tinted_ = 0;       ///< See tinted().
};

} // namespace detail

/// Sculpting, while it is on: the halo's part and its siblings, a drag or a stroke under way, the gestures still to
/// give, the note, and what it draws.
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
	bool horizontal = true;                             ///< Whether the siblings run along x.
	Panel* pressed = nullptr;                           ///< The part a left press began on, until let go.
	Vec2 pressedAt{};                                   ///< Where that press began.
	bool dragging = false;                              ///< The press moved far enough to be a drag.
	std::optional<std::size_t> drop;                    ///< Where a drag drops: an index of others().
	bool erasing = false;                               ///< A Shift+press began a stroke, not let go yet.
	std::vector<Panel*> painted;                        ///< The parts the stroke went over, in order.
	std::vector<SculptGesture> pending;                 ///< Gestures made, whose callbacks are still to run.
	std::string note;                                   ///< The note shown; empty for none.
	std::uint64_t noteTimer = 0;                        ///< Hides the note, or 0.
	std::unique_ptr<detail::SculptLayer> layer;         ///< What it draws.

	/// The part a panel is or is inside, as options.part says, if shown.
	/// @param panel The panel, or nullptr.
	/// @return The part, or nullptr.
	[[nodiscard]] Panel* partOf(Panel* panel) const;
	/// Puts the halo on a part: finds its parent part, its siblings and their axis.
	/// @param panel The part, or nullptr for none.
	/// @return Whether it changed, so the layer is laid out again.
	bool setPart(Panel* panel);
	/// The siblings but the halo's part: the places a drag drops between.
	[[nodiscard]] std::vector<Panel*> others() const;
	/// Where the halo's part is among its siblings.
	/// @return Its index in siblings, or std::nullopt with no parent part.
	[[nodiscard]] std::optional<std::size_t> index() const;
	/// Where each part of the layer goes now.
	[[nodiscard]] detail::SculptLook look() const;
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
	/// The move of the halo's part to a place among the others.
	/// @param place An index of others(), or its size for after the last.
	/// @return The gesture.
	[[nodiscard]] SculptGesture movedTo(std::size_t place) const;
};

} // namespace affresco
