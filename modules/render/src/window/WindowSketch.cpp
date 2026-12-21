/// @file
/// Window::sketch(): the person draws on the window, in a mode the window owns, while the screen hears no input. The
/// strokes are drawn as ink and recognised as marks when each ends; each mark's preview shows where it lands; the
/// keys mark places with no pointer. Also the ink showInk() shows.

#include "Sculpting.hpp"
#include "Sketching.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float topMargin = 24.0f; ///< The hint's top, as the pick's.
constexpr float hintGap = 8.0f;    ///< The room between the full-screen hint and the hint below it.
constexpr float inkAlpha = 0.4f;   ///< How strong the ink showInk() shows is.
constexpr float inkWidth = 3.0f;   ///< How thick it is, as a drawing's.

/// Collects the containers a drawing offers the keyboard, in tree order (Tab's order): the shown panels that are their
/// own container.
/// @param container The drawing's SketchOptions::container.
/// @param panel The subtree.
/// @param out Gets them.
void containersIn(const std::function<Panel*(Panel*)>& container, Panel& panel, std::vector<Panel*>& out) {
	if(!panel.isShown()) return;
	if(container(&panel) == &panel) out.push_back(&panel);
	for(const auto& child : panel.children()) containersIn(container, *child, out);
}

/// The frames of a panel's shown children, in window units, in their order.
/// @param panel The panel.
/// @return Them.
std::vector<Rect> shownChildren(const Panel& panel) {
	std::vector<Rect> frames;
	for(const auto& child : panel.children())
		if(child->isShown()) frames.push_back(child->screenBounds());
	return frames;
}

/// Whether parts run along x: their centres spread more in x than in y, as Sculpt reads it.
/// @param parts Their rectangles.
/// @return true if they do.
bool runAlongX(const std::vector<Rect>& parts) {
	float lowX = 0.0f, highX = 0.0f, lowY = 0.0f, highY = 0.0f;
	for(std::size_t index = 0; index < parts.size(); ++index) {
		const Vec2 centre{(parts[index].left + parts[index].right) / 2.0f,
		                  (parts[index].top + parts[index].bottom) / 2.0f};
		lowX = index == 0U ? centre.x : std::min(lowX, centre.x);
		highX = index == 0U ? centre.x : std::max(highX, centre.x);
		lowY = index == 0U ? centre.y : std::min(lowY, centre.y);
		highY = index == 0U ? centre.y : std::max(highY, centre.y);
	}
	return highX - lowX > highY - lowY;
}

/// The first stroke a mark is made of, for its place in the order drawn.
/// @param mark The mark.
/// @return Its index; maxSketchStrokes for none.
std::size_t firstStroke(const Mark& mark) {
	return mark.strokes.empty() ? maxSketchStrokes : std::ranges::min(mark.strokes);
}

/// Whether a key is Enter, on the main keyboard or the keypad.
/// @param key The key.
/// @return true if it is.
bool isEnter(Key key) { return key == Key::Enter || key == Key::KeypadEnter; }

} // namespace

/* The drawing's state */

void Window::Sketching::press(Vec2 position) {
	if(strokes.size() >= maxSketchStrokes) {
		fullOfStrokes = true; // the hint says so
		return;
	}
	strokes.push_back(Stroke{{position}});
	drawing = true;
	strokeTooLong = false;
	layer->drawStroke(strokes.back().points);
}

bool Window::Sketching::move(Vec2 position) {
	if(!drawing) return false;
	std::vector<Vec2>& points = strokes.back().points;
	if(points.size() >= maxStrokePoints) return false;
	const float dx = position.x - points.back().x, dy = position.y - points.back().y;
	if(dx * dx + dy * dy < strokePointSpacing * strokePointSpacing) return false; // too near to say more
	points.push_back(position);
	strokeTooLong = points.size() >= maxStrokePoints;
	layer->drawStroke(points);
	return true;
}

bool Window::Sketching::endStroke() {
	if(!drawing) return false;
	drawing = false;
	layer->drawStroke({});
	recognised();
	return true;
}

bool Window::Sketching::undo() {
	if(drawing) {
		drawing = false;
		layer->drawStroke({});
		strokes.pop_back();
	} else if(!places.empty() && places.back().after >= strokes.size()) {
		places.pop_back();
		placeMarked = false; // Enter marks the keyboard's place again
	} else if(!strokes.empty()) {
		strokes.pop_back();
	} else {
		return false;
	}
	fullOfStrokes = strokeTooLong = false;
	recognised();
	return true;
}

bool Window::Sketching::moveCursor(const KeyEvent& event, Panel& root) {
	if(!options.container) return false;
	const bool arrow =
	    event.key == Key::Left || event.key == Key::Right || event.key == Key::Up || event.key == Key::Down;
	if(event.key == Key::Tab) return walkContainers(!event.mods.shift(), root);
	if(!arrow) return false;
	return container ? moveLine(event.key) : walkContainers(true, root);
}

bool Window::Sketching::walkContainers(bool forward, Panel& root) {
	std::vector<Panel*> all;
	containersIn(options.container, root, all);
	if(all.empty()) return false;
	const auto found = std::ranges::find(all, container);
	const auto at = static_cast<std::size_t>(std::distance(all.begin(), found));
	std::size_t next = forward ? 0U : all.size() - 1U;
	if(found != all.end()) next = forward ? (at + 1U) % all.size() : (at + all.size() - 1U) % all.size();
	return pointAt(all[next], 0);
}

bool Window::Sketching::moveLine(Key key) {
	const std::vector<Rect> children = shownChildren(*container);
	const bool alongX = key == Key::Left || key == Key::Right;
	if(children.size() >= 2U && alongX != runAlongX(children)) return false; // across the way they run
	const bool later = key == Key::Right || key == Key::Down;
	if(!later && index == 0U) return false;
	return pointAt(container, later ? std::min(index + 1U, children.size()) : index - 1U);
}

bool Window::Sketching::rightClicked(const MouseButtonEvent& event, bool own) {
	if(event.action == Action::Press) rightPressed = true;
	return event.action == Action::Release && std::exchange(rightPressed, false) && own;
}

bool Window::Sketching::keyLetGo(const KeyEvent& event, bool own) {
	if(event.action == Action::Press) pressedKey = event.key;
	return event.action == Action::Release && std::exchange(pressedKey, std::nullopt) == event.key && own;
}

bool Window::Sketching::overDone(Vec2 at, bool shown) const { return shown && layer->doneArea().contains(at); }

bool Window::Sketching::releasedOnDone(bool onDone) { return std::exchange(donePressed, false) && onDone; }

bool Window::Sketching::pointAt(Panel* panel, std::size_t at) {
	if(panel == container && at == index && cursor) return false;
	container = panel;
	index = at;
	placeMarked = false;
	cursor.reset();
	if(!container) return true;
	PlacePreview look;
	const Mark place = placeMark(look);
	if(options.preview) cursor = options.preview(place);
	if(!cursor) cursor = std::move(look);
	return true;
}

Mark Window::Sketching::placeMark(PlacePreview& look) const {
	const std::vector<Rect> children = shownChildren(*container);
	look.outline = container->screenBounds();
	if(!children.empty()) look.line = detail::dropLineAt(children, index, runAlongX(children));
	look.caption = "Place " + std::to_string(index + 1U) + " of " + std::to_string(children.size() + 1U);
	Mark place;
	place.shape = MarkShape::Place;
	place.bounds = children.empty() ? look.outline : look.line;
	place.from = place.to =
	    Vec2{(place.bounds.left + place.bounds.right) / 2.0f, (place.bounds.top + place.bounds.bottom) / 2.0f};
	place.container = container;
	place.index = index;
	return place;
}

bool Window::Sketching::markPlace() {
	if(!container || placeMarked || marks.size() + places.size() >= maxSketchMarks) return false;
	PlacePreview look;
	places.push_back({placeMark(look), drawing ? strokes.size() - 1U : strokes.size(), cursor});
	placeMarked = true;
	return true;
}

void Window::Sketching::recognised() {
	const std::span<const Stroke> ended = std::span(strokes).first(drawing ? strokes.size() - 1U : strokes.size());
	std::vector<Mark> found = recognise(ended);
	found.resize(std::min(found.size(), maxSketchMarks));
	std::vector<std::optional<PlacePreview>> asked;
	asked.reserve(found.size());
	for(const Mark& mark : found) {
		const auto before = std::ranges::find(marks, mark); // the same mark keeps its preview: asked once
		if(before != marks.end()) asked.push_back(previews[static_cast<std::size_t>(before - marks.begin())]);
		else if(mark.shape != MarkShape::Ink && options.preview) asked.push_back(options.preview(mark));
		else asked.emplace_back();
	}
	marks = std::move(found);
	previews = std::move(asked);
	layer->drawMarks(ended, marks);
}

std::vector<Mark> Window::Sketching::allMarks() const {
	std::vector<Mark> all;
	std::size_t placed = 0;
	for(const Mark& mark : marks) {
		for(; placed < places.size() && places[placed].after <= firstStroke(mark); ++placed)
			all.push_back(places[placed].mark);
		all.push_back(mark);
	}
	for(; placed < places.size(); ++placed) all.push_back(places[placed].mark);
	all.resize(std::min(all.size(), maxSketchMarks));
	return all;
}

std::vector<PlacePreview> Window::Sketching::shownPreviews() const {
	std::vector<PlacePreview> shown;
	for(const std::optional<PlacePreview>& preview : previews)
		if(preview) shown.push_back(*preview);
	for(const Placed& place : places)
		if(place.preview) shown.push_back(*place.preview);
	if(cursor && !placeMarked) shown.push_back(*cursor);
	return shown;
}

std::string Window::Sketching::hintText() const {
	std::string text = options.hint;
	const auto add = [&text](std::string_view more) {
		if(!text.empty()) text += ' ';
		text += more;
	};
	if(fullOfStrokes) add("No more strokes fit: Backspace undoes one.");
	if(strokeTooLong) add("A stroke holds no more points: release to end it.");
	return text;
}

std::optional<Sketch> Window::Sketching::result(Vec2 window) const {
	if(strokes.empty() && places.empty()) return std::nullopt; // nothing drawn: a cancel
	Sketch drawn;
	drawn.strokes = strokes;
	drawn.marks = allMarks();
	drawn.window = window;
	return drawn;
}

/* The mode */

std::uint64_t Window::sketch(SketchOptions options, std::function<void(std::optional<Sketch>)> done) {
	if(picking_ || sketching_ || choosing_ || sculpting_ || asking_) return 0; // one mode at a time
	auto sketching = std::make_unique<Sketching>();
	sketching->id = nextPick_++;
	sketching->done = std::move(done);
	sketching->layer = std::make_unique<detail::SketchLayer>(options.color);
	sketching->layer->attachTo(this);
	sketching->options = std::move(options);
	sketching_ = std::move(sketching);
	grabbed_ = nullptr; // a drag under way ends: its release goes to the drawing
	requestLayout();
	updateCursor();
	return sketching_->id;
}

void Window::endSketch(std::uint64_t id) {
	if(sketching_ && sketching_->id == id) dropSketch();
	std::erase_if(sketchResults_, [id](const SketchResult& result) { return result.id == id; }); // ended, not told
}

const Panel* Window::sketchLayer() const noexcept { return sketching_ ? sketching_->layer.get() : nullptr; }

void Window::showInk(std::string_view svgPath, Color color) {
	hideInk();
	if(svgPath.empty()) return;
	auto ink = std::make_unique<PathView>();
	try {
		ink->setPathData(svgPath);
	} catch(const std::invalid_argument&) {
		return; // ink that doesn't read shows none
	}
	ink->setStrokeColor(color.withAlpha(color.a * inkAlpha));
	StrokeStyle style;
	style.width = inkWidth;
	style.join = LineJoin::round;
	style.cap = LineCap::round;
	ink->setStrokeStyle(std::move(style));
	ink->attachTo(this);
	shownInk_ = std::move(ink);
	shownInkPath_ = svgPath;
	shownInkColor_ = color;
	requestLayout();
}

void Window::hideInk() {
	if(!shownInk_) return;
	shownInk_.reset();
	shownInkPath_.clear();
	requestLayout();
}

void Window::layoutSketch() {
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	if(shownInk_) { // in window units, over the whole window
		shownInk_->setSize(px(width), px(height));
		shownInk_->layout(area, area, Vec2{width, height}, true);
		drawn_.push_back(shownInk_.get());
	}
	if(!sketching_ || !pickLayerVisible_) return;
	Sketching& sketching = *sketching_;
	// Below the full-screen hint, when both are shown, as the pick's hint
	const float top = fullscreenHintShown_ && fullscreenHint_ ? fullscreenHint_->frame().bottom + hintGap : topMargin;
	sketching.layer->place(sketching.shownPreviews(), sketching.hintText(), top, Vec2{width, height});
	sketching.layer->layout(area, area, Vec2{width, height}, true);
	drawn_.push_back(sketching.layer.get());
}

// A left press draws, from the person's own press only; Done ends the drawing when a press on it is let go there; a
// right click cancels when it is let go. Every button is the drawing's: no panel hears one
bool Window::sketchButton(const MouseButtonEvent& event) {
	if(!sketching_) return false;
	Sketching& sketching = *sketching_;
	const bool onDone = sketching.overDone(event.position, pickLayerVisible_);
	if(event.button == MouseButton::Right) {
		if(sketching.rightClicked(event, routingOwnPress())) finishSketch(std::nullopt);
		return true;
	}
	if(event.button != MouseButton::Left) return true;
	if(event.action == Action::Press && routingOwnPress()) {
		sketching.donePressed = onDone;
		if(!onDone) sketching.press(event.position);
		requestLayout();
	} else if(event.action == Action::Release) {
		const bool done = sketching.releasedOnDone(onDone) && routingOwnPress();
		if(sketching.endStroke()) requestLayout();
		if(done) finishSketch(sketching.result(Vec2{static_cast<float>(width_), static_cast<float>(height_)}));
	}
	return true;
}

bool Window::sketchMove(Vec2 position) {
	if(!sketching_) return false;
	if(sketching_->move(position)) requestLayout();
	return true; // no panel hears the move, and the hover stays as it was
}

// Enter and Escape act when they are let go, if they were pressed while drawing: so the key that started the mode
// can't end it. Every key is the drawing's: no panel hears one
bool Window::sketchKey(const KeyEvent& event) {
	if(!sketching_) return false;
	Sketching& sketching = *sketching_;
	const bool enter = isEnter(event.key);
	if(enter || event.key == Key::Escape) {
		if(!sketching.keyLetGo(event, routingOwnPress())) return true;
		if(!enter) finishSketch(std::nullopt);
		else if(sketching.markPlace()) requestLayout();
		else {
			sketching.endStroke(); // a stroke under way is part of it
			finishSketch(sketching.result(Vec2{static_cast<float>(width_), static_cast<float>(height_)}));
		}
		return true;
	}
	if(event.action == Action::Release || !routingOwnPress()) return true;
	if(event.key == Key::Backspace ? sketching.undo() : sketching.moveCursor(event, root_)) requestLayout();
	return true;
}

void Window::finishSketch(std::optional<Sketch> drawn) {
	if(!sketching_) return;
	const std::unique_ptr<Sketching> ended = std::move(sketching_); // what it drew goes now: nothing ever hits it
	requestLayout();
	updateCursor();
	toolPickEnded(ended->id); // Tool::Draw ends with its drawing
	if(!ended->done) return;
	// The callback runs once the event is delivered; a place's container may go before (forgetInSketch())
	sketchResults_.push_back({ended->id, std::move(drawn)});
	defer([this, id = ended->id, done = std::move(ended->done)] {
		const auto found = std::ranges::find(sketchResults_, id, &SketchResult::id);
		if(found == sketchResults_.end()) return; // ended since (endSketch())
		std::optional<Sketch> result = std::move(found->drawn);
		sketchResults_.erase(found);
		done(std::move(result));
	});
}

void Window::dropSketch() {
	if(!sketching_) return;
	const std::uint64_t ended = sketching_->id;
	sketching_.reset();
	requestLayout();
	updateCursor();
	toolPickEnded(ended); // Tool::Draw ends with its drawing
}

void Window::forgetInSketch(const Panel& panel) noexcept {
	const auto forget = [&panel](Mark& mark) noexcept {
		if(mark.container == &panel) mark.container = nullptr;
	};
	if(sketching_) {
		Sketching& sketching = *sketching_;
		if(sketching.container == &panel) { // the keyboard's place goes with it
			sketching.container = nullptr;
			sketching.index = 0;
			sketching.placeMarked = false;
			sketching.cursor.reset();
		}
		for(Sketching::Placed& place : sketching.places) forget(place.mark);
	}
	for(SketchResult& result : sketchResults_)
		if(result.drawn)
			for(Mark& mark : result.drawn->marks) forget(mark);
}

} // namespace affresco
