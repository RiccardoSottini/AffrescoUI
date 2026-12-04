/// @file
/// @brief format::editing: the pen and path-select gestures on the active path: anchors added, converted, closed,
/// deleted and split, their handles pulled, and anchors or the whole path moved.

#include "ImageOperations.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace affresco::format::editing {

namespace {

namespace im = affresco::imaging;
using imaging::Point;

/// @brief How near an anchor a press grabs it, in screen pixels.
constexpr double grabDistance = 8.0;

} // namespace

/// @brief The anchor of the active path near a point (within grabDistance on screen).
/// @param image The image.
/// @param at The point.
/// @return Its index, or -1.
int anchorNear(const ImageDocument& image, Point at) {
	const im::Structure& structure = image.canvas->document().structure();
	if(structure.activePath < 0 || static_cast<std::size_t>(structure.activePath) >= structure.paths.size()) return -1;
	const auto& points = structure.paths[static_cast<std::size_t>(structure.activePath)].points;
	const double reach = grabDistance / std::max(image.view.zoom, 1e-6);
	for(std::size_t index = 0; index < points.size(); ++index)
		if(std::hypot(points[index].anchor.x - at.x, points[index].anchor.y - at.y) <= reach)
			return static_cast<int>(index);
	return -1;
}

namespace {

/// @brief A point along a cubic segment of a path.
/// @param from The segment's first anchor (its out handle starts the curve).
/// @param to Its last anchor (its in handle ends the curve).
/// @param t Where along it, 0 to 1.
[[nodiscard]] Point pointOnSegment(const im::PathPoint& from, const im::PathPoint& to, float t) noexcept {
	const float u = 1.0f - t;
	const float a = u * u * u, b = 3.0f * u * u * t, c = 3.0f * u * t * t, d = t * t * t;
	return {a * from.anchor.x + b * from.out.x + c * to.in.x + d * to.anchor.x,
	        a * from.anchor.y + b * from.out.y + c * to.in.y + d * to.anchor.y};
}

/// @brief The segment of the active path near a point, and where along it (within grabDistance on screen).
/// @param image The image.
/// @param at The point.
/// @return The index of the segment's first anchor and the place along it, or -1 for none.
[[nodiscard]] std::pair<int, float> segmentNear(const ImageDocument& image, Point at) {
	const im::Structure& structure = image.canvas->document().structure();
	if(structure.activePath < 0 || static_cast<std::size_t>(structure.activePath) >= structure.paths.size())
		return {-1, 0.0f};
	const im::VectorPath& path = structure.paths[static_cast<std::size_t>(structure.activePath)];
	const std::size_t count = path.points.size();
	const std::size_t segments = path.closed ? count : (count > 0 ? count - 1 : 0);
	const double reach = grabDistance / std::max(image.view.zoom, 1e-6);
	constexpr int samples = 48;
	std::pair<int, float> best{-1, 0.0f};
	double nearest = reach;
	for(std::size_t index = 0; count >= 2 && index < segments; ++index)
		for(int step = 1; step < samples; ++step) {
			const float t = static_cast<float>(step) / samples;
			const Point on = pointOnSegment(path.points[index], path.points[(index + 1) % count], t);
			if(const double distance = std::hypot(on.x - at.x, on.y - at.y); distance <= nearest) {
				nearest = distance;
				best = {static_cast<int>(index), t};
			}
		}
	return best;
}

/// @brief Splits a path's segment at a place along it with a new anchor, keeping the curve's shape (de Casteljau).
/// @param path The path.
/// @param index The segment's first anchor.
/// @param t Where along it, 0 to 1.
void splitSegment(im::VectorPath& path, std::size_t index, float t) {
	if(path.points.size() >= im::maxPathPoints)
		throw DocumentError("A path has at most " + std::to_string(im::maxPathPoints) + " anchors");
	im::PathPoint& from = path.points[index];
	im::PathPoint& to = path.points[(index + 1) % path.points.size()];
	const auto mix = [t](im::VectorPoint a, im::VectorPoint b) {
		return im::VectorPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
	};
	const im::VectorPoint ab = mix(from.anchor, from.out), bc = mix(from.out, to.in), cd = mix(to.in, to.anchor);
	const im::VectorPoint abc = mix(ab, bc), bcd = mix(bc, cd), middle = mix(abc, bcd);
	from.out = ab;
	to.in = cd;
	path.points.insert(path.points.begin() + static_cast<std::ptrdiff_t>(index) + 1, im::PathPoint{middle, abc, bcd});
}

/// @brief Whether an anchor is smooth: a handle pulled away from it.
/// @param point The anchor.
[[nodiscard]] bool smooth(const im::PathPoint& point) noexcept {
	const auto apart = [&](im::VectorPoint handle) {
		return std::abs(handle.x - point.anchor.x) > 0.01f || std::abs(handle.y - point.anchor.y) > 0.01f;
	};
	return apart(point.in) || apart(point.out);
}

/// @brief pen's press with Alt on an anchor: makes a smooth anchor a corner one; a corner one becomes smooth as the
/// drag pulls its handles out.
/// @param image The image.
/// @param anchor The anchor's index.
/// @return true: the press edited the path.
bool convertAnchor(ImageDocument& image, int anchor) {
	const auto index = static_cast<std::size_t>(anchor);
	if(!smooth(activePath(image.canvas->document()).points[index])) {
		image.pathAnchor = anchor; // the drag pulls its handles
		image.pathMoved = true;    // as a conversion
		return true;
	}
	changePaths(image, "Convert Point", [&](im::Structure& changed) {
		im::PathPoint& point = activePath(changed).points[index];
		point.in = point.anchor;
		point.out = point.anchor;
	});
	image.pathAnchor = -2;
	return true;
}

/// @brief Whether pen's press on an anchor closes a path: on the first anchor of an open path of more than two.
/// @param path The path.
/// @param near The anchor pressed, or -1.
/// @return Whether it does.
[[nodiscard]] bool closesPath(const im::VectorPath& path, int near) noexcept {
	return !path.closed && near == 0 && path.points.size() > 2;
}

/// @brief Whether pen's press on an anchor deletes it: any anchor but an open path's last.
/// @param path The path.
/// @param near The anchor pressed, or -1.
/// @return Whether it does.
[[nodiscard]] bool deletesAnchor(const im::VectorPath& path, int near) noexcept {
	return near >= 0 && (path.closed || static_cast<std::size_t>(near) + 1 != path.points.size());
}

/// @brief pen's press on the active path: Alt on an anchor converts it, a press on the first anchor of an open path
/// closes it, on another anchor deletes it, and on a segment adds an anchor there.
/// @param image The image.
/// @param at Where.
/// @return Whether the press edited the path; false when it should add an anchor at the end.
bool editPath(ImageDocument& image, Point at) {
	const int near = anchorNear(image, at);
	const im::Structure& structure = image.canvas->document().structure();
	if(structure.activePath < 0 || static_cast<std::size_t>(structure.activePath) >= structure.paths.size())
		return false;
	const im::VectorPath& path = structure.paths[static_cast<std::size_t>(structure.activePath)];
	if(near >= 0 && image.press.altHeld) return convertAnchor(image, near);
	if(closesPath(path, near)) {
		changePaths(image, "Close Path", [](im::Structure& changed) { activePath(changed).closed = true; });
		image.pathAnchor = -2; // a drag pulls nothing
		return true;
	}
	if(deletesAnchor(path, near)) {
		changePaths(image, "Delete Anchor Point", [&](im::Structure& changed) {
			auto& points = activePath(changed).points;
			points.erase(points.begin() + near);
			if(points.size() < 3) activePath(changed).closed = false;
		});
		image.pathAnchor = -2;
		return true;
	}
	if(const std::pair<int, float> found = segmentNear(image, at); found.first >= 0) {
		changePaths(image, "Add Anchor Point", [&](im::Structure& changed) {
			splitSegment(activePath(changed), static_cast<std::size_t>(found.first), found.second);
		});
		image.pathAnchor = -2;
		return true;
	}
	if(near >= 0) { // the last anchor of an open path: a drag pulls its handles again
		image.pathAnchor = near;
		image.pathMoved = true; // as a conversion
		return true;
	}
	return false;
}

} // namespace

/// @brief pen's press: edits the active path where pressed on it (editPath), else adds an anchor at its end (a new
/// path if none is active or the active one is closed).
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool pressPen(ImageDocument& image, Point at) {
	if(editPath(image, at)) return true;
	const im::Structure& structure = image.canvas->document().structure();
	const bool open = structure.activePath >= 0 &&
	                  static_cast<std::size_t>(structure.activePath) < structure.paths.size() &&
	                  !structure.paths[static_cast<std::size_t>(structure.activePath)].closed;
	changePaths(image, "Add Anchor Point", [&](im::Structure& changed) {
		if(!open) addPath(changed, "Work Path");
		im::VectorPath& path = activePath(changed);
		if(path.points.size() >= im::maxPathPoints)
			throw DocumentError("A path has at most " + std::to_string(im::maxPathPoints) + " anchors");
		const im::VectorPoint anchor{at.x, at.y};
		path.points.push_back({anchor, anchor, anchor});
	});
	image.pathAnchor = static_cast<int>(activePath(image.canvas->document()).points.size()) - 1;
	return true;
}

/// @brief pen's drag: pulls the new (or converted) anchor's handles, symmetric about it (a smooth point).
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool dragPen(const ImageDocument& image, Point at) {
	if(image.pathAnchor < 0) return false;
	const auto index = static_cast<std::size_t>(image.pathAnchor);
	image.canvas->document().changeStructure(
	    image.pathMoved ? "Convert Point" : "Add Anchor Point",
	    [&](im::Structure& changed) {
		    im::VectorPath& path = activePath(changed);
		    if(index >= path.points.size()) return;
		    im::PathPoint& point = path.points[index];
		    point.out = {at.x, at.y};
		    point.in = {2.0f * point.anchor.x - at.x, 2.0f * point.anchor.y - at.y};
	    },
	    true);
	return true;
}

/// @brief path-select's drag: moves the anchor pressed on (with its handles), or the whole active path.
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool dragPathSelect(ImageDocument& image, Point at) {
	const Point last = image.pathLast; // where the previous move left the pointer
	const float dx = at.x - last.x, dy = at.y - last.y;
	image.pathLast = at;
	if(dx == 0.0f && dy == 0.0f) return false;
	const int anchor = image.pathAnchor;
	image.canvas->document().changeStructure(
	    "Move Path",
	    [&](im::Structure& changed) {
		    im::VectorPath& path = activePath(changed);
		    for(std::size_t index = 0; index < path.points.size(); ++index) {
			    if(anchor >= 0 && std::cmp_not_equal(anchor, index)) continue;
			    for(im::VectorPoint* point :
				    {&path.points[index].anchor, &path.points[index].in, &path.points[index].out}) {
				    point->x += dx;
				    point->y += dy;
			    }
		    }
	    },
	    image.pathMoved);
	image.pathMoved = true;
	return true;
}

} // namespace affresco::format::editing
