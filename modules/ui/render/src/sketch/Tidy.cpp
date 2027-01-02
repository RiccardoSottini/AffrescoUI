/// @file
/// tidy() and inkPath(): the clean shape a mark is drawn as once recognised, and the strokes as compact path data.

#include "affresco/render/Sketch.hpp"
#include "sketch/Measures.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <ranges>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float boxRadius = 8.0f;          ///< A tidy box's corner radius at most, in window units,
constexpr float boxRadiusShare = 0.15f;    ///< and at most this share of its shorter side.
constexpr float circleHandle = 0.5522848f; ///< A cubic's handle for a quarter of a circle, as a share of its radius.
constexpr float headLength = 18.0f;        ///< A tidy arrow's head at most, in window units,
constexpr float headShare = 0.25f;         ///< and at most this share of its shaft.
constexpr float headCosine = 0.8660254f;   ///< The head's barbs leave the shaft at 30°: its cosine,
constexpr float headSine = 0.5f;           ///< and its sine.

/// Whether every number of a mark's geometry is finite.
/// @param mark The mark.
/// @return Whether it is.
bool finite(const Mark& mark) noexcept {
	return std::isfinite(mark.bounds.left) && std::isfinite(mark.bounds.top) && std::isfinite(mark.bounds.right) &&
	       std::isfinite(mark.bounds.bottom) && std::isfinite(mark.from.x) && std::isfinite(mark.from.y) &&
	       std::isfinite(mark.to.x) && std::isfinite(mark.to.y);
}

/// Adds a rectangle with rounded corners, clockwise on screen from its top left.
/// @param path The path.
/// @param box The rectangle.
void addRoundedBox(VectorPath& path, const Rect& box) {
	const float radius = std::min(boxRadius, boxRadiusShare * std::min(box.width(), box.height()));
	const float handle = radius * (1.0f - circleHandle);
	path.moveTo({box.left + radius, box.top});
	path.lineTo({box.right - radius, box.top});
	path.cubicTo({box.right - handle, box.top}, {box.right, box.top + handle}, {box.right, box.top + radius});
	path.lineTo({box.right, box.bottom - radius});
	path.cubicTo({box.right, box.bottom - handle}, {box.right - handle, box.bottom}, {box.right - radius, box.bottom});
	path.lineTo({box.left + radius, box.bottom});
	path.cubicTo({box.left + handle, box.bottom}, {box.left, box.bottom - handle}, {box.left, box.bottom - radius});
	path.lineTo({box.left, box.top + radius});
	path.cubicTo({box.left, box.top + handle}, {box.left + handle, box.top}, {box.left + radius, box.top});
	path.close();
}

/// Adds the ellipse a box holds, as four cubics, clockwise on screen from its top.
/// @param path The path.
/// @param box The box.
void addEllipse(VectorPath& path, const Rect& box) {
	const float x = box.left + box.width() / 2.0f;
	const float y = box.top + box.height() / 2.0f;
	const float width = box.width() / 2.0f;
	const float height = box.height() / 2.0f;
	const float across = width * circleHandle;
	const float down = height * circleHandle;
	path.moveTo({x, box.top});
	path.cubicTo({x + across, box.top}, {box.right, y - down}, {box.right, y});
	path.cubicTo({box.right, y + down}, {x + across, box.bottom}, {x, box.bottom});
	path.cubicTo({x - across, box.bottom}, {box.left, y + down}, {box.left, y});
	path.cubicTo({box.left, y - down}, {x - across, box.top}, {x, box.top});
	path.close();
}

/// Adds a straight arrow: its shaft, then its head's two barbs from the tip.
/// @param path The path.
/// @param from The shaft's start.
/// @param to The tip.
void addArrow(VectorPath& path, Vec2 from, Vec2 to) {
	path.moveTo(from);
	path.lineTo(to);
	const sketch::Direction pointing = sketch::directionOf(from, to);
	const auto shaft = static_cast<float>(sketch::distance(from, to));
	if(!(shaft > 0.0f)) return;
	const float head = std::min(headLength, headShare * shaft);
	const auto back = static_cast<float>(pointing.x) * head * headCosine;
	const auto down = static_cast<float>(pointing.y) * head * headCosine;
	const auto acrossX = -static_cast<float>(pointing.y) * head * headSine;
	const auto acrossY = static_cast<float>(pointing.x) * head * headSine;
	path.moveTo({to.x - back + acrossX, to.y - down + acrossY});
	path.lineTo(to);
	path.lineTo({to.x - back - acrossX, to.y - down - acrossY});
}

/// Adds a tick: from its bounds' side away from its top, down at 45° to its corner, then straight to its top.
/// @param path The path.
/// @param tick The tick (Mark::from its corner, Mark::to its top).
void addTick(VectorPath& path, const Mark& tick) {
	const float start = tick.to.x >= tick.from.x ? tick.bounds.left : tick.bounds.right;
	path.moveTo({start, std::max(tick.bounds.top, tick.from.y - std::abs(tick.from.x - start))});
	path.lineTo(tick.from);
	path.lineTo(tick.to);
}

} // namespace

VectorPath tidy(const Mark& mark) {
	VectorPath path;
	if(!finite(mark)) return path;
	switch(mark.shape) {
	case MarkShape::Box:
		addRoundedBox(path, mark.bounds);
		break;
	case MarkShape::Ellipse:
		addEllipse(path, mark.bounds);
		break;
	case MarkShape::Arrow:
		addArrow(path, mark.from, mark.to);
		break;
	case MarkShape::Cross:
		path.moveTo({mark.bounds.left, mark.bounds.top});
		path.lineTo({mark.bounds.right, mark.bounds.bottom});
		path.moveTo({mark.bounds.right, mark.bounds.top});
		path.lineTo({mark.bounds.left, mark.bounds.bottom});
		break;
	case MarkShape::Line:
		path.moveTo(mark.from);
		path.lineTo(mark.to);
		break;
	case MarkShape::Tick:
		addTick(path, mark);
		break;
	case MarkShape::Ink:
	case MarkShape::Place:
		break; // never read, so never tidied; a place has no stroke
	}
	return path;
}

namespace {

/// Appends a whole number.
/// @param text Where.
/// @param number The number.
void appendNumber(std::string& text, long number) {
	std::array<char, 24> digits{};
	const std::to_chars_result written = std::to_chars(digits.data(), digits.data() + digits.size(), number);
	text.append(digits.data(), written.ptr);
}

/// One stroke as path data, simplified, in whole window units: "M10 20L30 40...".
/// @param stroke The stroke.
/// @param ends Where each command of it ends in the data, so that it can be cut at one.
/// @return The data; empty without a finite point.
std::string strokeData(const Stroke& stroke, std::vector<std::size_t>& ends) {
	std::string data;
	ends.clear();
	long lastX = 0;
	long lastY = 0;
	for(const Vec2 point : simplify(sketch::finitePoints(stroke.points))) {
		const long x = std::lround(point.x);
		const long y = std::lround(point.y);
		if(!data.empty() && x == lastX && y == lastY) continue; // the same whole point again
		data += data.empty() ? 'M' : 'L';
		appendNumber(data, x);
		data += ' ';
		appendNumber(data, y);
		ends.push_back(data.size());
		lastX = x;
		lastY = y;
	}
	return data;
}

} // namespace

std::string inkPath(std::span<const Stroke> strokes, std::size_t maxBytes) {
	// Never past what VectorPath parses: at most its bytes, and each command is at least four ("L1 2"), so at most
	// its commands too
	const std::size_t budget = std::min(maxBytes, VectorPath::Limits{}.dataBytes);
	const std::size_t count = std::min(strokes.size(), maxSketchStrokes);
	std::vector<std::string> kept; // the newest first
	std::size_t used = 0;
	std::vector<std::size_t> ends;
	for(std::size_t i = count; i-- > 0;) {
		std::string data = strokeData(strokes[i], ends);
		if(data.empty()) continue;
		if(used + data.size() <= budget) {
			used += data.size();
			kept.push_back(std::move(data));
			continue;
		}
		if(kept.empty()) { // the newest stroke alone is too long: its start, cut after a whole command
			const auto fits =
			    std::ranges::find_if(ends.rbegin(), ends.rend(), [&](std::size_t end) { return end <= budget; });
			if(fits != ends.rend()) kept.push_back(data.substr(0, *fits));
		}
		break; // older strokes are dropped first
	}
	std::string path;
	path.reserve(used);
	for(const std::string& data : std::views::reverse(kept)) path += data;
	return path;
}

} // namespace affresco
