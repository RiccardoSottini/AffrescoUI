/// @file
/// Window::showListening(): the mark that says the microphone is on, which no screen can cover or hide, and what ends
/// the listening: Escape, the focus lost, a held press let go, a question, or the window closing.

#include "Confirmation.hpp"
#include "Listening.hpp"

#include "affresco/render/Clock.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace affresco {

namespace {

constexpr float topMargin = 24.0f;       ///< The mark's distance from the window's top, as the full-screen hint's.
constexpr float underHint = 8.0f;        ///< The room between the full-screen hint and the mark, below it.
constexpr float side = 14.0f;            ///< The pill's room beside what it holds.
constexpr float pillHeight = 34.0f;      ///< The pill's height.
constexpr float dotSize = 10.0f;         ///< The dot's diameter.
constexpr float dotGap = 8.0f;           ///< The room between the dot and the text.
constexpr float leastRoom = 4.0f;        ///< The room around the dot in the smallest window that shows it.
constexpr double holdSeconds = 0.5;      ///< A press held this long and let go was held to talk; a shorter one a tap.
constexpr double focusGraceMs = 3'000.0; ///< How long the focus has to come back once the microphone is on.

} // namespace

detail::ListeningLayer::ListeningLayer(const std::string& text)
    : pill_(&add<Panel>()), dot_(&pill_->add<Panel>()), text_(&pill_->add<Label>()) {
	setColor(colors::transparent);
	pill_->setColor(Color::hex(0x111827)); // the full-screen hint's colour
	pill_->setCornerRadii(CornerRadii::all(pillHeight / 2.0f));
	pill_->setBorder(1.0f, colors::white.withAlpha(0.35f)); // told from a dark screen too
	dot_->setColor(Color::hex(0xef4444));
	dot_->setCornerRadii(CornerRadii::all(dotSize / 2.0f));
	dot_->setSize(px(dotSize), px(dotSize));
	dot_->setPosition(px(side), px((pillHeight - dotSize) / 2.0f));
	text_->setColor(colors::transparent);
	text_->setTextColor(colors::white);
	text_->setFitToText(true, 480.0f);
	text_->setText(text);
	AccessibleState live;
	live.live = LiveRegion::Polite;
	text_->setAccessibleState(live);
}

bool detail::ListeningLayer::fits(int width, int height) noexcept {
	constexpr auto least = static_cast<int>(dotSize + 2.0f * leastRoom);
	return width >= least && height >= least;
}

void detail::ListeningLayer::place(float top, Vec2 window) {
	setSize(px(window.x), px(window.y));
	const Vec2 size{text_->measuredWidth(window.x), text_->measuredHeight(window.y)};
	const float whole = side + dotSize + dotGap + size.x + side;
	const bool worded = whole <= window.x && pillHeight <= window.y;
	const float height = std::min(pillHeight, window.y);
	const float width = worded ? whole : std::min(height, window.x); // the dot in a circle
	pill_->setSize(px(width), px(height));
	pill_->setCornerRadii(CornerRadii::all(std::min(width, height) / 2.0f));
	pill_->setPosition(px(std::round((window.x - width) / 2.0f)), px(std::max(std::min(top, window.y - height), 0.0f)));
	dot_->setPosition(px(worded ? side : (width - dotSize) / 2.0f), px((height - dotSize) / 2.0f));
	text_->setVisible(worded);
	dot_->setAccessibleLabel(worded ? std::string() : text_->text()); // said, if not shown
	text_->setPosition(px(side + dotSize + dotGap), px(std::round((pillHeight - size.y) / 2.0f)));
}

std::uint64_t Window::showListening(ListeningMark mark) {
	return isVisible() ? putListening(std::move(mark)) : 0; // on no screen, nobody would see it
}

std::uint64_t Window::putListening(ListeningMark mark) {
	if(listening_ || asking_ || shouldClose() || !detail::ListeningLayer::fits(width_, height_)) return 0;
	auto listening = std::make_unique<Listening>();
	listening->id = nextListening_++;
	listening->layer = std::make_unique<detail::ListeningLayer>(mark.text);
	listening->layer->attachTo(this);
	listening->mark = std::move(mark);
	if(leftHeld_) listening->heldSince = clock().seconds();
	listening_ = std::move(listening);
	requestLayout();
	return listening_->id;
}

void Window::listeningLive(std::uint64_t id) {
	if(!listening_ || listening_->id != id || listening_->live) return;
	listening_->live = true;
	if(!native_ || windowFocused_) return;
	// The system's own question had the focus: it comes back once answered, or the person went elsewhere
	listening_->graceTimer = setTimer(focusGraceMs, [this, id] {
		if(!listening_ || listening_->id != id) return;
		listening_->graceTimer = 0;
		if(!windowFocused_) endListening(ListeningEnd::Unfocused);
	});
}

void Window::hideListening(std::uint64_t id) {
	if(!listening_ || listening_->id != id) return;
	cancelTimer(listening_->graceTimer);
	listening_.reset();
	requestLayout();
}

void Window::endListening(ListeningEnd why) {
	if(!listening_) return;
	const bool atOnce = why == ListeningEnd::Cancelled || why == ListeningEnd::Closed;
	if(!atOnce && std::exchange(listening_->told, true)) return; // it is on its way off
	const std::uint64_t id = listening_->id;
	const std::function<void(ListeningEnd)> ended = listening_->mark.ended; // a copy: it may hide the mark
	if(ended) ended(why);
	if(atOnce) hideListening(id);
}

void Window::fitListening() {
	if(listening_ && !detail::ListeningLayer::fits(width_, height_)) endListening(ListeningEnd::Closed);
}

void Window::routeFocus(bool focused) {
	frameShowing(std::nullopt, focused);
	if(!focused && listening_ && listening_->live && listening_->graceTimer == 0) endListening(ListeningEnd::Unfocused);
}

bool Window::listeningKey(const KeyEvent& event) {
	if(event.key != Key::Escape) return false;
	if(event.action != Action::Press) { // the repeats and the release of the Escape that ended it
		const bool taken = listeningEscape_;
		if(event.action == Action::Release) listeningEscape_ = false;
		return taken;
	}
	listeningEscape_ = false; // the release of the one before went elsewhere
	if(!listening_ || asking_ || !routingOwnPress()) return false;
	listeningEscape_ = true;
	takeKey();
	endListening(ListeningEnd::Cancelled);
	return true;
}

void Window::listeningButton(const MouseButtonEvent& event) {
	if(event.button != MouseButton::Left) return;
	leftHeld_ = event.action == Action::Press;
	if(leftHeld_ || !listening_) return;
	const double now = clock().seconds();
	const double since = std::exchange(listening_->heldSince, std::nullopt).value_or(now); // none: not held to talk
	if(now - since >= holdSeconds) endListening(ListeningEnd::Released);
}

void Window::layoutListening() {
	if(!listening_ || !pickLayerVisible_) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const bool hinted = fullscreenHintShown_ && fullscreenHint_;
	const float top = hinted ? fullscreenHint_->frame().bottom + underHint : topMargin;
	listening_->layer->place(top, Vec2{width, height});
	const Rect area{0.0f, 0.0f, width, height};
	listening_->layer->layout(area, area, Vec2{width, height}, true);
	drawn_.push_back(listening_->layer.get());
}

} // namespace affresco
