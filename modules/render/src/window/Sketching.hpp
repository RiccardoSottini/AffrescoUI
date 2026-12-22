#pragma once

/// @file
/// Window::Sketching: the drawing Window::sketch() runs (its strokes, its marks, the keyboard's place), and
/// detail::SketchLayer, what it draws above the tree and the wires, under the pick and the Toolbox: the ink, the tidy
/// shapes, where each mark lands, and the hint with its Done.

#include "affresco/render/Label.hpp"
#include "affresco/render/PathView.hpp"
#include "affresco/render/Input.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco {

namespace detail {

/// What a drawing draws: the stroke under way, the strokes ended (faded once recognised), each mark's tidy shape,
/// where each mark lands (an outline, an insertion line, a caption), and the hint at the top with its Done. It knows
/// points, marks and rectangles, nothing of what built them, and is never hit: the window lays it out after the tree
/// and draws it, and hit tests never reach it (Done is found by its area, doneArea()). Main thread only.
class SketchLayer final : public Panel {
public:
	/// The points of the stroke under way one path holds: a longer stroke is drawn as several, so a move rebuilds
	/// only the last one's mesh.
	static constexpr std::size_t pointsPerPath = 256;

	/// Makes the layer, its parts hidden.
	/// @param color The ink's colour; the outlines, lines and captions are it too.
	explicit SketchLayer(Color color);

	/// Draws the stroke under way, as drawn.
	/// @param points Its points, in window units; empty for none.
	void drawStroke(std::span<const Vec2> points);
	/// Draws the strokes ended and what they say: the strokes of a mark with a tidy shape fade to 30% under that
	/// shape (dashed for a region), and the rest stay as drawn.
	/// @param strokes The strokes ended.
	/// @param marks What they were recognised as.
	void drawMarks(std::span<const Stroke> strokes, std::span<const Mark> marks);
	/// Places the layer over a window: where marks land (each preview's outline, insertion line and caption), and
	/// the hint with Done at the top centre. The window lays the layer out next (Window::layoutSketch()).
	/// @param previews The previews, in the order of the marks; at most maxSketchMarks + 1 are shown.
	/// @param hint The hint; empty shows Done alone.
	/// @param top Where the hint's top goes, in window units.
	/// @param window The window's size.
	void place(std::span<const PlacePreview> previews, const std::string& hint, float top, Vec2 window);

	/// Where Done is, in window units, once placed.
	/// @return Its frame.
	[[nodiscard]] const Rect& doneArea() const noexcept;
	/// The hint, for tests.
	[[nodiscard]] const Label& hint() const noexcept { return *hint_; }
	/// Done, for tests.
	[[nodiscard]] const Label& done() const noexcept { return *done_; }
	/// The captions placed, polite live regions, for tests.
	/// @return The labels, shown or not; the first previewsShown() are shown.
	[[nodiscard]] const std::vector<Label*>& captions() const noexcept { return captions_; }
	/// How many previews are shown now.
	[[nodiscard]] std::size_t previewsShown() const noexcept { return previewsShown_; }
	/// The tidy shapes, one per mark that has one, for tests.
	/// @return The paths, shown or not; the first shapesShown() are shown.
	[[nodiscard]] const std::vector<PathView*>& shapes() const noexcept { return shapes_; }
	/// How many tidy shapes are shown now.
	[[nodiscard]] std::size_t shapesShown() const noexcept { return shapesShown_; }

private:
	/// Places each preview's outline, insertion line and caption.
	/// @param previews The previews, in the order of the marks.
	/// @param window The window's size.
	void placePreviews(std::span<const PlacePreview> previews, Vec2 window);
	/// Places the hint and Done at the top centre.
	/// @param hint The hint; empty shows Done alone.
	/// @param top Where their top goes, in window units.
	/// @param window The window's size.
	void placeHint(const std::string& hint, float top, Vec2 window);
	/// Places one preview's caption beside its frame: above it, or below where there is no room, inside the window.
	/// @param caption The caption.
	/// @param target The frame it goes beside.
	/// @param window The window's size.
	static void placeCaption(Label& caption, const Rect& target, Vec2 window);

	Color color_;                   ///< The ink's colour.
	Panel* inkBox_ = nullptr;       ///< Holds the ink and the shapes, under the previews; a child, never null.
	Panel* previewBox_ = nullptr;   ///< Holds the previews, under the hint; a child, never null.
	std::vector<PathView*> live_;   ///< The stroke under way, pointsPerPath points each; children.
	std::size_t liveBuilt_ = 0;     ///< How many of live_ hold their whole share of points, built for good.
	PathView* kept_ = nullptr;      ///< The strokes ended that no tidy shape stands for; a child, never null.
	PathView* faded_ = nullptr;     ///< The strokes ended under a tidy shape, at 30%; a child, never null.
	std::vector<PathView*> shapes_; ///< The tidy shapes; children.
	std::size_t shapesShown_ = 0;   ///< How many of shapes_ are shown.
	std::vector<Panel*> outlines_;  ///< The previews' outlines; children.
	std::vector<Panel*> lines_;     ///< The previews' insertion lines; children.
	std::vector<Label*> captions_;  ///< The previews' captions; children.
	std::size_t previewsShown_ = 0; ///< How many previews are shown.
	Label* hint_ = nullptr;         ///< The hint at the top; a child, never null.
	Label* done_ = nullptr;         ///< Done, beside the hint; a child, never null.
};

} // namespace detail

/// The drawing under way: what it shows, its strokes, what they say, the place the keyboard marks, and what it draws.
///
/// Invariants: marks has one preview per mark, in previews; every place mark's container and container point into the
/// window's tree, and Window::forgetInSketch() clears them before their panel goes. Main thread only.
struct Window::Sketching {
	/// A place marked with the keys (MarkShape::Place).
	struct Placed {
		Mark mark{};                           ///< The mark.
		std::size_t after = 0;                 ///< How many strokes were drawn before it: where it goes among them.
		std::optional<PlacePreview> preview{}; ///< Where it lands, as its caller said.
	};

	std::uint64_t id = 0;                                ///< See Window::sketch(); counted with the picks' ids.
	SketchOptions options{};                             ///< What it shows and where a place lands.
	std::function<void(std::optional<Sketch>)> done{};   ///< Gets what was drawn.
	std::vector<Stroke> strokes{};                       ///< The strokes; the last is under way while drawing.
	bool drawing = false;                                ///< A left press draws the last stroke, until its release.
	std::vector<Mark> marks{};                           ///< What the strokes ended say (recognise()).
	std::vector<std::optional<PlacePreview>> previews{}; ///< Where each of marks lands, asked once per mark.
	std::vector<Placed> places{};                        ///< The places marked with the keys, in order.
	bool fullOfStrokes = false;                          ///< A press found maxSketchStrokes drawn: it drew nothing.
	bool strokeTooLong = false;                          ///< The stroke under way holds maxStrokePoints: it stopped.
	Panel* container = nullptr;                          ///< The container the keyboard is in, or nullptr.
	std::size_t index = 0;                               ///< The keyboard's place among its shown children.
	bool placeMarked = false;                            ///< Enter marked that place: Enter again ends the drawing.
	std::optional<PlacePreview> cursor{};                ///< Where the keyboard's place lands, as shown.
	std::optional<Key> pressedKey{};                     ///< Enter or Escape, pressed while drawing, until let go.
	bool rightPressed = false;                           ///< The right button was pressed while drawing.
	bool donePressed = false;                            ///< A left press began on Done.
	std::unique_ptr<detail::SketchLayer> layer;          ///< What it draws.

	/// Starts a stroke where the left button is pressed; nothing past maxSketchStrokes (the hint then says so).
	/// @param position Where, in window units.
	void press(Vec2 position);
	/// Grows the stroke under way to where the pointer is, when it is at least strokePointSpacing from its last point
	/// and the stroke holds fewer than maxStrokePoints.
	/// @param position Where, in window units.
	/// @return true if something drawn changed.
	bool move(Vec2 position);
	/// Ends the stroke under way, if any, and recognises the strokes again.
	/// @return true if one was under way.
	bool endStroke();
	/// Undoes what was done last: the stroke under way, else the place marked after the last stroke, else the last
	/// stroke.
	/// @return true if something was undone.
	bool undo();
	/// Moves the keyboard's place: Tab and Shift+Tab to the next or previous container, the arrow keys along the one
	/// it is in among its shown children.
	/// @param event The key, pressed.
	/// @param root The window's root panel.
	/// @return true if the place moved.
	bool moveCursor(const KeyEvent& event, Panel& root);
	/// Moves the keyboard's place to the next or the previous container, in tree order, wrapping; at its first place.
	/// @param forward true for the next, false for the previous.
	/// @param root The window's root panel.
	/// @return true if the place moved.
	bool walkContainers(bool forward, Panel& root);
	/// Moves the insertion line one place along its container, if the arrow runs the way its shown children do.
	/// @param key Key::Left, Key::Right, Key::Up or Key::Down.
	/// @return true if the place moved.
	bool moveLine(Key key);
	/// Notes a right button press, and answers whether this event lets go of one pressed while drawing.
	/// @param event A right button's event.
	/// @param own Whether the event is the person's own (Window::routingOwnPress()).
	/// @return true for the person's own release after a press.
	bool rightClicked(const MouseButtonEvent& event, bool own);
	/// Notes Enter or Escape pressed, and answers whether this event lets go of the key pressed while drawing: so the
	/// key that started the drawing can't end it.
	/// @param event Enter's or Escape's event.
	/// @param own Whether the event is the person's own (Window::routingOwnPress()).
	/// @return true for the person's own release of the key pressed last.
	bool keyLetGo(const KeyEvent& event, bool own);
	/// Whether a point is over Done.
	/// @param at The point, in window units.
	/// @param shown Whether the layer is shown (Window::setPickLayerVisible()).
	/// @return true if it is, and the layer is shown.
	[[nodiscard]] bool overDone(Vec2 at, bool shown) const;
	/// Answers whether a left release ends a press made on Done, and forgets the press.
	/// @param onDone Whether the release is over Done.
	/// @return true if Done was pressed and is let go over it.
	bool releasedOnDone(bool onDone);
	/// Marks the keyboard's place (MarkShape::Place), if one is shown and not yet marked, and room is left.
	/// @return true if it marked it; false when Enter ends the drawing instead.
	bool markPlace();
	/// What was drawn, for the callback.
	/// @param window The window's size.
	/// @return The drawing; nullopt if nothing was drawn or marked.
	[[nodiscard]] std::optional<Sketch> result(Vec2 window) const;
	/// Recognises the strokes ended again, asking the preview of each new mark only (one equal to a mark before
	/// keeps its preview), and draws them.
	void recognised();
	/// The marks, the strokes' and the places', in the order drawn; at most maxSketchMarks.
	/// @return Them.
	[[nodiscard]] std::vector<Mark> allMarks() const;
	/// The previews shown now: each mark's, then the keyboard's place's.
	/// @return Them, in that order.
	[[nodiscard]] std::vector<PlacePreview> shownPreviews() const;
	/// Shows the keyboard's place: in a container at an index, asking its preview once.
	/// @param panel The container; nullptr for none.
	/// @param at The index among its shown children.
	/// @return true if the place changed.
	bool pointAt(Panel* panel, std::size_t at);
	/// The keyboard's place as a mark (MarkShape::Place), with its default look: the container's outline and the
	/// insertion line between its shown children.
	/// @param look Gets that look, captioned with where it is.
	/// @return The mark.
	[[nodiscard]] Mark placeMark(PlacePreview& look) const;
	/// What the hint says: the caller's, and why a stroke drew no more.
	/// @return The text.
	[[nodiscard]] std::string hintText() const;
};

} // namespace affresco
