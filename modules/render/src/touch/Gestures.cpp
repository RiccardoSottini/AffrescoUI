/// @file
/// Gestures: the state machine behind the fingers, a finger's speed, and how a pan glides on once it is lifted.

#include "touch/Gestures.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace affresco::detail {

namespace {

constexpr double speedSeconds = 0.1;   ///< How far back a finger's speed looks.
constexpr double stillSeconds = 0.05;  ///< A finger that hasn't moved for this long before it is lifted was at rest.
constexpr float leastGlide = 60.0f;    ///< The slowest finger a pan glides on from, in units per second.
constexpr float mostGlide = 8000.0f;   ///< The fastest a glide starts, in units per second.
constexpr double glideSeconds = 0.325; ///< How long a glide takes to lose about two thirds of its speed.
constexpr float glideEnds = 12.0f;     ///< The speed a glide stops at, in units per second.
constexpr float alongAxis = 2.0f;      ///< A pan stays on an axis when it sets off this many times more along it.
constexpr float leastApart = 24.0f;    ///< Fingers closer than this count as this far apart: the zoom stays steady.
constexpr double pinchGrace = 0.3;     ///< A second finger this soon after a drag began makes it a pinch, in seconds.

/// Whether both coordinates of a point are finite.
/// @param point The point.
/// @return true if they are.
[[nodiscard]] bool finite(Vec2 point) noexcept { return std::isfinite(point.x) && std::isfinite(point.y); }

/// How far apart two points are.
/// @param a One.
/// @param b The other.
/// @return It.
[[nodiscard]] float distance(Vec2 a, Vec2 b) noexcept { return std::hypot(a.x - b.x, a.y - b.y); }

/// The middle of two points.
/// @param a One.
/// @param b The other.
/// @return It.
[[nodiscard]] Vec2 middleOf(Vec2 a, Vec2 b) noexcept { return {(a.x + b.x) / 2.0f, (a.y + b.y) / 2.0f}; }

/// Something the fingers did somewhere, with no move, zoom or speed.
/// @param kind What.
/// @param position Where.
/// @return It.
[[nodiscard]] Gesture gesture(GestureKind kind, Vec2 position) noexcept {
	Gesture made;
	made.kind = kind;
	made.position = position;
	return made;
}

} // namespace

/* FingerSpeed */

void FingerSpeed::add(Vec2 position, double time) noexcept {
	samples_.at(count_ % samples_.size()) = {position, time};
	++count_;
}

Vec2 FingerSpeed::at(double now) const noexcept {
	if(count_ < 2) return {};
	const Sample& last = samples_.at((count_ - 1) % samples_.size());
	if(now - last.time > stillSeconds) return {};
	// The oldest position within the time looked at, of those kept
	const std::size_t kept = std::min(count_, samples_.size());
	const Sample* first = &last;
	for(std::size_t back = 2; back <= kept; ++back) {
		const Sample& earlier = samples_.at((count_ - back) % samples_.size());
		if(last.time - earlier.time > speedSeconds) break;
		first = &earlier;
	}
	const double seconds = last.time - first->time;
	if(seconds < 1e-3) return {}; // all at one time: no speed to tell
	return {static_cast<float>((last.position.x - first->position.x) / seconds),
	        static_cast<float>((last.position.y - first->position.y) / seconds)};
}

/* Glide */

bool Glide::start(Vec2 velocity, double now) noexcept {
	const float speed = std::hypot(velocity.x, velocity.y);
	going_ = std::isfinite(speed) && speed >= leastGlide;
	if(!going_) return false;
	const float kept = std::min(speed, mostGlide) / speed;
	velocity_ = {velocity.x * kept, velocity.y * kept};
	travelled_ = {};
	started_ = now;
	return true;
}

Vec2 Glide::advance(double now) noexcept {
	if(!going_) return {};
	const double left = std::exp(-std::max(now - started_, 0.0) / glideSeconds); // the share of its speed it still has
	const auto travel = static_cast<float>(glideSeconds * (1.0 - left));
	const Vec2 to{velocity_.x * travel, velocity_.y * travel};
	const Vec2 step{to.x - travelled_.x, to.y - travelled_.y};
	travelled_ = to;
	if(static_cast<double>(std::hypot(velocity_.x, velocity_.y)) * left < static_cast<double>(glideEnds))
		going_ = false;
	return step;
}

/* GestureRecogniser */

GestureRecogniser::Finger* GestureRecogniser::find(std::int64_t id) noexcept {
	const auto found = std::ranges::find(fingers_, id, &Finger::id);
	return found == fingers_.end() ? nullptr : &*found;
}

bool GestureRecogniser::counts(const Finger& finger) const noexcept {
	const auto index = static_cast<std::size_t>(&finger - fingers_.data());
	return index == 0 || (index == 1 && state_ == State::Pinching);
}

bool GestureRecogniser::drags(Vec2 travel) const noexcept {
	const bool sideways = std::abs(travel.x) >= std::abs(travel.y);
	switch(found_.drag) {
	case TouchDrag::Any:
	case TouchDrag::Handle:
	case TouchDrag::Held:
		return true;
	case TouchDrag::Horizontal:
		return sideways;
	case TouchDrag::Vertical:
		return !sideways;
	case TouchDrag::None:
	case TouchDrag::AfterHold:
		break;
	}
	return false;
}

std::optional<double> GestureRecogniser::due() const noexcept {
	const bool rests = found_.longPress || found_.drag == TouchDrag::AfterHold;
	if(state_ != State::Waiting || !rests) return std::nullopt;
	return fingers_.front().since + touchHoldSeconds;
}

std::vector<Gesture> GestureRecogniser::tick(double now) {
	const std::optional<double> at = due();
	if(!at || now < *at) return {};
	Finger& finger = fingers_.front();
	if(found_.drag != TouchDrag::AfterHold) {
		state_ = State::Spent;
		return {gesture(GestureKind::LongPress, finger.start)};
	}
	state_ = State::Holding;
	finger.start = finger.at;
	return {gesture(GestureKind::DragBegan, finger.at)};
}

std::vector<Gesture> GestureRecogniser::feed(const TouchPoint& point, TouchFound found) {
	if(!finite(point.position) || !std::isfinite(point.time)) return {};
	std::vector<Gesture> told;
	Finger* finger = find(point.id);
	if(!finger) {
		if(point.phase == TouchPhase::Began && fingers_.size() < mostFingers) began(point, found, told);
		return told;
	}
	// A finger that set off isn't resting, however late its move is told; one that is lifted late was
	const bool off = distance(point.position, finger->start) > touchSlop;
	const bool here = point.phase != TouchPhase::Cancelled;
	if(here && (!off || point.phase == TouchPhase::Ended)) told = tick(point.time);
	if(point.phase == TouchPhase::Began || point.phase == TouchPhase::Moved) { // a second Began is a move
		moved(*finger, point, told);
		return told;
	}
	if(counts(*finger)) {
		if(point.phase == TouchPhase::Ended) lifted(*finger, point.time, told);
		else cancelled(*finger, told);
	}
	std::erase_if(fingers_, [&point](const Finger& down) { return down.id == point.id; });
	if(fingers_.empty()) state_ = State::Idle;
	return told;
}

void GestureRecogniser::began(const TouchPoint& point, TouchFound found, std::vector<Gesture>& told) {
	if(!fingers_.empty()) {
		joined(point, told);
		return;
	}
	fingers_.push_back({point.id, point.position, point.position, point.time});
	found_ = found;
	state_ = State::Waiting;
	if(found.drag != TouchDrag::Held) return;
	state_ = State::Dragging;
	dragSince_ = point.time;
	told.push_back(gesture(GestureKind::DragBegan, point.position));
}

void GestureRecogniser::joined(const TouchPoint& point, std::vector<Gesture>& told) {
	fingers_.push_back({point.id, point.position, point.position, point.time});
	if(fingers_.size() != 2) return;
	const Vec2 first = fingers_.front().at;
	// The first of two fingers often sets off before the second lands: what it began to drag isn't meant
	const bool early =
	    state_ == State::Dragging && found_.drag == TouchDrag::Any && point.time - dragSince_ < pinchGrace;
	if(state_ == State::Panning) told.push_back(gesture(GestureKind::PanEnded, first));
	else if(early) told.push_back(gesture(GestureKind::DragDropped, first));
	else if(state_ != State::Waiting) return; // it holds something, or is over: the second one does nothing
	state_ = State::Pinching;
	middle_ = middleOf(first, point.position);
	apart_ = std::max(distance(first, point.position), leastApart);
	told.push_back(gesture(GestureKind::PinchBegan, middle_));
}

void GestureRecogniser::moved(Finger& finger, const TouchPoint& point, std::vector<Gesture>& told) {
	finger.at = point.position;
	if(!counts(finger)) return;
	switch(state_) {
	case State::Waiting:
		if(distance(finger.at, finger.start) > touchSlop) setOff(finger, point.time, told);
		return;
	case State::Panning:
		pan(finger, point.time, told);
		return;
	case State::Holding:
		if(distance(finger.at, finger.start) <= touchSlop) return;
		state_ = State::Dragging;
		[[fallthrough]];
	case State::Dragging:
		told.push_back(gesture(GestureKind::Dragged, finger.at));
		return;
	case State::Pinching:
		pinch(told);
		return;
	case State::Idle:
	case State::Spent:
		return;
	}
}

void GestureRecogniser::setOff(const Finger& finger, double time, std::vector<Gesture>& told) {
	const Vec2 travel{finger.at.x - finger.start.x, finger.at.y - finger.start.y};
	if(drags(travel)) {
		state_ = State::Dragging;
		dragSince_ = time;
		told.push_back(gesture(GestureKind::DragBegan, finger.start));
		told.push_back(gesture(GestureKind::Dragged, finger.at));
		return;
	}
	state_ = State::Panning;
	const float across = std::abs(travel.x), along = std::abs(travel.y);
	axis_ = across > along * alongAxis ? Axis::Horizontal : along > across * alongAxis ? Axis::Vertical : Axis::Both;
	// From where it left its slop, so that the content doesn't jump by it
	const float part = touchSlop / std::hypot(travel.x, travel.y);
	panned_ = {finger.start.x + travel.x * part, finger.start.y + travel.y * part};
	speed_.clear();
	speed_.add(finger.start, finger.since);
	pan(finger, time, told);
}

void GestureRecogniser::pan(const Finger& finger, double time, std::vector<Gesture>& told) {
	speed_.add(finger.at, time);
	Gesture made = gesture(GestureKind::Pan, finger.start);
	made.moved = {axis_ == Axis::Vertical ? 0.0f : finger.at.x - panned_.x,
	              axis_ == Axis::Horizontal ? 0.0f : finger.at.y - panned_.y};
	panned_ = finger.at;
	if(made.moved.x != 0.0f || made.moved.y != 0.0f) told.push_back(made);
}

void GestureRecogniser::pinch(std::vector<Gesture>& told) {
	const Vec2 first = fingers_.at(0).at, second = fingers_.at(1).at;
	Gesture made = gesture(GestureKind::Pinched, middleOf(first, second));
	made.moved = {made.position.x - middle_.x, made.position.y - middle_.y};
	const float apart = std::max(distance(first, second), leastApart);
	made.factor = apart / apart_;
	middle_ = made.position;
	apart_ = apart;
	told.push_back(made);
}

void GestureRecogniser::lifted(const Finger& finger, double time, std::vector<Gesture>& told) {
	switch(std::exchange(state_, State::Spent)) {
	case State::Waiting:
		told.push_back(gesture(GestureKind::Tap, finger.start));
		return;
	case State::Panning: {
		Gesture made = gesture(GestureKind::PanEnded, finger.start);
		const Vec2 speed = speed_.at(time);
		made.velocity = {axis_ == Axis::Vertical ? 0.0f : speed.x, axis_ == Axis::Horizontal ? 0.0f : speed.y};
		told.push_back(made);
		return;
	}
	case State::Holding:
		told.push_back(gesture(GestureKind::HoldLifted, finger.at));
		return;
	case State::Dragging:
		told.push_back(gesture(GestureKind::DragEnded, finger.at));
		return;
	case State::Pinching:
		told.push_back(gesture(GestureKind::PinchEnded, middle_));
		return;
	case State::Idle:
	case State::Spent:
		return;
	}
}

void GestureRecogniser::cancelled(const Finger& finger, std::vector<Gesture>& told) {
	switch(std::exchange(state_, State::Spent)) {
	case State::Panning:
		told.push_back(gesture(GestureKind::PanEnded, finger.start));
		return;
	case State::Holding:
	case State::Dragging:
		told.push_back(gesture(GestureKind::DragDropped, finger.at));
		return;
	case State::Pinching:
		told.push_back(gesture(GestureKind::PinchEnded, middle_));
		return;
	case State::Idle:
	case State::Waiting:
	case State::Spent:
		return;
	}
}

} // namespace affresco::detail
