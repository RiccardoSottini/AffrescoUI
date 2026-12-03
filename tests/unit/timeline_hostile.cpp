/// @file
/// @brief Hostile-input tests for the timeline: keyframe and clip times, markers and play ranges that are NaN,
/// infinite, negative or past the longest duration, through TimelineView::setModel(), painting, the keys, a drag with
/// snapping, and keyframeValueAt().

#include "Headless.hpp"

#include <affresco/render/TimelineView.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

using affresco::Action;
using affresco::Easing;
using affresco::Key;
using affresco::keyframeValueAt;
using affresco::Mods;
using affresco::MouseButton;
using affresco::px;
using affresco::TimelineKeyframe;
using affresco::TimelineModel;
using affresco::TimelineTrack;
using affresco::TimelineView;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr double notANumber = std::numeric_limits<double>::quiet_NaN(); ///< A NaN.
constexpr double infinity = std::numeric_limits<double>::infinity();    ///< Positive infinity.

/// @brief A keyframe at a time, linear.
/// @param time When.
/// @param value Its value.
/// @return It.
TimelineKeyframe keyframe(double time, double value) { return {time, value, Easing::Linear, {0.42, 0.0, 0.58, 1.0}}; }

/// @brief Whether a time is one a valid document could give: finite, not negative, not past the longest duration.
/// @param time The time.
/// @return true if it is.
bool tame(double time) { return std::isfinite(time) && time >= 0.0 && time <= TimelineView::maximumDuration; }

/// @brief A timeline whose every time is hostile: NaN, both infinities, negative and past the longest duration, on
/// keyframes, clip starts and durations, markers and the play range.
/// @return The model.
TimelineModel hostileModel() {
	const std::vector<double> times{notANumber, infinity, -infinity, -5.0, 2.0e6, 1.0, 0.0};
	TimelineModel model;
	model.duration = 5.0;
	model.fps = 30.0;
	model.playStart = notANumber;
	model.playEnd = infinity;
	TimelineTrack keys{"keys", "Keys", 0, true, false, false, {}, {}};
	TimelineTrack clips{"clips", "Clips", 0, true, false, false, {}, {}};
	for(std::size_t i = 0; i < times.size(); ++i) {
		keys.keyframes.push_back(keyframe(times[i], static_cast<double>(i)));
		const double duration = times[(i + 3) % times.size()];
		clips.clips.push_back({"c" + std::to_string(i), "", times[i], duration, std::nullopt});
		model.markers.push_back({times[i], "m"});
	}
	model.tracks = {keys, clips};
	return model;
}

/// @brief Presses a key on a window, then draws it.
/// @param window The window.
/// @param key The key.
/// @param mods The modifier keys held.
void press(affresco::Window& window, Key key, Mods mods = {}) {
	window.routeKey({key, 0, Action::Press, mods});
	window.render();
}

/// @brief Drags with the left button, through a middle point, then draws.
/// @param window The window.
/// @param from Where it is pressed.
/// @param to Where it is released.
void drag(affresco::Window& window, Vec2 from, Vec2 to) {
	window.routeMouseButton({MouseButton::Left, Action::Press, {}, from});
	window.routeMouseMove({(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f});
	window.routeMouseMove(to);
	window.routeMouseButton({MouseButton::Left, Action::Release, {}, to});
	window.render();
}

} // namespace

TEST_CASE("render: keyframeValueAt answers from its keyframes when their times are NaN or infinite") {
	// One keyframe, whatever its time, is the value everywhere
	for(const double at : {notANumber, infinity, -infinity, -1.0, 0.0, 5.0}) {
		CAPTURE(at);
		const std::vector<TimelineKeyframe> one{keyframe(at, 7.0)};
		for(const double time : {notANumber, -infinity, -1.0, 0.0, 5.0, infinity})
			CHECK(keyframeValueAt(one, time) == 7.0);
	}
	// Any mix stays among the keyframes' values (no read past either end)
	const std::vector<std::vector<double>> mixes{{notANumber, notANumber},
	                                             {notANumber, 1.0},
	                                             {1.0, notANumber},
	                                             {0.0, notANumber, 10.0},
	                                             {notANumber, 0.0, notANumber},
	                                             {-infinity, infinity},
	                                             {infinity, -infinity, notANumber},
	                                             {-5.0, 2.0e6, notANumber, 1.0}};
	for(const std::vector<double>& times : mixes) {
		std::vector<TimelineKeyframe> keyframes;
		keyframes.reserve(times.size());
		for(std::size_t i = 0; i < times.size(); ++i)
			keyframes.push_back(keyframe(times[i], 10.0 * static_cast<double>(i + 1)));
		for(const double time : {notANumber, -infinity, -1.0, 0.0, 0.5, 5.0, 3.0e6, infinity}) {
			CAPTURE(time);
			const std::optional<double> value = keyframeValueAt(keyframes, time);
			REQUIRE(value.has_value());
			const double found = value.value_or(notANumber);
			if(std::isfinite(found)) { // interpolated: between the smallest value and the largest
				CHECK(found >= 10.0);
				CHECK(found <= 10.0 * static_cast<double>(times.size()));
			}
		}
	}
}

TEST_CASE("render: a timeline keeps hostile item times tame, and paints, steps and drags them without fault") {
	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(600, 300, clock);
	auto& view = window->root().add<TimelineView>();
	view.setSize(px(600), px(300));
	view.setModel(hostileModel());
	window->render();

	const TimelineModel& model = view.model();
	CHECK(tame(model.playStart));
	CHECK(tame(model.playEnd));
	for(const auto& marker : model.markers) CHECK(tame(marker.time));
	for(const auto& track : model.tracks) {
		for(const auto& key : track.keyframes) CHECK(tame(key.time));
		for(const auto& clip : track.clips) {
			CHECK(tame(clip.start));
			CHECK(tame(clip.duration));
		}
	}
	// A model that was already tame stays the same model: setting it again changes nothing
	const TimelineModel tamed = model;
	view.setModel(tamed);
	CHECK(view.model() == tamed);

	// Every key, on both tracks, with a selection
	window->setFocus(&view);
	for(const Key key : {Key::Down, Key::PageDown, Key::PageDown, Key::Right, Key::Left, Key::PageUp, Key::Up,
	                     Key::Comma, Key::Period, Key::Home, Key::End, Key::Enter, Key::Equal, Key::Minus}) {
		press(*window, key);
		press(*window, key, Mods{0x0001});
	}
	press(*window, Key::Down);
	press(*window, Key::PageDown);
	press(*window, Key::Right, Mods{0x0001});

	// Drags with snapping on: of each keyframe, each clip's body and edges, the ruler, and a marquee
	const float ruler = 14.0f;
	for(const double time : {0.0, 1.0, 5.0}) {
		const float x = view.timeX(time);
		drag(*window, {x, view.trackY(0)}, {x + 40.0f, view.trackY(0)});
		drag(*window, {x + 2.0f, view.trackY(1)}, {x + 30.0f, view.trackY(0)});
		drag(*window, {x, ruler}, {x + 25.0f, ruler});
	}
	drag(*window, {590.0f, 290.0f}, {170.0f, 30.0f});
	for(const auto& track : view.model().tracks) {
		for(const auto& key : track.keyframes) CHECK(std::isfinite(key.time));
		for(const auto& clip : track.clips) CHECK(std::isfinite(clip.start));
	}
	CHECK(std::isfinite(view.time()));
}
