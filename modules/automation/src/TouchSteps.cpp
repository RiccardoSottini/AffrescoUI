/// @file
/// detail::Player: the steps a finger plays (tap, longPress, swipe, pinch), through Window::routeTouch(), and the one
/// that says what device the window is on.

#include "Internal.hpp"
#include "Player.hpp"

#include "Headless.hpp" // the render module's ManualClock

#include <affresco/render/Touch.hpp>
#include <affresco/render/Window.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>

namespace affresco::automation::detail {

namespace {

constexpr int touchMoves = 10;       ///< How many moves a swipe or a pinch has, spread over its time.
constexpr double defaultMs = 200.0;  ///< How long a swipe or a pinch takes.
constexpr float pinchReach = 100.0f; ///< How far apart two fingers are at the wider end of a pinch.

/// The first value of a list whose name is a string of a step.
/// @tparam Value What the names stand for.
/// @tparam Count How many there are.
/// @param names The names and their values; not empty.
/// @param written The step's string, checked when the file was read.
/// @return Its value, or the first one.
template <typename Value, std::size_t Count>
[[nodiscard]] Value valueOf(const std::array<std::pair<const char*, Value>, Count>& names, const json& written) {
	const auto found = std::ranges::find_if(names, [&](const auto& each) { return written == each.first; });
	return found == names.end() ? names.front().second : found->second;
}

} // namespace

void Player::touch(std::int64_t finger, TouchPhase phase, Vec2 position) {
	stage_.window.routeTouch({finger, phase, position, stage_.clock.seconds()});
}

bool Player::playTouch(const json& step) {
	const int nth = step.value("nth", 0);
	if(step.contains("tap")) {
		const Vec2 at = pointOf(step["tap"], nth);
		touch(1, TouchPhase::Began, at);
		touch(1, TouchPhase::Ended, at);
	} else if(step.contains("longPress")) {
		const Vec2 at = pointOf(step["longPress"], nth);
		touch(1, TouchPhase::Began, at);
		wait(touchHoldSeconds * 1000.0 + 1.0);
		touch(1, TouchPhase::Ended, at);
	} else if(step.contains("swipe")) {
		swipe(step);
	} else if(step.contains("pinch")) {
		pinch(step);
	} else if(step.contains("device")) {
		device(step["device"]);
	} else {
		return false;
	}
	return true;
}

void Player::swipe(const json& step) {
	const Vec2 from = pointOf(step["swipe"], step.value("nth", 0));
	const Vec2 travel{step.value("dx", 0.0f), step.value("dy", 0.0f)};
	const double each = std::clamp(step.value("ms", defaultMs), 0.0, maxDragMs) / touchMoves;
	touch(1, TouchPhase::Began, from);
	if(const double rest = std::clamp(step.value("rest", 0.0), 0.0, maxDragMs); rest > 0.0) wait(rest);
	for(int i = 1; i <= touchMoves; ++i) {
		wait(each);
		const float along = static_cast<float>(i) / static_cast<float>(touchMoves);
		touch(1, TouchPhase::Moved, {from.x + travel.x * along, from.y + travel.y * along});
	}
	if(const double hold = std::clamp(step.value("hold", 0.0), 0.0, maxDragMs); hold > 0.0) wait(hold);
	touch(1, TouchPhase::Ended, {from.x + travel.x, from.y + travel.y});
}

void Player::pinch(const json& step) {
	const Vec2 middle = pointOf(step["pinch"], step.value("nth", 0));
	const Vec2 travel{step.value("dx", 0.0f), step.value("dy", 0.0f)};
	const float factor = std::clamp(step.value("factor", 1.0f), 1.0f / maxPinchFactor, maxPinchFactor);
	const double each = std::clamp(step.value("ms", defaultMs), 0.0, maxDragMs) / touchMoves;
	const float from = pinchReach / std::max(factor, 1.0f), to = from * factor;
	const auto both = [&](TouchPhase phase, float along) {
		const float half = (from + (to - from) * along) / 2.0f;
		const Vec2 at{middle.x + travel.x * along, middle.y + travel.y * along};
		touch(1, phase, {at.x - half, at.y});
		touch(2, phase, {at.x + half, at.y});
	};
	both(TouchPhase::Began, 0.0f);
	for(int i = 1; i <= touchMoves; ++i) {
		wait(each);
		both(TouchPhase::Moved, static_cast<float>(i) / static_cast<float>(touchMoves));
	}
	both(TouchPhase::Ended, 1.0f);
}

void Player::device(const json& set) {
	static constexpr std::array<std::pair<const char*, InputDevice>, 2> pointers{
	    {{"mouse", InputDevice::Mouse}, {"touch", InputDevice::Touch}}};
	static constexpr std::array<std::pair<const char*, DeviceKind>, 3> kinds{
	    {{"desktop", DeviceKind::Desktop}, {"tablet", DeviceKind::Tablet}, {"phone", DeviceKind::Phone}}};
	Window& window = stage_.window;
	if(set.contains("pointer")) window.setPointerDevice(valueOf(pointers, set["pointer"]));
	if(set.contains("kind")) window.setDevice(valueOf(kinds, set["kind"]));
	if(set.contains("browser")) window.setInBrowser(set["browser"].get<bool>());
	if(!set.contains("safeArea")) return;
	const json& area = set["safeArea"];
	window.setSafeArea(
	    {area.value("top", 0.0f), area.value("right", 0.0f), area.value("bottom", 0.0f), area.value("left", 0.0f)});
}

} // namespace affresco::automation::detail
