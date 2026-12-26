/// @file
/// Window: focus, timers, deferred tasks, layout, overlays and drawing; its input, hover and tooltips are in
/// WindowInput.cpp, and where an overlay goes in WindowOverlay.cpp. Nothing here calls the windowing system or OpenGL:
/// the OS window is a platform::NativeWindow and drawing a detail::Renderer, and a headless window has neither.

#include "Choosing.hpp"
#include "Confirmation.hpp"
#include "Frame.hpp"
#include "Headless.hpp"
#include "Listening.hpp"
#include "Picking.hpp"
#include "Sculpting.hpp"
#include "Sketching.hpp"
#include "Toolboxing.hpp"
#include "Touching.hpp"

#include "paint/GeometryCache.hpp"
#include "paint/Renderer.hpp"
#include "paint/RetainedGeometry.hpp"
#include "detail/Ppm.hpp"
#include "platform/Accessibility.hpp"
#include "platform/Platform.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/render/Bitmap.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr std::size_t maxClipboard = std::size_t{64} << 20U; ///< The most bytes a paste reads from the clipboard.
constexpr double fullscreenHintMs = 4000.0;                  ///< How long the hint that Esc leaves full screen stays.

/// Cuts clipboard text to maxClipboard bytes, at the start of a character so none is split.
/// @param text The clipboard's text.
/// @return The text, or its first part.
std::string capped(std::string text) {
	if(text.size() <= maxClipboard) return text;
	std::size_t end = maxClipboard;
	// Back over continuation bytes (10xxxxxx), at most the three of a four-byte character
	for(int i = 0; i < 3 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U; ++i) --end;
	text.resize(end);
	return text;
}

} // namespace

platform::NativeWindow& platform::NativeWindow::of(Window& window) { return *window.native_; }

void platform::NativeWindow::resized(Window& window, int width, int height) { window.resized(width, height); }

void platform::NativeWindow::refresh(Window& window) { window.refresh(); }

void platform::NativeWindow::framebufferResized(Window& window) { window.requestFrame(); }

void platform::NativeWindow::displayChanged(Window& window, float scale) {
	window.routeDisplay({scale, window.colorScheme(), window.reducedMotion(), window.reducedTransparency()});
}

void platform::NativeWindow::dropped(Window& window, const DropEvent& event) { window.routeDrop(event); }

void platform::NativeWindow::chosen(Window& window, std::function<void()> run) { window.runChosen(std::move(run)); }

bool platform::NativeWindow::closeRequested(Window& window) { return window.routeCloseRequest(); }

void platform::NativeWindow::focusChanged(Window& window, bool focused) { window.routeFocus(focused); }

Window::Window(std::unique_ptr<platform::NativeWindow> native, std::unique_ptr<detail::Renderer> renderer,
               const Clock& clock, std::string title, int width, int height)
    : native_(std::move(native)), renderer_(std::move(renderer)), clock_(&clock), title_(std::move(title)),
      width_(width), height_(height) {
	root_.attachTo(this);
	if(native_) {
		scale_ = native_->contentScale();
		native_->connect(*this);
		accessibility_ = platform::createAccessibilityAdapter(*this);
	}
}

Window::~Window() {
	endListening(ListeningEnd::Closed); // the microphone goes off with its mark: who turned it on hears of it
	picking_.reset();   // ends without its callback; its layer forgets itself while the window is whole
	sketching_.reset(); // and so does a drawing
	choosing_.reset();  // and so does a choice, and the mark
	sculpting_.reset(); // and sculpting
	marking_.reset();
	toolbox_.reset();       // and so does the Toolbox
	frame_.reset();         // and the frame
	accessibility_.reset(); // before the panels it reads go
	// GL objects owned by the renderer are deleted in this window's context
	if(native_) native_->makeCurrent();
	renderer_.reset();
}

GLFWwindow* Window::nativeHandle() const noexcept {
	return native_ ? static_cast<GLFWwindow*>(native_->handle()) : nullptr;
}

/* Properties */

void Window::setTitle(std::string title) {
	title_ = std::move(title);
	if(native_) native_->setTitle(title_);
}

void Window::setIcon(std::shared_ptr<const Bitmap> icon) {
	icon_ = std::move(icon);
	if(native_) native_->setIcon(icon_.get());
}

void Window::setLayoutSize(int width, int height) {
	if(width != width_ || height != height_) resized(width, height);
}

void Window::setSize(int width, int height) {
	const int clampedWidth = std::max(width, minWidth_);
	const int clampedHeight = std::max(height, minHeight_);
	if(native_) {
		native_->setSize(clampedWidth, clampedHeight); // macOS reports the size at once: resized()
		// X11 and Wayland report it only with their next events, which a scenario's steps don't wait for
		if(clampedWidth != width_ || clampedHeight != height_) resized(clampedWidth, clampedHeight);
	} else {
		resized(clampedWidth, clampedHeight); // headless: as the OS would
	}
	requestLayout();
}

void Window::setMinSize(int minWidth, int minHeight) {
	minWidth_ = minWidth;
	minHeight_ = minHeight;
	if(native_) native_->setMinSize(minWidth_, minHeight_);

	if(width_ < minWidth_ || height_ < minHeight_) setSize(width_, height_);
}

bool Window::isVisible() const { return native_ ? native_->isVisible() : visible_; }

void Window::setVisible(bool visible) {
	if(!visible) { // a pick or a choice ends with its window, without its callback; a drawing is cancelled
		endPick();
		finishSketch(std::nullopt);
		endChoose();
		endListening(ListeningEnd::Closed);
	}
	if(native_) native_->setVisible(visible);
	else visible_ = visible;
}

bool Window::shouldClose() const { return native_ ? native_->shouldClose() : closing_; }

void Window::setShouldClose(bool close) {
	if(close) {
		endPick();
		finishSketch(std::nullopt);
		endChoose();
		endListening(ListeningEnd::Closed);
	} else {
		closeAnnounced_ = false; // opened again: its next closing is announced too, even before the loop sees it open
	}
	if(native_) native_->setShouldClose(close);
	else closing_ = close;
}

bool Window::routeCloseRequest() {
	++routing_;
	CloseRequest request;
	onCloseRequested(request);
	if(!request.keepOpen) setShouldClose(true);
	if(--routing_ == 0) runDeferred();
	return !request.keepOpen;
}

void Window::focus() {
	setShouldClose(false);
	setVisible(true);
	if(native_) native_->focus();
}

bool Window::isFullscreen() const { return native_ ? native_->isFullscreen() : fullscreen_; }

void Window::setFullscreen(bool fullscreen) {
	const bool was = isFullscreen();
	if(native_) native_->setFullscreen(fullscreen);
	else fullscreen_ = fullscreen;
	if(fullscreen != was) showFullscreenHint(fullscreen);
}

// A screen can draw anything over the whole display, a system dialog's look too: the way out is told by the window
void Window::showFullscreenHint(bool shown) {
	cancelTimer(std::exchange(fullscreenHintTimer_, 0));
	if(shown) {
		if(!fullscreenHint_) {
			fullscreenHint_ = std::make_unique<Label>();
			fullscreenHint_->attachTo(this);
			fullscreenHint_->setColor(Color::hex(0x111827));
			fullscreenHint_->setTextColor(colors::white);
			fullscreenHint_->setPadding(10.0f);
			fullscreenHint_->setFitToText(true, 480.0f);
			fullscreenHint_->setText("Press Esc to leave full screen");
		}
		fullscreenHintTimer_ = setTimer(fullscreenHintMs, [this] {
			fullscreenHintTimer_ = 0;
			showFullscreenHint(false);
		});
	}
	fullscreenHintShown_ = shown;
	invalidate();
}

/* Desktop */

bool Window::setMenuBar(std::vector<MenuItem> menus) {
	menus_ = std::move(menus);
	nativeMenuBar_ = native_ && native_->setMenuBar(menus_);
	return nativeMenuBar_;
}

std::vector<std::string> Window::chooseFiles(const FileDialog& dialog) {
	if(fileDialogHandler_) return fileDialogHandler_(dialog);
	return native_ ? native_->chooseFiles(dialog) : std::vector<std::string>{};
}

void Window::setFileDialogHandler(FileDialogHandler handler) { fileDialogHandler_ = std::move(handler); }

bool Window::fileDialogs() const { return fileDialogHandler_ || (native_ && native_->fileDialogs()); }

void Window::resized(int width, int height) {
	width_ = width;
	height_ = height;
	requestLayout(); // the root's size changes, and with it what depends on it
	damageAll_ = true;
	fitListening();
	onResize(ResizeEvent{width, height});
}

void Window::refresh() {
	redrawDirty_ = true;
	render();
}

/* Content */

void Window::setFocus(Panel* panel) {
	if(panel == focused_) return;

	Panel* previous = std::exchange(focused_, panel);
	focusVisible_ = keyInput_;
	if(focusRing_) requestLayout();
	if(previous) previous->focusEvent(false);
	if(focused_) focused_->focusEvent(true);
	if(accessibility_) accessibility_->focusChanged();
}

void Window::setFocusRing(std::optional<FocusRing> ring) {
	focusRing_ = ring;
	requestLayout();
}

void Window::routePaste(std::string utf8) {
	if(utf8.empty()) return;
	// The clipboard is its own again even if a handler throws
	const std::unique_ptr<std::optional<std::string>, void (*)(std::optional<std::string>*)> ends(
	    &pasted_, [](std::optional<std::string>* pasted) { pasted->reset(); });
	pasted_ = capped(std::move(utf8));
	KeyEvent press{Key::V, 0, Action::Press, Mods{detail::commandModifier}};
	routeKey(press);
	press.action = Action::Release;
	routeKey(press);
}

std::string Window::clipboardText() const {
	if(pasted_) return *pasted_;
	return capped(native_ ? native_->clipboardText() : clipboard_);
}

void Window::setClipboardText(const std::string& utf8) {
	if(native_) native_->setClipboardText(utf8);
	else clipboard_ = utf8;
}

// Decoded within the default limits: what another app copied is input like any file
std::shared_ptr<const Bitmap> Window::clipboardImage() const {
	if(pasted_) return nullptr; // it is text
	if(!native_) return clipboardImage_;
	const Bitmap::Limits limits;
	const std::vector<std::uint8_t> png = native_->clipboardImagePng(limits.fileBytes);
	if(png.empty()) return nullptr;
	try {
		return Bitmap::decode(png, limits);
	} catch(const std::exception& error) {
		log(LogLevel::Warning, std::string("AffrescoUI: the clipboard's image can't be read: ") + error.what());
		return nullptr;
	}
}

bool Window::setClipboardImage(const std::shared_ptr<const Bitmap>& image) {
	if(!image) return false;
	if(native_) return native_->setClipboardImage(*image);
	clipboardImage_ = image;
	return true;
}

void Window::setDefaultFont(std::shared_ptr<const Font> font) {
	defaultFont_ = std::move(font);
	invalidate();
}

Panel* Window::panelAt(Vec2 point) {
	updateLayout();
	if(asking_) { // the question covers the window: nothing under it is hit
		Panel* hit = asking_->backdrop->hitTest(point);
		return hit ? hit : asking_->backdrop.get();
	}
	for(const auto& overlay : std::views::reverse(overlays_)) // above everything, the latest on top
		if(Panel* hit = overlay->hitTest(point)) return hit;
	return root_.hitTest(point);
}

/* Rendering */

void Window::updateLayout() {
	if(!layoutDirty_) return;

	const auto width = static_cast<float>(width_);
	const auto height = static_cast<float>(height_);

	// The root always fills the window
	root_.width_ = px(width);
	root_.height_ = px(height);
	layingOut_ = true;
	const Rect area{0.0f, 0.0f, width, height};
	const Rect placed{0.0f, 0.0f - lifted_, width, height - lifted_}; // moved up, out of an on-screen keyboard's way

	// A panel anchored to a later one (not placed yet) is placed again in a second pass, from the first pass's frames
	forwardAnchor_ = false;
	for(int pass = 0; pass < 2 && (pass == 0 || forwardAnchor_); ++pass) {
		++layoutPass_;
		forwardAnchor_ = false;
		root_.layout(placed, area, Vec2{width, height}, true);
		overlays_.clear();
		snapshots_.clear();
		layoutOverlays(root_);
	}
	layoutAll_ = false;
	morph_.afterLayout(); // plans a morph from a capture, once the change is laid out: before the window's own layers
	carry_.refresh();     // the part carried, drawn where it was if its place moved

	if(tooltipShown_ && tooltip_) {
		const Vec2 size{tooltip_->measuredWidth(width), tooltip_->measuredHeight(height)};
		const float left = std::clamp(cursor_.x + 12.0f, 0.0f, std::max(width - size.x - 4.0f, 0.0f));
		float top = cursor_.y + 20.0f;
		if(top + size.y > height) top = cursor_.y - size.y - 8.0f;
		tooltip_->layout(Rect{left, top, left + size.x, top + size.y}, area, Vec2{width, height}, true);
	}
	layoutFocusRing();
	if(fullscreenHintShown_ && fullscreenHint_) { // above the overlays, at the top's centre
		const Vec2 size{fullscreenHint_->measuredWidth(width), fullscreenHint_->measuredHeight(height)};
		const float left = std::round(std::max((width - size.x) / 2.0f, 0.0f));
		fullscreenHint_->layout(Rect{left, 24.0f, left + size.x, 24.0f + size.y}, area, Vec2{width, height}, true);
		drawn_.push_back(fullscreenHint_.get());
	}
	layoutInspection();
	layoutSculpt();  // above every overlay and the inspection layer, below a pick
	layoutSketch();  // and a drawing, below the pick too
	layoutPick();    // above every overlay and the inspection layer, below the question
	layoutChoice();  // so is a choice, and the mark
	layoutToolbox(); // and above them, the Toolbox
	layoutFrame();   // then the frame a host draws around the window
	layoutListening(); // and above that, that the microphone is on
	layoutConfirmation();
	layingOut_ = false;

	layoutDirty_ = false;
}

void Window::layoutFocusRing() {
	drawn_ = overlays_;
	if(!focusRing_ || !focusVisible() || !focused_->isShown()) return;
	if(!ring_) {
		ring_ = std::make_unique<Panel>();
		ring_->attachTo(this);
		ring_->setColor(colors::transparent);
	}
	const FocusRing& ring = *focusRing_;
	const float out = ring.offset + ring.width;
	const auto around = [out](float radius) { return radius > 0.0f ? radius + out : 0.0f; };
	const CornerRadii& radii = focused_->cornerRadii();
	ring_->setBorder(ring.width, ring.color);
	ring_->setCornerRadii(
	    {around(radii.topLeft), around(radii.topRight), around(radii.bottomRight), around(radii.bottomLeft)});

	const Rect& f = focused_->frame_;
	const Rect box{f.left - out, f.top - out, f.right + out, f.bottom + out};
	ring_->width_ = px(box.right - box.left);
	ring_->height_ = px(box.bottom - box.top);
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	ring_->layout(box, Rect{0.0f, 0.0f, width, height}, Vec2{width, height}, true);
	drawn_.push_back(ring_.get());
}

void Window::layoutInspection() {
	if(!inspection_ || !inspection_->isVisible()) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	inspection_->width_ = px(width);
	inspection_->height_ = px(height);
	inspection_->layout(area, area, Vec2{width, height}, true);
	drawn_.push_back(inspection_.get());
}

void Window::setInspection(std::unique_ptr<Panel> layer) {
	inspection_ = std::move(layer); // the one before forgets itself
	if(inspection_) inspection_->attachTo(this);
	requestLayout();
}

// Pre-order, after the tree: an overlay's own overlays come after it, so they are drawn on top of it
void Window::layoutOverlays(Panel& panel) {
	if(!panel.overlaysBelow_) return; // known from the panel's last layout, which a skipped subtree keeps
	for(auto& child : panel.children_) {
		// Drawn into an image, the overlays inside it left out
		if(child->snapshot_) {
			if(child->geometry_ && child->geometry_->recorded) { // where it drew before it was one is damage
				detail::addTo(damage_, detail::screenReachOf(*child->geometry_));
				child->geometry_->recorded = false;
			}
			layoutSnapshot(*child, false);
			snapshots_.push_back(child.get());
			continue;
		}
		if(child->overlay_) {
			layoutOverlay(*child, panel);
			overlays_.push_back(child.get());
		}
		layoutOverlays(*child);
	}
}

detail::Frame Window::frame() noexcept {
	return {root_,
	        drawn_,
	        tooltipShown_ ? tooltip_.get() : nullptr,
	        width_,
	        height_,
	        layoutPass_,
	        paintGeneration_,
	        damage_,
	        damageAll_,
	        false,
	        morph_.ghosts(),
	        reducedTransparency_};
}

void Window::draw() {
	native_->makeCurrent();
	updateLayout();
	refreshSnapshots();
	// On HiDPI screens the framebuffer has more pixels than the window has units
	renderer_->draw(frame(), native_->framebufferSize());
	clearDamage();
}

void Window::defer(std::function<void()> task) {
	deferred_.push_back(std::move(task));
	if(routing_ == 0) requestFrame(); // make sure a frame comes, which runs it
}

void Window::runDeferred() {
	// Tasks may defer more tasks: keep going until there are none
	while(!deferred_.empty()) {
		std::vector<std::function<void()>> tasks;
		tasks.swap(deferred_);
		for(const auto& task : tasks) task();
	}
}

std::uint64_t Window::setTimer(double delayMs, std::function<void()> task) {
	const std::uint64_t id = nextTimerId_++;
	timers_.push_back({id, clock_->seconds() + std::max(delayMs, 0.0) / 1000.0, std::move(task)});
	if(native_) native_->wake(); // the event loop recomputes how long it may sleep
	return id;
}

void Window::cancelTimer(std::uint64_t id) {
	std::erase_if(timers_, [id](const Timer& timer) { return timer.id == id; });
	if(dueTimers_)
		for(Timer& timer : *dueTimers_)
			if(timer.id == id) timer.task = nullptr;
}

std::optional<double> Window::secondsToNextTimer() const {
	if(timers_.empty()) return std::nullopt;
	double due = timers_.front().due;
	for(const Timer& timer : timers_) due = std::min(due, timer.due);
	return std::max(due - clock_->seconds(), 0.0);
}

// Each due timer runs once, earliest first; tasks may set new timers, which wait for the next call. The due timers are
// taken out and sorted once (a document can set thousands), and a task can still cancel the ones after it:
// cancelTimer() reaches them through dueTimers_.
void Window::runTimers() {
	const double now = clock_->seconds();
	const auto firstDue = std::ranges::partition(timers_, [now](const Timer& t) { return t.due > now; }).begin();
	if(firstDue == timers_.end()) return;
	std::vector<Timer> due(std::make_move_iterator(firstDue), std::make_move_iterator(timers_.end()));
	timers_.erase(firstDue, timers_.end());
	// Timers due at the same time run in the order they were set
	std::ranges::sort(due, [](const Timer& a, const Timer& b) { return a.due != b.due ? a.due < b.due : a.id < b.id; });

	// Points at this call's list while it runs, even if a task throws (a task may also render() again)
	class Running {
	public:
		// Points current (dueTimers_) at list (this call's due timers)
		Running(std::vector<Timer>*& current, std::vector<Timer>* list)
		    : current_(current), outer_(std::exchange(current, list)) {}
		// Restores dueTimers_
		~Running() { current_ = outer_; }
		Running(const Running&) = delete;
		Running& operator=(const Running&) = delete;
		Running(Running&&) = delete;
		Running& operator=(Running&&) = delete;

	private:
		std::vector<Timer>*& current_; // dueTimers_
		std::vector<Timer>* outer_;    // what it was before
	};
	const Running running(dueTimers_, &due);
	for(Timer& timer : due)
		if(const auto task = std::exchange(timer.task, nullptr)) task(); // empty: cancelled by an earlier task
}

void Window::render() {
	runTimers();
	runDeferred();
	if(keyboard_ != TextEntry::None || lifted_ != 0.0f) keepEntryVisible();
	if(accessibility_) accessibility_->poll();
	if(!redrawDirty_) return;

	drawAndPresent();
	redrawDirty_ = false;
	if(accessibility_) accessibility_->frameDrawn();
}

void Window::drawAndPresent() {
	const auto start = std::chrono::steady_clock::now(); // real time, whatever clock() says
	// The before picture is what the window shows now: the frame drawn last, copied before this one draws over it.
	// Headless, there is none to take, and the controller is told so all the same: it never waits for one
	const bool before = morph_.wantsBeforePicture();
	if(renderer_) {
		native_->makeCurrent();
		if(before) renderer_->keepBeforePicture();
		else if(!morph_.running() && morph_.ghosts().empty()) renderer_->dropBeforePicture();
		draw();
		native_->present();
	} else {
		updateLayout(); // headless: the frame is laid out, never drawn
	}
	if(before) morph_.beforePictureTaken();
	++statistics_.frames;
	statistics_.frameMilliseconds =
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	statistics_.drawCalls = renderer_ ? renderer_->drawCalls() : 0;
	const detail::BackdropCounts backdrops = renderer_ ? renderer_->backdropCounts() : detail::BackdropCounts{};
	statistics_.backdropPasses = backdrops.passes;
	statistics_.backdropPixels = backdrops.pixels;
	statistics_.backdropFallbacks = backdrops.fallbacks;
}

bool Window::saveScreenshot(const std::filesystem::path& path) {
	if(!renderer_) return false;
	runDeferred(); // pending UI updates belong in the picture
	draw();        // into the back buffer, without presenting it

	const platform::PixelSize size = native_->framebufferSize();
	return detail::writePpm(path, size.width, size.height, renderer_->readBack(size));
}

bool Window::saveScreenshot(const std::filesystem::path& path, float scale, bool presented) {
	const std::optional<platform::PixelSize> size = detail::scaledSize(width_, height_, scale);
	if(!renderer_ || !size) return false;
	runDeferred();
	native_->makeCurrent(); // the image is created in it
	updateLayout();
	refreshSnapshots();

	detail::Frame picture = frame();
	picture.presented = presented; // else as the app settles: without the presentations and the ghosts
	const std::vector<std::uint8_t> pixels = renderer_->drawOffscreen(picture, *size);
	clearDamage();
	return detail::writePpm(path, size->width, size->height, pixels);
}

} // namespace affresco
