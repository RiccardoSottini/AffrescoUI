/// @file
/// Window's input: routing the platform's typed events to the focused, hovered or grabbed panel, hover and
/// its tooltip, and the cursor. Tests and automation call the same functions.

#include "Choosing.hpp"
#include "Confirmation.hpp"
#include "Picking.hpp"
#include "Sculpting.hpp"
#include "Sketching.hpp"
#include "Toolboxing.hpp"

#include "paint/GeometryCache.hpp"
#include "paint/RetainedGeometry.hpp"
#include "affresco/core/Utf8.hpp"
#include "platform/Platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr double tooltipDelayMs = 600.0;   ///< How long the pointer rests before a tooltip shows.
constexpr float scrollSpeed = 24.0f;       ///< Pixels per wheel step.
constexpr std::size_t maxDropPaths = 4096; ///< The most paths a drop delivers.
constexpr std::size_t maxDropPath = 32768; ///< The longest path a drop delivers, in bytes.

/// Whether a dropped path can be delivered: the screens put paths in JSON, which needs valid UTF-8, and a NUL
/// would cut the path short in the C functions that open it.
/// @param path The path, as the platform gave it.
/// @return true if it is not empty, not too long, has no NUL and is valid UTF-8.
[[nodiscard]] bool deliverable(std::string_view path) noexcept {
	if(path.empty() || path.size() > maxDropPath) return false;
	for(std::string_view rest = path; !rest.empty();) {
		const detail::Decoded decoded = detail::decodeUtf8(rest);
		if(decoded.codepoint == 0 || (decoded.codepoint == 0xFFFD && !rest.starts_with("\xEF\xBF\xBD"))) return false;
		rest.remove_prefix(decoded.length);
	}
	return true;
}

/// A pointer event as a panel hears it: its position in the panel's layout space (through its transforms).
/// @tparam Event An event with a position.
/// @param panel The panel.
/// @param event The event, in window units.
/// @return The event, moved; unchanged for a panel without transforms or one they flatten.
template <typename Event> Event inSpaceOf(const Panel& panel, Event event) noexcept {
	event.position = panel.toLocal(event.position).value_or(event.position);
	return event;
}

} // namespace

/// See its declaration in Window.hpp. A watch notes where forgotten_ stood when it started, so a panel forgotten
/// before it (whose address a new panel may have taken since) doesn't count.
class Window::ForgottenWatch {
public:
	/// Starts watching.
	/// @param window The window.
	explicit ForgottenWatch(Window& window) noexcept : window_(window), start_(window.forgotten_.size()) {
		++window.watching_;
	}
	/// Stops watching; the last watch drops the record.
	~ForgottenWatch() {
		if(--window_.watching_ > 0) return;
		window_.forgotten_.clear();
		window_.forgottenUncounted_ = false;
	}
	ForgottenWatch(const ForgottenWatch&) = delete;
	ForgottenWatch(ForgottenWatch&&) = delete;
	ForgottenWatch& operator=(const ForgottenWatch&) = delete;
	ForgottenWatch& operator=(ForgottenWatch&&) = delete;

	/// Whether a panel was forgotten since this watch started: its pointer may dangle, so it is called no more.
	/// @param panel The panel; only compared, never read.
	/// @return true if it was (or if the record ran out of room).
	[[nodiscard]] bool forgot(const Panel* panel) const noexcept {
		const auto since = window_.forgotten_.begin() + static_cast<std::ptrdiff_t>(start_);
		return window_.forgottenUncounted_ ||
		       std::find(since, window_.forgotten_.end(), panel) != window_.forgotten_.end();
	}

private:
	Window& window_;    ///< See ForgottenWatch().
	std::size_t start_; ///< The size of the record when it started.
};

/* Input: the platform converts the OS's events to typed events and routes them immediately; tests and automation
   call the same functions */

void Window::routeKey(const KeyEvent& event) {
	++routing_;
	++pressing_;
	keyInput_ = true;
	keyTaken_ = false; // a new press or a release: what a binding took before is over
	capsLock_ = event.mods.capsLock();
	if(!listeningKey(event)) deliverKey(event); // the microphone goes off first, whatever else Escape would do

	--pressing_;
	if(--routing_ == 0) runDeferred();
}

void Window::deliverKey(const KeyEvent& event) {
	if(event.key == Key::Escape && event.action == Action::Press && isFullscreen()) setFullscreen(false);
	if(asking_) { // the question the window asks has every key; the screen hears none
		confirmationKey(event);
	} else if(overlaysKey(event)) { // then the frame, the Toolbox and a drawing: their keys reach nothing else
	} else if(picking_) {           // and while picking, the pick
		pickKey(event);
	} else if(choosing_) { // and while choosing, the choice
		chooseKey(event);
	} else if(tool_ != Tool::Use || sculpting_) { // with a tool on, the app is clay: its keys go to the tool
		if(sculpting_) sculptKey(event);          // sculpting's own: no panel and no binding of the screen hears it
		else onToolKey(event);
	} else {
		if(focused_ && focused_->isShown()) focused_->keyEvent(event);
		onKey(event);
		toolboxAfterApp(event); // Mod+T, unless the app took it
	}
}

void Window::routeChar(const CharEvent& event) {
	// A surrogate or a codepoint past U+10FFFF is no character: no keyboard types one, and UTF-8 can't hold it
	const char32_t codepoint = event.codepoint;
	if((codepoint >= 0xD800U && codepoint <= 0xDFFFU) || codepoint > 0x10FFFFU) return;
	if(std::exchange(keyTaken_, false)) return; // the character of a key a binding took
	// The question's text is read only, and the screen hears nothing; nor with a tool on, or while sculpting
	if(asking_ || picking_ || sketching_ || choosing_ || tool_ != Tool::Use || sculpting_) return;
	++routing_;
	++pressing_;
	if(focused_ && focused_->isShown()) focused_->charEvent(event);
	onChar(event);

	--pressing_;
	if(--routing_ == 0) runDeferred();
}

void Window::takeKey() noexcept { keyTaken_ = true; }

void Window::pressKey(Panel& target, const KeyEvent& press, char32_t typed) {
	// While the person points, draws, chooses or sculpts, no panel gets a key
	if(picking_ || sketching_ || choosing_ || sculpting_) return;
	if((typed >= 0xD800U && typed <= 0xDFFFU) || typed > 0x10FFFFU) typed = 0;
	++routing_;
	++pressedForScreen_;
	const bool taken = std::exchange(keyTaken_, false); // the key a binding took that sent this one
	KeyEvent event = press;
	event.action = Action::Press;
	const ForgottenWatch watch(*this); // a handler may destroy the target
	target.keyEvent(event);
	if(typed >= 0x20U && !keyTaken_ && !watch.forgot(&target) && target.isShown()) target.charEvent(CharEvent{typed});
	event.action = Action::Release;
	if(!watch.forgot(&target)) target.keyEvent(event);
	keyTaken_ = taken;

	--pressedForScreen_;
	if(--routing_ == 0) runDeferred();
}

void Window::routeMouseMove(Vec2 position) {
	if(touchRouting_ == 0) setPointerDevice(InputDevice::Mouse);
	++routing_;
	cursor_ = position;
	frameShowing(true, std::nullopt); // a pointer that moves is in
	toolboxPointerMoved(position);
	if(barUse_.held) { // a scroll bar being dragged has the pointer
		scrollBarMove(position);
	} else if(frameDragged(position) ||
	          sketchMove(position)) { // the frame's grip moves the window, or a drawing takes it
	} else if(picking_) {             // the hover stays as it was, and no panel hears the move
		pickAt(position);
	} else if((tool_ != Tool::Use || sculpting_) && !choosing_) { // with a tool on, the tool hears it
		toolMove(position);
	} else if(!choosing_) { // while choosing, too, the hover stays and no panel hears the move
		scrollBarMove(position);
		setHovered(overOverlays(position) ? nullptr : panelAt(position)); // the Toolbox and the frame cover it
		const MouseMoveEvent event{position};
		if(Panel* target = grabbed_ ? grabbed_ : hovered_) target->mouseMoveEvent(inSpaceOf(*target, event));
		if(!asking_) onMouseMove(event);
	}

	if(--routing_ == 0) runDeferred();
}

void Window::toolMove(Vec2 position) {
	if(asking_) return;
	if(sculpting_) sculptMove(position); // only sculpting hears the move
	else onToolMouseMove(MouseMoveEvent{position});
}

void Window::routeMouseButton(const MouseButtonEvent& event) {
	if(touchRouting_ == 0) setPointerDevice(InputDevice::Mouse);
	++routing_;
	++pressing_;
	cursor_ = event.position;
	listeningButton(event);
	Panel* hit = panelAt(event.position);
	if(takenAbove(event, hit)) { // the frame is above it all, then the Toolbox, then a drawing
	} else if(picking_) {        // only the pick hears it: no focus, no capture, no hover
		pickButton(event, hit);
	} else if(choosing_) { // and while choosing, only the choice
		chooseButton(event);
	} else if(!asking_ && (tool_ != Tool::Use || sculpting_)) { // with a tool on, the tool hears it: no focus, no hover
		if(sculpting_) sculptButton(event);                     // and while sculpting, only sculpting
		else onToolMouseButton(event);
	} else if((asking_ || !markButton(event)) && !scrollBarButton(event, hit)) { // the mark's and a bar's own clicks
		const ForgottenWatch watch(*this);
		setHovered(hit);
		if(watch.forgot(hit)) hit = nullptr;        // its hover handlers destroyed it: the button goes to no panel
		if(asking_) confirmationButton(event, hit); // only the question hears it: the screen under it doesn't
		else deliverButton(event, hit);
	}

	--pressing_;
	if(--routing_ == 0) runDeferred();
}

bool Window::takenAbove(const MouseButtonEvent& event, Panel* hit) {
	if(barUse_.held) return scrollBarButton(event, hit); // a scroll bar held has the pointer until it is let go
	return overlaysButton(event) || sketchButton(event);
}

void Window::deliverButton(const MouseButtonEvent& event, Panel* hit) {
	const ForgottenWatch watch(*this);
	if(event.action == Action::Press) {
		cancelTooltip(); // until the pointer moves to another panel
		keyInput_ = false;
		if(event.button == MouseButton::Left) setFocus(hit);
		if(watch.forgot(hit)) hit = nullptr; // a focus handler destroyed it
		if(!grabbed_) grabbed_ = hit;
	}

	if(Panel* target = grabbed_ ? grabbed_ : hit) target->mouseButtonEvent(inSpaceOf(*target, event));

	if(event.action == Action::Release) {
		grabbed_ = nullptr;
		updateCursor(); // the drag may have ended over a panel with another cursor
	}

	onMouseButton(event);
}

void Window::routeScroll(const ScrollEvent& event) {
	// A NaN passes every clamp and an infinity can turn into one in a view's arithmetic: either leaves a scroll NaN
	const Vec2 offset = event.offset, position = event.position;
	if(!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(position.x) || !std::isfinite(position.y))
		return;
	setPointerDevice(InputDevice::Mouse); // a finger's scroll doesn't come this way (touchScroll())
	if(choosing_) return;                 // what the choice is about stays where it is
	++routing_;
	// The panel under the pointer hears it; the nearest scrollable one (it or an ancestor) scrolls
	// While picking, it scrolls, so what is off screen can be reached, but no handler of the screen hears it
	if(Panel* target = panelAt(event.position)) scrollFrom(*target, event);
	if(sketching_) sketchMove(event.position); // what is under the pointer now
	else if(picking_) pickAt(event.position);
	else if(sculpting_) sculptMove(event.position);
	else if(!asking_ && tool_ == Tool::Use) onScroll(event);

	if(--routing_ == 0) runDeferred();
}

void Window::scrollFrom(Panel& target, const ScrollEvent& event) {
	const ForgottenWatch watch(*this);
	// With a tool on, or while sculpting, unheard
	if(!picking_ && !sketching_ && !sculpting_ && tool_ == Tool::Use) target.scrollEvent(inSpaceOf(target, event));
	// A handler that destroyed a panel of the way ends it there: its ancestors may be gone with it
	const Vec2 offset = event.offset;
	for(Panel* panel = &target; panel && !watch.forgot(panel); panel = panel->parent_)
		if(panel->scrollContent({-offset.x * scrollSpeed, -offset.y * scrollSpeed}) || watch.forgot(panel)) break;
}

void Window::routeCursorEnter(bool entered) {
	frameShowing(entered, std::nullopt);
	if(choosing_ || tool_ != Tool::Use) return; // the hover stays; with a tool on, there is none
	if(picking_) {                              // the hover stays; nothing is offered where the pointer isn't
		if(!entered && picking_->offer(nullptr)) requestLayout();
		return;
	}
	if(sculpting_) { // the hover stays; the halo goes where the pointer isn't, unless a drag holds it
		if(!entered && !sculpting_->pressed && !sculpting_->erasing && sculpting_->setPart(nullptr)) requestLayout();
		return;
	}
	if(!entered && !barUse_.held) showScrollBar(nullptr, ScrollBar::Axis::Vertical);
	if(!entered) setHovered(nullptr);
	onCursorEnter(CursorEnterEvent{entered});
}

void Window::routeDrop(const DropEvent& event) {
	// Files dropped while picking, choosing or sculpting, or with a tool on, go nowhere
	if(picking_ || sketching_ || choosing_ || sculpting_ || tool_ != Tool::Use) return;
	if(event.paths.size() > maxDropPaths || !std::ranges::all_of(event.paths, deliverable)) {
		DropEvent kept{{}, event.position};
		for(const std::string& path : event.paths)
			if(kept.paths.size() < maxDropPaths && deliverable(path)) kept.paths.push_back(path);
		if(!kept.paths.empty()) routeDrop(kept); // every path of kept is deliverable, so this goes on below
		return;
	}
	++routing_;
	cursor_ = event.position;
	setHovered(panelAt(event.position));
	if(!asking_) onDrop(event); // files dropped on the question go nowhere

	if(--routing_ == 0) runDeferred();
}

void Window::routeDisplay(const DisplayEvent& event) {
	if(event.scale == scale_ && event.colorScheme == colorScheme_ && event.reducedMotion == reducedMotion_ &&
	   event.reducedTransparency == reducedTransparency_)
		return;
	if(event.scale != scale_) {
		scale_ = event.scale;
		damageAll_ = true; // the glyphs and edges land on other pixels
		requestFrame();
	}
	colorScheme_ = event.colorScheme;
	reducedMotion_ = event.reducedMotion;
	if(event.reducedTransparency != reducedTransparency_)
		requestFrame(); // backdrops draw their colour alone, or blur again
	reducedTransparency_ = event.reducedTransparency;
	onDisplay(event);
	runDeferred();
}

// NOLINTNEXTLINE(performance-unnecessary-value-param): the header's signature, kept as it is
void Window::runChosen(std::function<void()> run) {
	// The question is answered first, the pick, the drawing or the choice ended
	if(!run || asking_ || picking_ || sketching_ || choosing_) return;
	++routing_;
	++pressing_;
	run();

	--pressing_;
	if(--routing_ == 0) runDeferred();
}

void Window::forget(const Panel& panel) noexcept {
	++treeGeneration_;                                 // an anchor may have found it
	if(panel.geometry_ && panel.geometry_->recorded) { // where it drew is damage
		detail::addTo(damage_, detail::screenReachOf(*panel.geometry_));
		requestFrame();
	}
	if(focused_ == &panel) {
		focused_ = nullptr;
		if(focusRing_) requestLayout();
	}
	if(hovered_ == &panel) hovered_ = nullptr;
	if(grabbed_ == &panel) grabbed_ = nullptr;
	if(!alonePath_.empty()) forgetAlone(panel);
	if(barUse_.panel == &panel) barUse_.panel = nullptr; // held, its release still reaches nothing
	if(touching_) forgetInTouch(panel);
	carry_.forget(panel); // a part carried, or one of its ancestors, leaving: it lets go
	recordForgotten(panel);
	if(picking_) forgetInPick(panel);
	if(sketching_ || !sketchResults_.empty()) forgetInSketch(panel);
	if(sculpting_) forgetInSculpt(panel);
	for(PickResult& result : pickResults_) std::ranges::replace(result.panels, &panel, nullptr);
	std::erase(overlays_, &panel);
	std::erase(drawn_, &panel);
	std::erase(snapshots_, &panel);
}

void Window::forgetAlone(const Panel& panel) noexcept {
	if(std::ranges::find(alonePath_, &panel) == alonePath_.end()) return;
	endAlone(); // all of the path is still there: a panel is forgotten before it goes, and those inside it first
	layoutAll_ = true;
	requestLayout();
}

void Window::recordForgotten(const Panel& panel) noexcept {
	if(watching_ == 0) return;
	try {
		forgotten_.push_back(&panel);
	} catch(...) { // no room: every panel counts as forgotten
		forgottenUncounted_ = true;
	}
}

void Window::forgetInPick(const Panel& panel) noexcept {
	if(picking_->candidate == &panel && picking_->offer(nullptr)) requestLayout(); // the next move finds one
	if(std::erase(picking_->added, &panel) > 0) requestLayout();
	if(picking_->pressedOn == &panel) picking_->pressedOn = nullptr;
	if(picking_->options.start == &panel) picking_->options.start = nullptr;
}

// Like CSS :hover, a panel counts as hovered while the pointer is over it or over any of its descendants
void Window::setHovered(Panel* panel) {
	if(panel == hovered_) return;

	std::vector<Panel*> before, after;
	for(Panel* p = hovered_; p; p = p->parent_) before.push_back(p);
	for(Panel* p = panel; p; p = p->parent_) after.push_back(p);
	hovered_ = panel;

	const ForgottenWatch watch(*this); // a handler may destroy any panel of either list
	for(Panel* p : before)             // left: innermost first
		if(std::ranges::find(after, p) == after.end() && !watch.forgot(p)) p->hoverEvent(false);
	for(Panel* p : std::views::reverse(after)) // entered: outermost first
		if(std::ranges::find(before, p) == before.end() && !watch.forgot(p)) p->hoverEvent(true);

	updateCursor();
	restartTooltip();
}

void Window::restartTooltip() {
	cancelTimer(std::exchange(tooltipTimer_, 0));
	if(tooltipShown_) {
		tooltipShown_ = false;
		requestLayout();
	}

	const Panel* owner = hovered_;
	while(owner && owner->tooltip().empty()) owner = owner->parent_;
	if(!owner || grabbed_) return;

	tooltipTimer_ = setTimer(tooltipDelayMs, [this, text = owner->tooltip()] {
		tooltipTimer_ = 0;
		if(!tooltip_) {
			tooltip_ = std::make_unique<Label>();
			tooltip_->attachTo(this);
			tooltip_->setColor(Color::hex(0x111827));
			tooltip_->setTextColor(colors::white);
			tooltip_->setPadding(6.0f);
			tooltip_->setFitToText(true, 320.0f);
			tooltip_->setWrap(true);
		}
		tooltip_->setText(text);
		tooltipShown_ = true;
		requestLayout(); // placed at the pointer by the next pass
	});
}

void Window::cancelTooltip() {
	if(!tooltipShown_ && !tooltipTimer_) return;
	cancelTimer(std::exchange(tooltipTimer_, 0));
	tooltipShown_ = false;
	requestLayout();
}

void Window::updateCursor() {
	const Panel* owner = grabbed_ ? grabbed_ : hovered_;
	const Cursor shape = picking_ || sketching_ ? Cursor::Crosshair
	                     : barUse_.panel        ? Cursor::Arrow
	                     : owner                ? owner->cursor()
	                                            : Cursor::Arrow;
	if(shape == currentCursor_) return;
	currentCursor_ = shape;
	if(native_) native_->setCursor(shape);
}

} // namespace affresco
