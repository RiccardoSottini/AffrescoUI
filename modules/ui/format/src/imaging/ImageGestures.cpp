/// @file
/// format::editing: the gestures on the canvas, each pointer event becoming a stroke, a selection, a fill, a
/// gradient, a pick or a change of view.

#include "ImageDocuments.hpp"

#include <affresco/imaging/Composite.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <ranges>
#include <utility>

namespace affresco::format::editing {

namespace {

using imaging::Point;

/// How near the first corner a click closes a polygon, in surface pixels.
constexpr double closeDistance = 6.0;
/// @var maximumZoom
/// The largest zoom the gestures set.

/// The smallest zoom the gestures set.
constexpr double minimumZoom = 1.0 / 64.0, maximumZoom = 64.0;

/// The image the paint gestures change: the selection in quick mask, otherwise the active layer's pixels.
/// @param image The image; its message says why when there is none.
/// @return The image's id, or std::nullopt.
[[nodiscard]] std::optional<std::uint64_t> paintTarget(ImageDocument& image) {
	const imaging::Document& document = image.canvas->document();
	if(image.settings.quickMask) return imaging::Document::selectionId;
	const imaging::Layer* layer = document.activeLayer();
	if(layer == nullptr || layer->kind != imaging::LayerKind::pixel) {
		image.message = "Choose a pixel layer";
		return std::nullopt;
	}
	if(const auto why = document.paintable(layer->pixels)) {
		image.message = *why;
		return std::nullopt;
	}
	return layer->pixels;
}

/// Zooms by a factor, keeping a document point where it is on the screen.
/// @param image The image.
/// @param at The point.
/// @param factor The factor.
void zoomAt(ImageDocument& image, Point at, double factor) {
	imaging::CanvasView& view = image.view;
	const double zoom = std::clamp(view.zoom * factor, minimumZoom, maximumZoom);
	view.x = withinReach(at.x + (view.x - at.x) * view.zoom / zoom);
	view.y = withinReach(at.y + (view.y - at.y) * view.zoom / zoom);
	view.zoom = zoom;
}

/// What a press of the clone stamp does before it paints: a right click sets the source, and with no source
/// set it only says how to set one.
/// @param image The image.
/// @param at Where.
/// @return Whether the press was handled here, so no stroke starts.
bool pressCloneSource(ImageDocument& image, Point at) {
	ToolSettings& settings = image.settings;
	if(image.press.right) {
		settings.cloneSource = at;
		image.cloneOffset.reset();
		image.message = "Clone source set";
		return true;
	}
	if(!settings.cloneSource) {
		image.message = "Right-click to set the clone source";
		return true;
	}
	return false;
}

/// The step name of a stroke of the paint tools, as the History panel shows it.
/// @param settings The tool settings.
/// @return It.
[[nodiscard]] const char* strokeName(const ToolSettings& settings) noexcept {
	if(settings.quickMask) return "Quick Mask";
	if(settings.gesture == Gesture::erase) return "Eraser";
	if(settings.gesture == Gesture::retouch) {
		constexpr std::array<const char*, 6> names{"Dodge", "Burn", "Sponge", "Blur", "Sharpen", "Smudge"};
		const auto index =
		    static_cast<std::size_t>(settings.retouch) - static_cast<std::size_t>(imaging::StrokeMode::dodge);
		return index < names.size() ? names[index] : "Retouch"; // NOLINT(*-constant-array-index): checked
	}
	if(settings.gesture == Gesture::clone) return settings.healing ? "Healing Brush" : "Clone Stamp";
	return "Brush";
}

/// Starts a brush, eraser or clone stroke.
/// @param image The image.
/// @param at Where.
/// @return Whether the screen should hear of it.
bool startStroke(ImageDocument& image, Point at) {
	const ToolSettings& settings = image.settings;
	if(settings.gesture == Gesture::clone && pressCloneSource(image, at)) return true;
	const auto target = paintTarget(image);
	if(!target) return true;
	const auto mode = settings.gesture == Gesture::erase ? imaging::StrokeMode::erase
	                  : settings.gesture == Gesture::clone
	                      ? (settings.healing ? imaging::StrokeMode::heal : imaging::StrokeMode::clone)
	                  : settings.gesture == Gesture::retouch ? settings.retouch
	                                                         : imaging::StrokeMode::paint;
	image.stroke = std::make_unique<imaging::Stroke>(image.canvas->document(), *target, settings.tip, mode,
	                                                   settings.foreground, strokeName(settings));
	if((mode == imaging::StrokeMode::clone || mode == imaging::StrokeMode::heal) && settings.cloneSource) {
		// The offset is kept between strokes, so that the source follows the brush as in other editors
		if(!image.cloneOffset)
			image.cloneOffset = Point{settings.cloneSource->x - at.x, settings.cloneSource->y - at.y};
		image.stroke->setCloneOffset(image.cloneOffset->x, image.cloneOffset->y);
	}
	image.stroke->add({at.x, at.y, image.pressure});
	return false;
}

/// The selection mode of a press: Shift held adds, Alt subtracts, both intersect.
/// @param mods The keys held.
/// @param tool The tool's mode, when neither is held.
/// @return The mode.
[[nodiscard]] imaging::SelectionMode gestureMode(affresco::Mods mods, imaging::SelectionMode tool) noexcept {
	if(mods.shift() && mods.alt()) return imaging::SelectionMode::intersect;
	if(mods.shift()) return imaging::SelectionMode::add;
	if(mods.alt()) return imaging::SelectionMode::subtract;
	return tool;
}

/// Sets a marquee's corners from the press to a point: a square while Shift is held, from the press as the
/// centre while Alt is (a key held since the press only chose the selection mode); a crop with a ratio keeps it.
/// @param press The press.
/// @param mods The keys held now.
/// @param at Where the pointer is.
/// @param ratio The width over the height the box keeps, or 0 for any.
void stretchBox(Press& press, affresco::Mods mods, Point at, float ratio) noexcept {
	float dx = at.x - press.start.x, dy = at.y - press.start.y;
	if(ratio > 0.0f) {
		const float height = std::max(std::abs(dy), std::abs(dx) / ratio);
		dx = std::copysign(height * ratio, dx);
		dy = std::copysign(height, dy);
	} else if(mods.shift() && !press.shiftHeld) {
		const float side = std::max(std::abs(dx), std::abs(dy));
		dx = std::copysign(side, dx);
		dy = std::copysign(side, dy);
	}
	const bool centred = mods.alt() && !press.altHeld;
	press.boxFrom = centred ? Point{press.start.x - dx, press.start.y - dy} : press.start;
	press.boxTo = {press.start.x + dx, press.start.y + dy};
}

/// Adds a point to the lasso or polygon, or closes the polygon at its first corner.
/// @param image The image.
/// @param at Where.
/// @return Whether the screen should hear of it.
bool addCorner(ImageDocument& image, Point at) {
	std::vector<Point>& path = image.path;
	if(path.empty()) image.pathMode = image.press.mode;
	if(image.settings.gesture == Gesture::polygonLasso && path.size() >= 3) {
		const double distance = std::hypot(at.x - path.front().x, at.y - path.front().y) * image.view.zoom;
		if(distance <= closeDistance) {
			imaging::Document& document = image.canvas->document();
			imaging::select(document, "Polygonal Lasso",
			                imaging::polygonCoverage(document.width(), document.height(), path, image.limits),
			                image.pathMode);
			path.clear();
			return true;
		}
	}
	if(image.settings.gesture == Gesture::lasso) path.clear();
	if(path.size() < image.limits.polygonPoints) path.push_back(at);
	return image.settings.gesture == Gesture::polygonLasso;
}

/// Picks the foreground colour (the background's with the right button) from the flattened document.
/// @param image The image.
/// @param at Where.
/// @return Whether a colour was picked.
bool pickColour(ImageDocument& image, Point at) {
	const imaging::Document& document = image.canvas->document();
	const int x = static_cast<int>(std::floor(at.x)), y = static_cast<int>(std::floor(at.y));
	if(x < 0 || y < 0 || x >= document.width() || y >= document.height()) return false;
	imaging::Pixel colour = imaging::Sampler(document, 0).at(x, y);
	colour.alpha = 1.0f;
	(image.press.right ? image.settings.background : image.settings.foreground) = colour;
	return true;
}

/// Selects with the magic wand from the pixel clicked.
/// @param document The document.
/// @param settings The tool settings: the sampling.
/// @param mode The selection mode.
/// @param at Where, in document pixels.
/// @return Whether it was on the document, so the selection changed.
bool clickWand(imaging::Document& document, const ToolSettings& settings, imaging::SelectionMode mode, Point at) {
	const int x = static_cast<int>(std::floor(at.x)), y = static_cast<int>(std::floor(at.y));
	if(x < 0 || y < 0 || x >= document.width() || y >= document.height()) return false;
	imaging::select(document, "Magic Wand", imaging::wandCoverage(document, x, y, settings.sample), mode);
	return true;
}

/// Adds points to the quick-selection stroke up to a point, a quarter of the brush apart along the way.
/// @param image The image.
/// @param at Where.
void addQuickPoint(ImageDocument& image, Point at) {
	std::vector<Point>& path = image.path;
	const float step = std::max(1.0f, image.settings.tip.size / 4.0f);
	if(path.empty()) {
		path.push_back(at);
		return;
	}
	const Point from = path.back();
	const float distance = std::hypot(at.x - from.x, at.y - from.y);
	const int steps = static_cast<int>(std::min(distance / step, static_cast<float>(image.limits.polygonPoints)));
	for(int index = 1; index <= steps && path.size() < image.limits.polygonPoints; ++index) {
		const float share = static_cast<float>(index) * step / distance;
		path.push_back({from.x + (at.x - from.x) * share, from.y + (at.y - from.y) * share});
	}
}

/// Selects what the quick-selection stroke found, in the press's mode, and clears the stroke.
/// @param image The image.
void closeQuickSelection(ImageDocument& image) {
	imaging::Document& document = image.canvas->document();
	std::vector<Point> path = std::move(image.path);
	image.path.clear();
	if(path.empty()) return;
	imaging::select(document, "Quick Selection",
	                imaging::quickCoverage(document, path, image.settings.tip.size / 2.0f, image.settings.sample),
	                image.press.mode);
}

/// The selection's bounds as a box, left, top, right, bottom (all zero without a selection).
/// @param document The document.
[[nodiscard]] std::array<float, 4> selectionBox(const imaging::Document& document) {
	const auto [x, y, width, height] = imaging::selectionBounds(document);
	return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + width),
	        static_cast<float>(y + height)};
}

/// The turn about a box's centre from one point to another, degrees clockwise (the rotation handle's drag).
/// @param box The box, left, top, right, bottom.
/// @param from Where the drag began.
/// @param to Where it is.
[[nodiscard]] float turnOf(const std::array<float, 4>& box, Point from, Point to) noexcept {
	const float centreX = (box[0] + box[2]) / 2.0f, centreY = (box[1] + box[3]) / 2.0f;
	const double turn = std::atan2(to.y - centreY, to.x - centreX) - std::atan2(from.y - centreY, from.x - centreX);
	return static_cast<float>(std::remainder(turn * 180.0 / std::numbers::pi, 360.0));
}

/// selection-box's and layer-box's press: picks the handle of the box pressed on (the selection's, or the
/// active layer's pixels'), or inside it to move it.
/// @param image The image; its message says why when there is no box.
/// @param at Where.
/// @return Whether the screen should hear of it.
bool pressSelectionBox(ImageDocument& image, Point at) {
	const imaging::Document& document = image.canvas->document();
	image.boxHandle = -1;
	if(image.settings.gesture == Gesture::layerBox) {
		const auto box = activeLayerBox(image);
		if(!box) {
			image.message = "Choose a pixel layer with pixels";
			return true;
		}
		image.boxBefore = *box;
	} else if(!document.hasSelection()) {
		image.message = "Select something to transform";
		return true;
	} else image.boxBefore = selectionBox(document);
	image.boxNow = image.boxBefore;
	image.boxAngle = 0.0f;
	constexpr float handleReach = 6.0f; // window units around a handle
	image.boxHandle =
	    boxHandleAt(image.boxBefore, at, handleReach / static_cast<float>(std::max(image.view.zoom, 1e-6)));
	return image.boxHandle >= 0;
}

/// Fills with the paint bucket from the pixel clicked.
/// @param image The image; its message says why when nothing can be filled.
/// @param at Where, in document pixels.
void clickFill(ImageDocument& image, Point at) {
	const auto target = paintTarget(image);
	if(!target) return;
	const ToolSettings& settings = image.settings;
	imaging::fillAt(image.canvas->document(), *target, static_cast<int>(std::floor(at.x)),
	                static_cast<int>(std::floor(at.y)), settings.foreground, settings.sample, settings.opacity);
}

/// The topmost visible pixel layer with paint at a place, among some layers and the groups' layers.
/// @param document The document.
/// @param layers The layers, the bottom one first.
/// @param x The place's column.
/// @param y Its row.
/// @return The layer's id, or 0 for none.
[[nodiscard]] std::uint64_t paintedLayerAt(const imaging::Document& document, const std::vector<std::uint64_t>& layers,
                                           int x, int y) {
	for(const std::uint64_t id : std::views::reverse(layers)) {
		const imaging::Layer& layer = document.structure().layers.at(id);
		if(!layer.visible) continue;
		if(layer.kind == imaging::LayerKind::group) {
			if(const std::uint64_t found = paintedLayerAt(document, layer.children, x, y)) return found;
		} else if(layer.kind == imaging::LayerKind::pixel && document.image(layer.pixels)->pixel(x, y).alpha > 0.0f)
			return id;
	}
	return 0;
}

/// move with autoSelect: makes the topmost layer painted under the press the active one.
/// @param document The document.
/// @param at Where, in document pixels.
/// @return Whether the active layer changed.
bool pickLayer(imaging::Document& document, Point at) {
	const std::uint64_t found = paintedLayerAt(document, document.structure().root, static_cast<int>(std::floor(at.x)),
	                                           static_cast<int>(std::floor(at.y)));
	if(found == 0 || found == document.structure().active) return false;
	document.setActive(found);
	return true;
}

/// Pans the view by how far the pointer moved since the press.
/// @param image The image.
/// @param event The event.
void panView(ImageDocument& image, const imaging::CanvasPointer& event) {
	const Press& press = image.press;
	image.view.x = withinReach(press.view.x - (event.pointer.position.x - press.surfaceX) / press.view.zoom);
	image.view.y = withinReach(press.view.y - (event.pointer.position.y - press.surfaceY) / press.view.zoom);
}

/// Whether a tool's press goes to pressVector(): type, pen and path selection.
/// @param gesture The tool's gesture.
/// @return true for those.
[[nodiscard]] bool pressesVector(Gesture gesture) noexcept {
	return gesture == Gesture::text || gesture == Gesture::pen || gesture == Gesture::pathSelect;
}

/// Whether a tool paints a stroke: paint, erase, clone and retouch.
/// @param gesture The tool's gesture.
/// @return true for those.
[[nodiscard]] bool paintsStroke(Gesture gesture) noexcept {
	return gesture == Gesture::paint || gesture == Gesture::erase || gesture == Gesture::clone ||
	       gesture == Gesture::retouch;
}

/// Ends the stroke a painting tool's press began.
/// @param image The image.
/// @return Whether there was one.
bool finishStroke(ImageDocument& image) {
	if(!image.stroke) return false;
	image.stroke->finish();
	image.stroke.reset();
	return true;
}

/// quick-select's, selection-box's and layer-box's press: the stroke's first point, or the box's handle.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool pressSelecting(ImageDocument& image, Point at) {
	switch(image.settings.gesture) {
	case Gesture::quickSelect:
		image.path.clear();
		addQuickPoint(image, at);
		return true;
	case Gesture::selectionBox:
	case Gesture::layerBox:
		return pressSelectionBox(image, at);
	default:
		return false;
	}
}

/// quick-select's, selection-box's and layer-box's drag: the stroke goes on, or the box follows the handle.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool dragSelecting(ImageDocument& image, Point at) {
	const Gesture gesture = image.settings.gesture;
	if(gesture == Gesture::quickSelect) {
		addQuickPoint(image, at);
		return true;
	}
	if((gesture != Gesture::selectionBox && gesture != Gesture::layerBox) || image.boxHandle < 0) return false;
	image.boxNow = draggedBox(image.boxBefore, image.boxHandle, at.x - image.press.start.x, at.y - image.press.start.y);
	if(image.boxHandle == 9) image.boxAngle = turnOf(image.boxBefore, image.press.start, at);
	return true;
}

/// quick-select's, selection-box's and layer-box's release: selects what the stroke found, or transforms the
/// selection or the layer as the box was dragged.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool releaseSelecting(ImageDocument& image, Point at) {
	const Gesture gesture = image.settings.gesture;
	if(gesture == Gesture::quickSelect) {
		closeQuickSelection(image);
		return true;
	}
	if((gesture != Gesture::selectionBox && gesture != Gesture::layerBox) || image.boxHandle < 0) return false;
	const Point from = image.press.start;
	image.boxNow = draggedBox(image.boxBefore, image.boxHandle, at.x - from.x, at.y - from.y);
	image.boxAngle = image.boxHandle == 9 ? turnOf(image.boxBefore, from, at) : 0.0f;
	image.boxHandle = -1;
	if(gesture == Gesture::layerBox) transformLayerTo(image, image.boxBefore, image.boxNow, image.boxAngle);
	else transformSelectionTo(image, image.boxBefore, image.boxNow, image.boxAngle);
	return true;
}

/// What a tool does when a button goes down.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool pressTool(ImageDocument& image, Point at) {
	if(paintsStroke(image.settings.gesture)) return startStroke(image, at);
	switch(image.settings.gesture) {
	case Gesture::lasso:
	case Gesture::polygonLasso:
		return addCorner(image, at);
	case Gesture::magicWand:
		return clickWand(image.canvas->document(), image.settings, image.press.mode, at);
	case Gesture::move:
		return image.settings.autoSelect && pickLayer(image.canvas->document(), at);
	case Gesture::fill:
		clickFill(image, at);
		return true;
	case Gesture::sample:
		return pickColour(image, at);
	case Gesture::zoom:
		zoomAt(image, at, image.press.right ? 0.5 : 2.0);
		return true;
	default:
		return pressesVector(image.settings.gesture) ? pressVector(image, at) : pressSelecting(image, at);
	}
}

/// What a tool does as the pointer moves with a button down.
/// @param image The image.
/// @param event The event.
/// @return Whether the screen should hear of it.
bool dragTool(ImageDocument& image, const imaging::CanvasPointer& event) {
	const Point at{static_cast<float>(event.x), static_cast<float>(event.y)};
	switch(image.settings.gesture) {
	case Gesture::paint:
	case Gesture::erase:
	case Gesture::clone:
	case Gesture::retouch:
		if(image.stroke) image.stroke->add({at.x, at.y, image.pressure});
		return false;
	case Gesture::lasso:
		if(image.path.size() < image.limits.polygonPoints) image.path.push_back(at);
		return false;
	case Gesture::pan:
		panView(image, event);
		return true;
	case Gesture::sample:
		return pickColour(image, at);
	case Gesture::pen:
	case Gesture::pathSelect:
		return dragVector(image, at);
	default:
		return dragSelecting(image, at);
	}
}

/// A marquee's selection, or none for a click without a drag (kept for reselect).
/// @param image The image: its document, the marquee's shape in its settings, and the press's selection mode.
/// @param from One corner of the box.
/// @param at The opposite corner.
void selectShape(ImageDocument& image, Point from, Point at) {
	imaging::Document& document = image.canvas->document();
	const ToolSettings& settings = image.settings;
	const imaging::SelectionMode mode = image.press.mode;
	if(std::abs(at.x - from.x) < 1.0f && std::abs(at.y - from.y) < 1.0f) {
		if(mode == imaging::SelectionMode::replace) deselectKeeping(image);
		return;
	}
	if(settings.gesture == Gesture::selectRectangle)
		imaging::select(document, "Rectangular Marquee",
		                imaging::rectangleCoverage(document.width(), document.height(), from, at), mode);
	else
		imaging::select(document, "Elliptical Marquee",
		                imaging::ellipseCoverage(document.width(), document.height(), from, at), mode);
}

/// Draws the gradient from the press to a point.
/// @param image The image.
/// @param at Where the button went up.
void drawGradient(ImageDocument& image, Point at) {
	const auto target = paintTarget(image);
	if(!target) return;
	const ToolSettings& settings = image.settings;
	imaging::Gradient gradient;
	if(settings.gradient) gradient = *settings.gradient;
	else gradient.stops = {{0.0f, settings.foreground}, {1.0f, settings.background}};
	imaging::drawGradient(image.canvas->document(), *target, gradient, settings.shape, image.press.start, at,
	                      settings.opacity, settings.gradientOptions);
}

/// Selects inside the lasso's path, if it has an area, and clears the path.
/// @param image The image.
void closeLasso(ImageDocument& image) {
	imaging::Document& document = image.canvas->document();
	if(image.path.size() >= 3)
		imaging::select(document, "Lasso",
		                imaging::polygonCoverage(document.width(), document.height(), image.path, image.limits),
		                image.press.mode);
	image.path.clear();
}

/// Crops to the box dragged, as a marquee's: a square while Shift is held, from the centre while Alt is.
/// @param image The image.
void cropToDrag(ImageDocument& image) {
	const Point from = image.press.boxFrom, at = image.press.boxTo;
	const float left = std::min(from.x, at.x), top = std::min(from.y, at.y);
	crop(image, static_cast<int>(std::lround(left)), static_cast<int>(std::lround(top)),
	     static_cast<int>(std::lround(std::max(from.x, at.x) - left)),
	     static_cast<int>(std::lround(std::max(from.y, at.y) - top)));
}

/// What a tool does when the button goes up.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool releaseTool(ImageDocument& image, Point at) {
	const Point from = image.press.start;
	if(paintsStroke(image.settings.gesture)) return finishStroke(image);
	switch(image.settings.gesture) {
	case Gesture::selectRectangle:
	case Gesture::selectEllipse:
		selectShape(image, image.press.boxFrom, image.press.boxTo);
		return true;
	case Gesture::lasso:
		closeLasso(image);
		return true;
	case Gesture::gradient:
		drawGradient(image, at);
		return true;
	case Gesture::move:
		moveActiveLayer(image.canvas->document(), static_cast<int>(std::lround(at.x - from.x)),
		                static_cast<int>(std::lround(at.y - from.y)));
		return true;
	case Gesture::crop:
		cropToDrag(image);
		return true;
	case Gesture::shape:
		return releaseVector(image, at);
	default:
		return releaseSelecting(image, at);
	}
}

/// The press a button going down begins.
/// @param image The image.
/// @param event The press.
/// @param at Where, in document pixels.
/// @return The press.
[[nodiscard]] Press pressOf(const ImageDocument& image, const imaging::CanvasPointer& event, Point at) {
	return {true,
	        event.pointer.button == affresco::MouseButton::Right,
	        at,
	        at,
	        static_cast<double>(event.pointer.position.x),
	        static_cast<double>(event.pointer.position.y),
	        image.view,
	        image.spaceHeld,
	        gestureMode(event.pointer.mods, image.settings.mode),
	        event.pointer.mods.shift(),
	        event.pointer.mods.alt(),
	        at,
	        at};
}

/// Stretches the press's box to the pointer, crop's to its ratio.
/// @param image The image.
/// @param event The move or release.
/// @param at Where, in document pixels.
void stretchTo(ImageDocument& image, const imaging::CanvasPointer& event, Point at) noexcept {
	stretchBox(image.press, event.pointer.mods, at,
	           image.settings.gesture == Gesture::crop ? image.settings.cropRatio : 0.0f);
}

} // namespace

double withinReach(double coordinate) noexcept {
	constexpr double farthest = 1e9;
	return std::clamp(coordinate, -farthest, farthest);
}

bool cancelPointer(ImageDocument& image) {
	if(!std::exchange(image.press.down, false)) return false;
	image.stroke.reset(); // which puts its step back
	image.path.clear();
	return true;
}

void pinchView(ImageDocument& image, Vec2 middle, Vec2 moved, float factor) {
	imaging::CanvasView& view = image.view;
	view.x = withinReach(view.x - static_cast<double>(moved.x) / view.zoom);
	view.y = withinReach(view.y - static_cast<double>(moved.y) / view.zoom);
	const auto [x, y] = view.toDocument(static_cast<double>(middle.x), static_cast<double>(middle.y));
	zoomAt(image, {static_cast<float>(x), static_cast<float>(y)}, static_cast<double>(factor));
}

bool applyPointer(ImageDocument& image, const imaging::CanvasPointer& event) {
	const Point at{static_cast<float>(event.x), static_cast<float>(event.y)};
	Press& press = image.press;
	try {
		switch(event.pointer.kind) {
		case affresco::PointerKind::scroll:
			zoomAt(image, at, std::pow(1.1, static_cast<double>(event.pointer.scroll.y)));
			return true;
		case affresco::PointerKind::press:
			press = pressOf(image, event, at);
			image.message.clear();
			return !press.pan && pressTool(image, at);
		case affresco::PointerKind::move:
			if(!press.down) return false;
			press.last = at;
			stretchTo(image, event, at);
			if(!press.pan) return dragTool(image, event);
			panView(image, event);
			return true;
		case affresco::PointerKind::release:
			if(!press.down) return false;
			press.down = false;
			stretchTo(image, event, at);
			return press.pan || releaseTool(image, at);
		}
	} catch(const DocumentError& error) {
		image.stroke.reset();
		image.path.clear();
		image.message = error.what();
		return true;
	}
	return false;
}

} // namespace affresco::format::editing
