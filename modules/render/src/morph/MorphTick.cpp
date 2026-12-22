/// @file
/// Morph's tick: a repeating 16 ms timer on the window's clock sets every presentation and ghost for the time since
/// the start, requests a frame, and at the end clears them all.

#include "morph/MorphCurves.hpp"
#include "morph/MorphState.hpp"

#include "affresco/render/Carry.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cstdint>

namespace affresco {

namespace {

using detail::MorphEntry;
using detail::MorphKind;
using detail::noIndex;

/// The tick's period: one frame at 60 Hz. A morph never draws more often.
constexpr double tickMs = 16.0;

/// The scale an enter grows from (D4).
constexpr float enterScale = 0.92f;

/// A tween's progress.
/// @param ms Its duration; 0 or less is over at once.
/// @param elapsedMs Milliseconds since the start.
/// @return 0 to 1.
[[nodiscard]] double progressOf(double ms, double elapsedMs) noexcept {
	return ms <= 0.0 ? 1.0 : std::clamp(elapsedMs / ms, 0.0, 1.0);
}

/// A move's progress: along its spring, or its curve.
/// @param entry The tween.
/// @param elapsedMs Milliseconds since the start.
/// @return 0 at the start, exactly 1 once its moves end; between, it may pass 1 (a settle, a bouncing spring).
[[nodiscard]] double moveProgressOf(const MorphEntry& entry, double elapsedMs) noexcept {
	if(!entry.spring) return detail::ease(entry.moveEasing, progressOf(entry.moveMs, elapsedMs));
	if(elapsedMs >= entry.moveMs) return 1.0; // settled: under 0.2% from its end, which it takes now
	return entry.spring->progressAt(elapsedMs / 1000.0);
}

/// A number between two others.
/// @param from At 0.
/// @param to At 1.
/// @param t How far, unclamped (a settle overshoots).
/// @return The number.
[[nodiscard]] float lerp(float from, float to, float t) noexcept { return from + (to - from) * t; }

/// The centre of a rectangle.
/// @param rect The rectangle.
/// @return Its centre.
[[nodiscard]] Vec2 centre(const Rect& rect) noexcept {
	return {(rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f};
}

/// A rectangle scaled about its centre.
/// @param rect The rectangle.
/// @param scale How much.
/// @return It, scaled.
[[nodiscard]] Rect scaled(const Rect& rect, float scale) noexcept {
	const Vec2 middle = centre(rect);
	const float halfWidth = rect.width() * scale * 0.5f;
	const float halfHeight = rect.height() * scale * 0.5f;
	return {middle.x - halfWidth, middle.y - halfHeight, middle.x + halfWidth, middle.y + halfHeight};
}

/// Blends the parts of a look that changed into a presentation.
/// @param entry The tween.
/// @param t The fade's progress, eased.
/// @param shown The presentation.
void blendLook(const MorphEntry& entry, float t, Presentation& shown) noexcept {
	const detail::MorphLook& a = entry.lookFrom;
	const detail::MorphLook& b = entry.lookTo;
	if(a.background != b.background) shown.background = Color::mix(a.background, b.background, t);
	if(a.foreground != b.foreground) shown.foreground = Color::mix(a.foreground, b.foreground, t);
	if(a.border != b.border) shown.border = Color::mix(a.border, b.border, t);
	if(a.borderWidth != b.borderWidth) shown.borderWidth = std::max(0.0f, lerp(a.borderWidth, b.borderWidth, t));
	if(a.evenRadius && b.evenRadius && a.radius != b.radius) shown.radius = std::max(0.0f, lerp(a.radius, b.radius, t));
	shown.alpha *= lerp(entry.alphaFrom, 1.0f, t);
}

/// Adds the panels of a subtree that have a presentation.
/// @param panel The subtree's root.
/// @param links Where to add them.
void collectPresented(const Panel& panel, std::vector<const Panel*>& links) { // NOLINT(misc-no-recursion)
	if(panel.hasPresentation()) links.push_back(&panel);
	for(const auto& child : panel.children()) collectPresented(*child, links);
}

} // namespace

Morph::Impl::~Impl() { disarm(); }

void Morph::Impl::apply(double elapsedMs) {
	if(generation != window.treeGeneration_) relink();
	leaveCarried();
	for(MorphEntry& entry : entries) applyEntry(entry, elapsedMs);
	applyGhosts(elapsedMs);
	window.carry().refresh(); // a part carried inside a mover stays under the pointer
	++statistics.frames;
	window.requestFrame();
}

void Morph::Impl::applyEntry(MorphEntry& entry, double elapsedMs) {
	const auto move = static_cast<float>(moveProgressOf(entry, elapsedMs));
	const auto fade = static_cast<float>(detail::ease(entry.fadeEasing, progressOf(entry.ms, elapsedMs)));
	const Vec2 carried = entry.carrier == noIndex ? Vec2{} : entries[entry.carrier].total;
	Presentation shown;
	entry.total = carried;
	if((entry.kinds & MorphKind::moves) != 0) {
		const Rect& a = entry.from;
		const Rect& b = entry.to;
		entry.total = {lerp(a.left, b.left, move) - b.left, lerp(a.top, b.top, move) - b.top};
		const float width = std::max(0.0f, lerp(a.width(), b.width(), move));
		const float height = std::max(0.0f, lerp(a.height(), b.height(), move));
		if(width != b.width() || height != b.height()) shown.box = Rect{b.left, b.top, b.left + width, b.top + height};
	} else if((entry.kinds & MorphKind::enters) != 0) {
		entry.scale = lerp(enterScale, 1.0f, fade);
		shown.box = scaled(entry.to, entry.scale);
		shown.alpha *= fade;
	} else if((entry.kinds & MorphKind::entersInside) != 0) { // drawn towards the enter's centre as it grows
		const MorphEntry& enter = entries[entry.enter];
		const Vec2 mine = centre(entry.to);
		const Vec2 theirs = centre(enter.to);
		entry.total = {enter.total.x + (mine.x - theirs.x) * (enter.scale - 1.0f),
		               enter.total.y + (mine.y - theirs.y) * (enter.scale - 1.0f)};
	}
	shown.dx = entry.total.x - carried.x;
	shown.dy = entry.total.y - carried.y;
	if((entry.kinds & MorphKind::fadesOver) != 0) shown.alpha *= fade; // over the ghost of its old words or backdrop
	if((entry.kinds & MorphKind::blendsLook) != 0) blendLook(entry, fade, shown);
	shown.flight = (entry.kinds & MorphKind::flies) != 0;
	if(entry.panel) entry.panel->presentation() = shown; // allocated at the plan: no allocation here
}

void Morph::Impl::applyGhosts(double elapsedMs) {
	for(std::size_t i = 0; i < ghosts.size(); ++i) {
		const detail::MorphGhostPlan& plan = ghostPlans[i];
		Ghost& ghost = ghosts[i];
		ghost.alpha = static_cast<float>(1.0 - detail::ease(plan.easing, progressOf(plan.ms, elapsedMs)));
		if(plan.entry == noIndex) continue;
		const MorphEntry& entry = entries[plan.entry]; // a text fade's old words move with their panel
		const float dx = entry.to.left + entry.total.x - entry.from.left;
		const float dy = entry.to.top + entry.total.y - entry.from.top;
		ghost.at = {ghost.from.left + dx, ghost.from.top + dy, ghost.from.right + dx, ghost.from.bottom + dy};
	}
}

void Morph::Impl::tick() {
	timer = 0;
	const double now = elapsed();
	if(now >= longestMs) return finish();
	apply(now);
	arm();
}

void Morph::Impl::arm() {
	if(timer == 0) timer = window.setTimer(tickMs, [this] { tick(); });
}

void Morph::Impl::disarm() noexcept {
	if(timer == 0) return;
	window.cancelTimer(timer);
	timer = 0;
}

void Morph::Impl::finish() {
	const bool drawn = active || !ghosts.empty();
	clearPresentations();
	entries.clear();
	ghosts.clear();
	ghostPlans.clear();
	disarm();
	active = false;
	heldProgress = 0.0;
	if(drawn) window.requestFrame(); // the settled frame
}

void Morph::Impl::clearPresentations() {
	if(generation != window.treeGeneration_) relink();
	leaveCarried();
	for(MorphEntry& entry : entries)
		if(entry.panel) entry.panel->clearPresentation();
	window.carry().refresh();
}

void Morph::Impl::leaveCarried() noexcept {
	const Panel* carried = carriedPart();
	if(!carried) return;
	for(MorphEntry& entry : entries)
		if(entry.panel == carried) entry.panel = nullptr; // its offset still adds up for its children's entries
}

void Morph::Impl::relink() {
	// Only the panels that have a presentation can be an entry's: a panel built since has none, even at a freed
	// panel's address, and the key check covers a presented panel that took another's address.
	generation = window.treeGeneration_;
	links.clear();
	collectPresented(window.root(), links);
	std::ranges::sort(links);
	for(MorphEntry& entry : entries) {
		if(!entry.panel) continue;
		const bool kept = std::ranges::binary_search(links, static_cast<const Panel*>(entry.panel));
		if(!kept || entry.panel->morphKey() != entry.key) entry.panel = nullptr;
	}
}

double Morph::Impl::elapsed() const noexcept {
	if(held) return heldProgress * longestMs;
	return (window.clock().seconds() - startSeconds) * 1000.0;
}

} // namespace affresco
