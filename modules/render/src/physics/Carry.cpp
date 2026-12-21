/// @file
/// Carry: its calls and its spring. The part's top left trails a target (the pointer less where it was grabbed) on
/// its momentum's spring, evaluated in closed form at fixed steps of the window's clock, so every frame is a pure function
/// of that clock and of the pointer's moves; a timer draws it while it moves, and stops once it settles.

#include "physics/Carry.hpp"

#include "affresco/render/Morph.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace affresco {

namespace {

/// Whether both coordinates of a point are finite: a pointer that isn't is ignored.
/// @param point The point.
/// @return true if they are.
[[nodiscard]] bool finite(Vec2 point) noexcept { return std::isfinite(point.x) && std::isfinite(point.y); }

/// The offsets the presentations of a panel's ancestors add to where it is drawn.
/// @param panel The panel.
/// @return Their sum, in window units.
[[nodiscard]] Vec2 ancestorsOffset(const Panel& panel) noexcept {
	Vec2 offset;
	for(const Panel* at = panel.parent(); at; at = at->parent()) {
		const Presentation& shown = at->presentation();
		offset.x += shown.dx;
		offset.y += shown.dy;
	}
	return offset;
}

/// How far along a ray a point can go before it leaves a rectangle.
/// @param from The ray's start, inside the rectangle.
/// @param direction Its direction, of length 1.
/// @param area The rectangle.
/// @return The distance to its first edge.
[[nodiscard]] double reach(Vec2 from, Vec2 direction, const Rect& area) noexcept {
	double most = std::numeric_limits<double>::infinity();
	const auto limit = [&most](double start, double towards, double low, double high) {
		if(towards > 0.0) most = std::min(most, (high - start) / towards);
		else if(towards < 0.0) most = std::min(most, (low - start) / towards);
	};
	limit(from.x, direction.x, area.left, area.right);
	limit(from.y, direction.y, area.top, area.bottom);
	return std::max(most, 0.0);
}

} // namespace

/* Carry::Impl */

Carry::Impl::~Impl() { disarm(); }

void Carry::Impl::lift(Panel& carried, Vec2 pointer) {
	part = &carried;
	values = detail::springValues(carried.momentum()->spring);
	spring = detail::Spring::of(*carried.momentum());
	const Presentation& shown = std::as_const(carried).presentation(); // a morph may be moving it: from there
	const Vec2 above = ancestorsOffset(carried);
	const Vec2 drawn{carried.frame().left + above.x + shown.dx, carried.frame().top + above.y + shown.dy};
	grab = {pointer.x - drawn.x, pointer.y - drawn.y};
	target = drawn;
	x = y = {};
	startSeconds = window.clock().seconds();
	steps = 0;
	sampled = 0;
	sample(pointer);
	carried.presentation() = Presentation{}; // a morph's box, colours and fades give way: the carry draws it now
	present();
	window.requestFrame(); // lifted: in flight, drawn above the rest
	++statistics.carries;
	++statistics.frames;
}

void Carry::Impl::advance() noexcept {
	if(!spring) return; // nothing carried
	const double since = std::max(window.clock().seconds() - startSeconds, 0.0);
	const auto due = static_cast<std::uint64_t>(std::floor(since / stepSeconds + 1e-9));
	if(due <= steps) return;
	// The target holds still between the pointer's moves, so the closed form takes every step at once, exactly
	const double seconds = static_cast<double>(due - steps) * stepSeconds;
	x = spring->after(x, seconds);
	y = spring->after(y, seconds);
	statistics.steps += due - steps;
	steps = due;
}

Vec2 Carry::Impl::position() const noexcept {
	return {static_cast<float>(target.x + x.displacement), static_cast<float>(target.y + y.displacement)};
}

bool Carry::Impl::present() const {
	const Vec2 at = position();
	const Vec2 above = ancestorsOffset(*part);
	const float dx = at.x - part->frame().left - above.x;
	const float dy = at.y - part->frame().top - above.y;
	const Presentation& shown = std::as_const(*part).presentation();
	if(part->hasPresentation() && shown.dx == dx && shown.dy == dy && shown.flight) return false;
	Presentation& moved = part->presentation();
	moved.dx = dx;
	moved.dy = dy;
	moved.flight = true;
	return true;
}

bool Carry::Impl::settled() const noexcept {
	return std::fabs(x.displacement) < settledDistance && std::fabs(y.displacement) < settledDistance &&
	       std::fabs(x.velocity) < settledSpeed && std::fabs(y.velocity) < settledSpeed;
}

void Carry::Impl::tick() {
	timer = 0;
	advance();
	const bool still = settled();
	if(still) x = y = {}; // at its target exactly: the last frame
	if(present()) {
		window.requestFrame();
		++statistics.frames;
	}
	if(!still) arm();
}

void Carry::Impl::arm() {
	if(timer == 0) timer = window.setTimer(tickMs, [this] { tick(); });
}

void Carry::Impl::disarm() noexcept {
	if(timer == 0) return;
	window.cancelTimer(timer);
	timer = 0;
}

void Carry::Impl::letGo(bool land) {
	Panel& carried = *part;
	part = nullptr; // no longer left out of morphs: the capture records it where it is drawn
	spring.reset();
	disarm();
	if(land) window.morph().capture(MorphCause::Drop);
	carried.clearPresentation(); // drawn at its place unless the morph flies it there
	window.requestFrame();
}

void Carry::Impl::sample(Vec2 point) noexcept {
	samples[sampled % sampleCount] = {window.clock().seconds(), point};
	++sampled;
}

Vec2 Carry::Impl::releaseVelocity() const noexcept {
	if(sampled < 2U) return {};
	const detail::PointerSample& last = samples[(sampled - 1U) % sampleCount];
	const double from = last.seconds - sampleSeconds;
	// The newest sample at or before the window's start (of two at one time, the later), else the oldest kept. A
	// pointer sends no event while still, so a longer gap is a pause, not a slow move: the throw starts after it
	const std::size_t first = sampled - std::min(sampled, sampleCount);
	std::size_t at = sampled - 1U;
	while(at > first && samples[at % sampleCount].seconds > from &&
	      samples[at % sampleCount].seconds - samples[(at - 1U) % sampleCount].seconds <= stillSeconds)
		--at;
	const detail::PointerSample& before = samples[at % sampleCount];
	detail::PointerSample start = before;
	if(before.seconds < from) { // the pointer at the window's start: between it and the next, which is after it
		const detail::PointerSample& after = samples[(at + 1U) % sampleCount];
		const double share = (from - before.seconds) / (after.seconds - before.seconds);
		start.seconds = from;
		start.point = {static_cast<float>(before.point.x + (after.point.x - before.point.x) * share),
		               static_cast<float>(before.point.y + (after.point.y - before.point.y) * share)};
	}
	const double seconds = last.seconds - start.seconds;
	if(seconds < 1e-4) return {}; // every sample at one time: no time to measure a speed over
	return {static_cast<float>((last.point.x - start.point.x) / seconds),
	        static_cast<float>((last.point.y - start.point.y) / seconds)};
}

CarryLanding Carry::Impl::landingOf(Vec2 pointer, Vec2 velocity) const noexcept {
	CarryLanding landing{pointer, velocity, false};
	const double speed = std::hypot(static_cast<double>(velocity.x), static_cast<double>(velocity.y));
	if(!(speed > flickSpeed)) return landing;
	landing.flick = true;
	const Rect area{0.0f, 0.0f, static_cast<float>(window.width()), static_cast<float>(window.height())};
	const Vec2 from{std::clamp(pointer.x, area.left, area.right), std::clamp(pointer.y, area.top, area.bottom)};
	const double deceleration =
	    leastDeceleration + (mostDeceleration - leastDeceleration) * std::clamp(values.friction, 0.0, 1.0);
	const Vec2 direction{static_cast<float>(velocity.x / speed), static_cast<float>(velocity.y / speed)};
	const double distance = std::min(speed * speed / (2.0 * deceleration), reach(from, direction, area));
	landing.point = {static_cast<float>(from.x + direction.x * distance),
	                 static_cast<float>(from.y + direction.y * distance)};
	return landing;
}

/* Carry */

Carry::Carry(Window& window) : impl_(std::make_unique<Impl>(window)) {}

Carry::~Carry() = default;

void Carry::start(Panel& part, Vec2 pointer) {
	if(impl_->part || !part.momentum() || !finite(pointer)) return;
	impl_->lift(part, pointer);
}

void Carry::move(Vec2 pointer) {
	Impl& impl = *impl_;
	if(!impl.part || !finite(pointer)) return;
	impl.sample(pointer);
	const Vec2 to{pointer.x - impl.grab.x, pointer.y - impl.grab.y};
	if(impl.window.reducedMotion()) { // no spring: it follows the pointer exactly
		impl.target = to;
		impl.x = impl.y = {};
	} else {
		impl.advance(); // the steps due so far, towards the target they had
		impl.x.displacement += static_cast<double>(impl.target.x) - static_cast<double>(to.x); // drawn where it was
		impl.y.displacement += static_cast<double>(impl.target.y) - static_cast<double>(to.y);
		impl.target = to;
		if(!impl.settled()) return impl.arm(); // it trails: the timer draws it
	}
	if(impl.present()) {
		impl.window.requestFrame();
		++impl.statistics.frames;
	}
}

std::optional<CarryLanding> Carry::release(Vec2 pointer) {
	Impl& impl = *impl_;
	if(!impl.part) return std::nullopt;
	if(finite(pointer)) impl.sample(pointer);
	else pointer = impl.samples[(impl.sampled - 1U) % Impl::sampleCount].point;
	const CarryLanding landing = impl.landingOf(pointer, impl.releaseVelocity()); // a flick is input: always measured
	if(landing.flick) ++impl.statistics.flicks;
	impl.letGo(true);
	return landing;
}

void Carry::cancel() {
	if(impl_->part) impl_->letGo(true);
}

void Carry::refresh() {
	Impl& impl = *impl_;
	if(!impl.part || !impl.present()) return;
	impl.window.requestFrame(); // its place moved under it: drawn where it was
	++impl.statistics.frames;
}

void Carry::forget(const Panel& panel) noexcept {
	Impl& impl = *impl_;
	for(const Panel* at = impl.part; at; at = at->parent()) {
		if(at != &panel) continue;
		Panel& carried = *impl.part; // it and its ancestors are whole: whatever is destroyed is forgotten first
		impl.part = nullptr;
		impl.spring.reset();
		impl.disarm();
		carried.clearPresentation(); // a panel put back elsewhere isn't drawn where the carry had it
		return;
	}
}

bool Carry::carrying() const noexcept { return impl_->part != nullptr; }

const Panel* Carry::part() const noexcept { return impl_->part; }

const CarryStatistics& Carry::statistics() const noexcept { return impl_->statistics; }

void Carry::resetStatistics() noexcept { impl_->statistics = {}; }

} // namespace affresco
