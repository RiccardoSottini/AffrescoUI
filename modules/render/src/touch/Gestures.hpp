#pragma once

/// @file
/// Gestures: what the fingers on a window mean, told from their positions and times alone: a tap, a long press, a
/// pan, a drag, a pinch. It knows no window and no panel: its owner tells it what a finger found where it landed, and
/// acts on what it says.

#include "affresco/render/Geometry.hpp"
#include "affresco/render/Touch.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace affresco::detail {

/// What a finger found where it landed, told by the recogniser's owner.
struct TouchFound {
	TouchDrag drag = TouchDrag::None; ///< What a move does there.
	bool longPress = false;           ///< Whether resting there is a long press (a menu).
};

/// What the fingers did.
enum class GestureKind : std::uint8_t {
	Tap,         ///< A finger touched and was lifted, in one place.
	LongPress,   ///< A finger rested, and nothing there is dragged after a rest: nothing more comes from it.
	Pan,         ///< A finger scrolls (Gesture::moved).
	PanEnded,    ///< It was lifted (Gesture::velocity); still, when it was taken away or a second finger landed.
	DragBegan,   ///< A finger holds what it touched (Gesture::position), as the mouse with its button down.
	Dragged,     ///< It moved, holding it.
	DragEnded,   ///< It let go.
	DragDropped, ///< It was taken away: what the drag was doing doesn't happen.
	HoldLifted,  ///< It rested until it held what it touched, then was lifted without moving it.
	PinchBegan,  ///< Two fingers are down (Gesture::position: their middle).
	Pinched,     ///< They moved (Gesture::moved, Gesture::factor).
	PinchEnded   ///< One was lifted.
};

/// One thing the fingers did.
struct Gesture {
	GestureKind kind = GestureKind::Tap; ///< What.
	Vec2 position{};                     ///< Where, in window units.
	Vec2 moved{};                        ///< How far since the last one: a pan's finger, a pinch's middle.
	float factor = 1.0f;                 ///< Pinched: how much further apart the fingers are than at the last one.
	Vec2 velocity{};                     ///< PanEnded: how fast the finger went, in units per second.
};

/// How fast a finger moves, from its last positions.
class FingerSpeed {
public:
	/// Forgets every position.
	void clear() noexcept { count_ = 0; }
	/// Adds a position.
	/// @param position Where the finger is.
	/// @param time When, in seconds.
	void add(Vec2 position, double time) noexcept;
	/// The speed over the last tenth of a second.
	/// @param now When the finger is lifted, in seconds.
	/// @return It, in units per second; zero when it rested before it was lifted.
	[[nodiscard]] Vec2 at(double now) const noexcept;

private:
	/// A position and its time.
	struct Sample {
		Vec2 position; ///< Where.
		double time;   ///< When, in seconds.
	};
	std::array<Sample, 16> samples_{}; ///< The last positions, a ring.
	std::size_t count_ = 0;            ///< How many were added.
};

/// How far a pan goes on once its finger is lifted: its speed falls off exponentially, so it is known at any time.
class Glide {
public:
	/// Starts, if the finger was fast enough.
	/// @param velocity How fast the finger went, in units per second.
	/// @param now When it was lifted, in seconds.
	/// @return Whether it goes on.
	bool start(Vec2 velocity, double now) noexcept;
	/// How far it went since the last time it was asked.
	/// @param now When, in seconds.
	/// @return It, in window units, the way the finger went.
	[[nodiscard]] Vec2 advance(double now) noexcept;
	/// Whether it is still going.
	[[nodiscard]] bool going() const noexcept { return going_; }
	/// Stops it.
	void stop() noexcept { going_ = false; }

private:
	Vec2 velocity_{};      ///< The speed it started with.
	Vec2 travelled_{};     ///< How far advance() said it went.
	double started_ = 0.0; ///< When it started, in seconds.
	bool going_ = false;   ///< See going().
};

/// Tells what the fingers do from what each of them does.
///
/// One finger taps, pans, drags or rests; a second one makes them pinch, and what they did together ends when one is
/// lifted: the other does nothing more. Fingers past the second are ignored. A pan starts the way the finger set off:
/// mostly along one axis, it stays on it. Times come from the caller, so tests need no clock.
class GestureRecogniser {
public:
	/// Whether no finger is down: the next one that lands starts anew, and its owner says what it found.
	[[nodiscard]] bool idle() const noexcept { return state_ == State::Idle; }
	/// Takes what a finger did.
	/// @param point It; one whose position or time isn't finite is ignored.
	/// @param found What it found, when idle() and it began; ignored otherwise.
	/// @return What it means, in order; often nothing.
	[[nodiscard]] std::vector<Gesture> feed(const TouchPoint& point, TouchFound found = {});
	/// Tells it the time, for a finger that rests.
	/// @param now In seconds.
	/// @return A long press, the start of a drag, or nothing.
	[[nodiscard]] std::vector<Gesture> tick(double now);
	/// When tick() has something to say if no finger moves before.
	/// @return It, in seconds, or std::nullopt.
	[[nodiscard]] std::optional<double> due() const noexcept;

private:
	/// What the fingers are doing.
	enum class State : std::uint8_t {
		Idle,     ///< None is down.
		Waiting,  ///< One is down, and may still tap.
		Panning,  ///< It scrolls.
		Holding,  ///< It rested on something it now holds, and hasn't moved it.
		Dragging, ///< It drags.
		Pinching, ///< Two are down.
		Spent     ///< What they did is over; the ones still down do nothing.
	};
	/// The way a pan goes.
	enum class Axis : std::uint8_t {
		Both,       ///< Wherever the finger goes.
		Horizontal, ///< Sideways only.
		Vertical    ///< Up and down only.
	};
	/// A finger that is down.
	struct Finger {
		std::int64_t id = 0; ///< It.
		Vec2 start{};        ///< Where it landed (or where a hold began).
		Vec2 at{};           ///< Where it is.
		double since = 0.0;  ///< When it landed, in seconds.
	};
	static constexpr std::size_t mostFingers = 16; ///< The most fingers it follows: more are ignored.

	/// A finger that is down.
	/// @param id The finger.
	/// @return It, or nullptr.
	[[nodiscard]] Finger* find(std::int64_t id) noexcept;
	/// Takes a finger that landed.
	/// @param point It.
	/// @param found What it found.
	/// @param told Gets what it means.
	void began(const TouchPoint& point, TouchFound found, std::vector<Gesture>& told);
	/// Takes a second finger: a pinch begins, unless the first one holds something.
	/// @param point It.
	/// @param told Gets what it means.
	void joined(const TouchPoint& point, std::vector<Gesture>& told);
	/// Takes a finger that moved.
	/// @param finger It, where it was.
	/// @param point Where it is now.
	/// @param told Gets what it means.
	void moved(Finger& finger, const TouchPoint& point, std::vector<Gesture>& told);
	/// Decides what a finger that set off does: it drags or it pans.
	/// @param finger It.
	/// @param time When, in seconds.
	/// @param told Gets what it means.
	void setOff(const Finger& finger, double time, std::vector<Gesture>& told);
	/// Moves a pan to where its finger is.
	/// @param finger It.
	/// @param time When, in seconds.
	/// @param told Gets the pan.
	void pan(const Finger& finger, double time, std::vector<Gesture>& told);
	/// Moves a pinch to where its fingers are.
	/// @param told Gets the pinch.
	void pinch(std::vector<Gesture>& told);
	/// Takes the first finger lifted, or one of two that pinch.
	/// @param finger It.
	/// @param time When, in seconds.
	/// @param told Gets what it means.
	void lifted(const Finger& finger, double time, std::vector<Gesture>& told);
	/// Takes a finger the system took away.
	/// @param finger It.
	/// @param told Gets what it means.
	void cancelled(const Finger& finger, std::vector<Gesture>& told);
	/// Whether a move from where the finger landed drags what it touched.
	/// @param travel The move.
	/// @return true if it does; false for a pan.
	[[nodiscard]] bool drags(Vec2 travel) const noexcept;
	/// Whether a finger is one of those the state is about: the first, or either of two that pinch.
	/// @param finger It.
	/// @return true if it is.
	[[nodiscard]] bool counts(const Finger& finger) const noexcept;

	State state_ = State::Idle;     ///< What they are doing.
	TouchFound found_{};            ///< What the first finger found.
	std::vector<Finger> fingers_{}; ///< Those down, in the order they landed.
	Axis axis_ = Axis::Both;        ///< The way the pan goes.
	Vec2 panned_{};                 ///< Where the pan's finger was at the last Pan.
	FingerSpeed speed_{};           ///< The pan's finger's.
	double dragSince_ = 0.0;        ///< When the drag began, in seconds.
	Vec2 middle_{};                 ///< The middle of the pinch at the last Pinched.
	float apart_ = 1.0f;            ///< How far apart its fingers were then, at least leastApart.
};

} // namespace affresco::detail
