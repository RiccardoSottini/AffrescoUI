/// @file
/// @brief format::editing: the "image" step's geometry: canvasSize, imageSize, rotateCanvas, flipCanvas,
/// convertFormat, transformLayer, transformSelection, alignLayer and distributeLayers; its operation list goes on
/// with the merges (ImageMerges.cpp) and the clipboard (ImageClipboard.cpp). The sampling is in ImageSampling.cpp.
///
/// A change of the image's size makes a new document and forgets the history, as crop does; a change that keeps the
/// size (a flip, a half turn, a layer's transform) is one undoable step.

#include "ImageOperations.hpp"
#include "ImageSampling.hpp"

#include "affresco/imaging/Composite.hpp"
#include "affresco/imaging/Selection.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format::editing {

namespace {

using imaging::Pixel;
using imaging::tileSize;

/// @var mostScale
/// @brief The largest scale of a layer's transform, in percent.

/// @brief The smallest scale of a layer's transform, in percent (negative flips it).
constexpr double leastScale = 1.0, mostScale = 10000.0;

/// @brief Refuses a size beyond an image's limits.
/// @param image The image.
/// @param width The width.
/// @param height The height.
/// @throws DocumentError If it is beyond them.
void checkSize(const ImageDocument& image, int width, int height) {
	const imaging::Limits& limits = image.limits;
	if(width < 1 || height < 1 || width > limits.side || height > limits.side ||
	   static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > limits.pixels)
		throw DocumentError("An image is 1 to " + std::to_string(limits.side) + " pixels a side, and at most " +
		                    std::to_string(limits.pixels) + " pixels");
}

/// @brief Samples every image of the document anew: one step when the size stays, otherwise a new document (which
/// forgets the history). The selection goes.
/// @param image The image.
/// @param name The step's name.
/// @param width The new width.
/// @param height The new height.
/// @param sampling How the images are sampled.
/// @throws DocumentError If the size is beyond the limits.
void reshape(ImageDocument& image, const std::string& name, int width, int height, const Sampling& sampling) {
	settle(image);
	checkSize(image, width, height);
	imaging::Document& old = image.canvas->document();
	imaging::Structure structure = old.structure();
	structure.selection = false;
	for(auto& [id, layerImage] : structure.images)
		layerImage = remapped(*layerImage, width, height, layerImage->format(), sampling, image.limits);
	if(width == old.width() && height == old.height()) {
		old.changeStructure(name, [&](imaging::Structure& changed) { changed = structure; });
		return;
	}
	auto made = std::make_unique<imaging::Document>(width, height, image.limits, old.format());
	made->changeStructure(name, [&](imaging::Structure& replaced) { replaced = structure; });
	made->clearHistory();
	replaceDocument(image, std::move(made));
}

/// @brief convertFormat: converts the image to 8 bits a channel or to 16-bit floats, every layer's pixels (masks and
/// the selection stay 8-bit), and forgets the history.
/// @param image The image.
/// @param with format ("rgba8" or "rgba16f").
/// @throws DocumentError If the format is unknown.
void convertFormat(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	const std::string name = textOf(with, "format", "rgba8");
	if(name != "rgba8" && name != "rgba16f") throw DocumentError("Unknown format " + name);
	const imaging::PixelFormat format = name == "rgba8" ? imaging::PixelFormat::rgba8 : imaging::PixelFormat::rgba16f;
	const imaging::Document& old = image.canvas->document();
	if(old.format() == format) return;
	imaging::Structure structure = old.structure();
	const Sampling same{Mapping{1.0, 0.0, 0.0, 0.0, 1.0, 0.0}};
	for(auto& [id, layerImage] : structure.images)
		if(layerImage && layerImage->format() != imaging::PixelFormat::mask8)
			layerImage = remapped(*layerImage, old.width(), old.height(), format, same, image.limits);
	auto made = std::make_unique<imaging::Document>(old.width(), old.height(), image.limits, format);
	made->changeStructure(name == "rgba8" ? "8 Bits/Channel" : "16 Bits/Channel",
	                      [&](imaging::Structure& replaced) { replaced = structure; });
	made->clearHistory();
	replaceDocument(image, std::move(made));
}

/// @brief How far across and down a name places the old image in a new canvas.
/// @param name "top-left", "top", "top-right", "left", "center", "right", "bottom-left", "bottom" or "bottom-right".
/// @return 0, 0.5 or 1 across and down.
/// @throws DocumentError If the name is unknown.
[[nodiscard]] std::pair<double, double> anchorOf(std::string_view name) {
	constexpr std::array<std::string_view, 9> names{"top-left", "top",         "top-right", "left",        "center",
	                                                "right",    "bottom-left", "bottom",    "bottom-right"};
	const auto found = std::ranges::find(names, name);
	if(found == names.end()) throw DocumentError("Unknown anchor " + std::string(name));
	const auto index = found - names.begin();
	return {static_cast<double>(index % 3) / 2.0, static_cast<double>(index / 3) / 2.0};
}

/// @brief canvasSize: makes the canvas larger or smaller, the image placed by an anchor; new parts are transparent.
/// @param image The image.
/// @param with width, height (the image's by default), anchor ("center" by default).
/// @throws DocumentError If the size is beyond the limits or the anchor unknown.
void canvasSize(ImageDocument& image, const json& with, Window*) {
	settle(image);
	const imaging::Document& old = image.canvas->document();
	const int width = wholeOf(with, "width", old.width()), height = wholeOf(with, "height", old.height());
	checkSize(image, width, height);
	const auto [across, down] = anchorOf(textOf(with, "anchor", "center"));
	const double left = std::floor((width - old.width()) * across), top = std::floor((height - old.height()) * down);
	if(width == old.width() && height == old.height()) return;
	reshape(image, "Canvas Size", width, height, {{1.0, 0.0, -left, 0.0, 1.0, -top}});
}

/// @brief imageSize: resamples the image to a size; given one side only (the other absent or null), the other keeps
/// the proportions.
/// @param image The image.
/// @param with width, height.
/// @throws DocumentError If the size is beyond the limits.
void imageSize(ImageDocument& image, const json& with, Window*) {
	settle(image);
	const imaging::Document& old = image.canvas->document();
	const auto given = [&with](const char* key) { return with.contains(key) && with[key].is_number(); };
	const bool across = given("width"), down = given("height");
	const auto proportional = [](int side, int to, int from) {
		return static_cast<int>(std::clamp(std::lround(static_cast<double>(side) * to / from), 1L, 1L << 30));
	};
	int width = wholeOf(with, "width", old.width()), height = wholeOf(with, "height", old.height());
	if(across && !down && width >= 1) height = proportional(old.height(), width, old.width());
	if(down && !across && height >= 1) width = proportional(old.width(), height, old.height());
	checkSize(image, width, height);
	if(width == old.width() && height == old.height()) return;
	const double scaleX = static_cast<double>(old.width()) / width, scaleY = static_cast<double>(old.height()) / height;
	const int samples = static_cast<int>(std::ceil(std::min(std::max(scaleX, scaleY), double{mostSamples})));
	reshape(image, "Image Size", width, height, {{scaleX, 0.0, 0.0, 0.0, scaleY, 0.0}, samples, true});
}

/// @brief rotateCanvas: turns the whole image clockwise by a quarter, a half or three quarters.
/// @param image The image.
/// @param with angle (degrees: 90, 180 or 270, or the same less 360).
/// @throws DocumentError If the angle isn't a quarter turn.
void rotateCanvas(ImageDocument& image, const json& with, Window*) {
	settle(image);
	const imaging::Document& old = image.canvas->document();
	const double width = old.width(), height = old.height();
	const int angle = ((wholeOf(with, "angle", 90) % 360) + 360) % 360;
	if(angle == 0) return;
	if(angle == 90)
		return reshape(image, "Rotate Canvas", old.height(), old.width(), {{0.0, 1.0, 0.0, -1.0, 0.0, height}});
	if(angle == 180)
		return reshape(image, "Rotate Canvas", old.width(), old.height(), {{-1.0, 0.0, width, 0.0, -1.0, height}});
	if(angle == 270)
		return reshape(image, "Rotate Canvas", old.height(), old.width(), {{0.0, -1.0, width, 1.0, 0.0, 0.0}});
	throw DocumentError("A canvas turns by 90, 180 or 270 degrees");
}

/// @brief flipCanvas: mirrors the whole image.
/// @param image The image.
/// @param with direction ("horizontal", left to right, by default; or "vertical").
/// @throws DocumentError If the direction is unknown.
void flipCanvas(ImageDocument& image, const json& with, Window*) {
	settle(image);
	const imaging::Document& old = image.canvas->document();
	const std::string direction = textOf(with, "direction", "horizontal");
	if(direction != "horizontal" && direction != "vertical") throw DocumentError("Unknown direction " + direction);
	const bool across = direction == "horizontal";
	reshape(image, across ? "Flip Canvas Horizontal" : "Flip Canvas Vertical", old.width(), old.height(),
	        {across ? Mapping{-1.0, 0.0, static_cast<double>(old.width()), 0.0, 1.0, 0.0}
	                : Mapping{1.0, 0.0, 0.0, 0.0, -1.0, static_cast<double>(old.height())}});
}

/// @brief The box around an image's pixels that aren't transparent, or nothing when there are none.
/// @param image The image.
/// @return Its left, top, right and bottom edges.
[[nodiscard]] std::optional<std::array<int, 4>> contentBox(const imaging::Image& image) {
	int left = image.width(), top = image.height(), right = 0, bottom = 0;
	for(int row = 0; row < image.rows(); ++row)
		for(int column = 0; column < image.columns(); ++column) {
			const auto tile = image.tile({0, column, row});
			if(!tile) continue;
			for(int y = 0; y < tileSize; ++y)
				for(int x = 0; x < tileSize; ++x) {
					const int atX = column * tileSize + x, atY = row * tileSize + y;
					if(atX >= image.width() || atY >= image.height() || tile->pixel(x, y).alpha <= 0.0f) continue;
					left = std::min(left, atX);
					top = std::min(top, atY);
					right = std::max(right, atX + 1);
					bottom = std::max(bottom, atY + 1);
				}
		}
	if(right <= left || bottom <= top) return std::nullopt;
	return std::array{left, top, right, bottom};
}

/// @brief The sampling that moves, scales, flips and turns an image about a centre, or nothing when it changes nothing.
/// @param with x and y (pixels), scaleX and scaleY (percent, 100 by default; negative flips), angle (degrees,
/// clockwise).
/// @param centreX The centre across.
/// @param centreY The centre down.
/// @return The sampling.
/// @throws DocumentError If a scale is under 1 %.
[[nodiscard]] std::optional<Sampling> boxSampling(const json& with, double centreX, double centreY) {
	const auto scaleOf = [&](std::string_view key) {
		const double scale = std::clamp(numberOf(with, key, 100.0), -mostScale, mostScale);
		if(std::abs(scale) < leastScale) throw DocumentError("A layer scales by at least 1 %");
		return scale / 100.0;
	};
	const double scaleX = scaleOf("scaleX"), scaleY = scaleOf("scaleY");
	const double degrees = std::fmod(numberOf(with, "angle", 0.0), 360.0);
	const double moveX = std::clamp(numberOf(with, "x", 0.0), -farthest, farthest);
	const double moveY = std::clamp(numberOf(with, "y", 0.0), -farthest, farthest);
	if(scaleX == 1.0 && scaleY == 1.0 && degrees == 0.0 && moveX == 0.0 && moveY == 0.0) return std::nullopt;
	// From the new image back to the old: p = C + S⁻¹ R⁻¹ (p' - C - T), R clockwise with y down
	const double radians = degrees * std::numbers::pi / 180.0, cosine = std::cos(radians), sine = std::sin(radians);
	const double toX = centreX + moveX, toY = centreY + moveY;
	Sampling sampling;
	sampling.mapping = {cosine / scaleX, sine / scaleX,   centreX - (cosine * toX + sine * toY) / scaleX,
	                    -sine / scaleY,  cosine / scaleY, centreY - (-sine * toX + cosine * toY) / scaleY};
	const bool quarter = std::fmod(degrees, 90.0) == 0.0;
	const bool whole = moveX == std::round(moveX) && moveY == std::round(moveY);
	sampling.smooth = !(quarter && whole && std::abs(scaleX) == 1.0 && std::abs(scaleY) == 1.0);
	sampling.samples =
	    static_cast<int>(std::ceil(std::min(1.0 / std::min(std::abs(scaleX), std::abs(scaleY)), double{mostSamples})));
	return sampling;
}

/// @brief Whether a transform only moves a layer that moves with its content (a type or shape layer, when active):
/// it neither scales nor turns it.
/// @param document The document.
/// @param layer The layer.
/// @param id Its id.
/// @param with transformLayer's arguments.
/// @return Whether it does.
[[nodiscard]] bool movesWithContent(const imaging::Document& document, const imaging::Layer& layer, std::uint64_t id,
                                    const json& with) {
	return layer.content.kind != imaging::ContentKind::none && id == document.structure().active &&
	       numberOf(with, "scaleX", 100.0) == 100.0 && numberOf(with, "scaleY", 100.0) == 100.0 &&
	       numberOf(with, "angle", 0.0) == 0.0;
}

/// @brief The centre a layer's image turns about: of its pixels' box, or of the document when it has none.
/// @param document The document.
/// @param pixels The image.
/// @return The centre, across and down.
[[nodiscard]] std::pair<double, double> centreOf(const imaging::Document& document, const imaging::Image& pixels) {
	const auto box = contentBox(pixels);
	return {box ? ((*box)[0] + (*box)[2]) / 2.0 : document.width() / 2.0,
	        box ? ((*box)[1] + (*box)[3]) / 2.0 : document.height() / 2.0};
}

/// @brief Moves, scales, flips and turns a pixel layer (with its mask) about the centre of its pixels, as one step.
/// @param image The image.
/// @param with transformLayer's arguments.
/// @param name The step's name.
/// @throws DocumentError If the layer isn't a pixel layer, is locked, or a scale is under 1 %.
void transform(ImageDocument& image, const json& with, const std::string& name) {
	imaging::Document& document = image.canvas->document();
	const std::uint64_t id = layerOf(image, with);
	const imaging::Layer layer = *document.layer(id);
	if(layer.kind != imaging::LayerKind::pixel) throw DocumentError("Transform a pixel layer");
	if(layer.locks.position || layer.locks.all) throw DocumentError("The layer's position is locked");
	if(movesWithContent(document, layer, id, with)) {
		moveActiveLayer(document, wholeOf(with, "x", 0), wholeOf(with, "y", 0));
		return;
	}
	if(const auto why = document.paintable(layer.pixels)) throw DocumentError(*why);
	const auto [centreX, centreY] = centreOf(document, *document.image(layer.pixels));
	const std::optional<Sampling> sampling = boxSampling(with, centreX, centreY);
	if(!sampling) return;
	const auto remap = [&](std::uint64_t from) {
		const imaging::Image& old = *document.image(from);
		return remapped(old, old.width(), old.height(), old.format(), *sampling, image.limits);
	};
	auto pixels = remap(layer.pixels);
	auto mask = layer.mask != 0 ? remap(layer.mask) : nullptr;
	document.changeStructure(name, [&](imaging::Structure& changed) {
		changed.images[layer.pixels] = pixels;
		if(mask) changed.images[layer.mask] = mask;
	});
}

/// @brief transformLayer: moves, scales, flips and turns a pixel layer (with its mask) about the centre of its
/// pixels, as one step.
/// @param image The image.
/// @param with id (the active layer by default), x and y (pixels), scaleX and scaleY (percent, 100 by default;
/// negative flips), angle (degrees, clockwise).
/// @throws DocumentError If the layer isn't a pixel layer, is locked, or a scale is under 1 %.
void transformLayer(ImageDocument& image, const json& with, Window*) {
	settle(image);
	transform(image, with, "Free Transform");
}

/// @brief transformSelection: moves, scales, flips and turns the selection (not the pixels) about the centre of its
/// bounds, as one step.
/// @param image The image.
/// @param with x and y (pixels), scaleX and scaleY (percent, 100 by default; negative flips), angle (degrees,
/// clockwise).
/// @throws DocumentError If there is no selection, or a scale is under 1 %.
void transformSelection(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	if(!document.hasSelection()) throw DocumentError("There is no selection to transform");
	const std::array<int, 4> bounds = imaging::selectionBounds(document);
	const std::optional<Sampling> sampling =
	    boxSampling(with, bounds[0] + bounds[2] / 2.0, bounds[1] + bounds[3] / 2.0);
	if(!sampling) return;
	const imaging::Image& old = document.selection();
	const auto moved = remapped(old, old.width(), old.height(), old.format(), *sampling, image.limits, Pixel{});
	imaging::Coverage coverage;
	for(const imaging::TileKey& key : moved->writtenTiles())
		if(auto tile = moved->tile(key)) coverage.emplace(std::pair{key.column, key.row}, std::move(tile));
	imaging::select(document, "Transform Selection", coverage, imaging::SelectionMode::replace);
}

/// @brief alignLayer: moves a pixel layer so that the box around its pixels lines up with an edge or the middle of
/// the selection's bounds (the image's without a selection), as one step.
/// @param image The image.
/// @param with id (the active layer by default), edge ("left", "center", "right", "top", "middle" or "bottom").
/// @throws DocumentError If the edge is unknown, or the layer can't be moved.
void alignLayer(ImageDocument& image, const json& with, Window*) {
	settle(image);
	const imaging::Document& document = image.canvas->document();
	const std::string edge = textOf(with, "edge", "left");
	constexpr std::array<std::string_view, 6> edges{"left", "center", "right", "top", "middle", "bottom"};
	const auto found = std::ranges::find(edges, edge);
	if(found == edges.end()) throw DocumentError("Unknown edge " + edge);
	const std::uint64_t id = layerOf(image, with);
	const imaging::Layer& layer = *document.layer(id);
	if(layer.kind != imaging::LayerKind::pixel) throw DocumentError("Align a pixel layer");
	const auto box = contentBox(*document.image(layer.pixels));
	if(!box) return;
	std::array<int, 4> to{0, 0, document.width(), document.height()};
	if(document.hasSelection()) {
		const auto [x, y, width, height] = imaging::selectionBounds(document);
		to = {x, y, x + width, y + height};
	}
	// Across for the first three, down for the others; each at the start, the middle or the end
	const auto index = static_cast<std::size_t>(found - edges.begin());
	const std::size_t axis = index < 3 ? 0 : 1, where = index % 3;
	const auto at = [where, axis](const std::array<int, 4>& edges4) {
		const double start = edges4[axis], end = edges4[axis + 2];
		return where == 0 ? start : where == 2 ? end : (start + end) / 2.0;
	};
	const double move = std::round(at(to) - at(*box));
	transform(image, {{"id", std::to_string(id)}, {axis == 0 ? "x" : "y", move}}, "Align Layer");
}

/// @brief A pixel layer that distributeLayers moves: its image, and its edge or middle on the axis.
struct Placed {
	std::uint64_t pixels = 0; ///< The layer's image.
	double at = 0.0;          ///< Its edge or middle on the axis.
};

/// @brief The pixel layers distributeLayers spaces, each once, with where they are on the axis (empty ones left out).
/// @param image The image.
/// @param ids The layers, as ids.
/// @param axis 0 across, 1 down.
/// @param where 0 the start, 1 the middle, 2 the end.
/// @return The layers, sorted by where they are.
/// @throws DocumentError If a layer isn't a plain pixel layer, or its position is locked.
[[nodiscard]] std::vector<Placed> placedLayers(const ImageDocument& image, const json& ids, std::size_t axis,
                                               std::size_t where) {
	const imaging::Document& document = image.canvas->document();
	std::vector<Placed> placed;
	for(const json& each : ids) {
		const imaging::Layer& layer =
		    *document.layer(layerOf(image, {{"id", each.is_string() ? each.get<std::string>() : each.dump()}}));
		if(std::ranges::any_of(placed, [&](const Placed& kept) { return kept.pixels == layer.pixels; })) continue;
		if(layer.kind != imaging::LayerKind::pixel || layer.content.kind != imaging::ContentKind::none)
			throw DocumentError("Distribute pixel layers");
		if(layer.locks.position || layer.locks.all) throw DocumentError("A layer's position is locked");
		const auto box = contentBox(*document.image(layer.pixels));
		if(!box) continue;
		const double start = (*box)[axis], end = (*box)[axis + 2];
		placed.push_back({layer.pixels, where == 0 ? start : where == 2 ? end : (start + end) / 2.0});
	}
	std::ranges::stable_sort(placed, {}, &Placed::at);
	return placed;
}

/// @brief distributeLayers: spaces three or more pixel layers evenly, as one step: the boxes around their pixels keep
/// the outermost two where they are, and the others' edges (or middles) come at equal steps between them.
/// @param image The image.
/// @param with ids (the layers, as ids), edge ("left", "center", "right", "top", "middle" or "bottom").
/// @throws DocumentError If the edge is unknown, fewer than three layers are given, or one can't be moved.
void distributeLayers(ImageDocument& image, const json& with, Window* /*window*/) {
	settle(image);
	imaging::Document& document = image.canvas->document();
	const std::string edge = textOf(with, "edge", "left");
	constexpr std::array<std::string_view, 6> edges{"left", "center", "right", "top", "middle", "bottom"};
	// An index, not an iterator: an array's is a pointer with some standard libraries (libstdc++) and not with others
	// (MSVC's, libc++'s hardened one), so no one declaration of it builds and passes clang-tidy everywhere
	const auto index = static_cast<std::size_t>(std::ranges::distance(edges.begin(), std::ranges::find(edges, edge)));
	if(index == edges.size()) throw DocumentError("Unknown edge " + edge);
	const std::size_t axis = index < 3 ? 0 : 1;
	const json ids = with.contains("ids") && with.at("ids").is_array() ? with.at("ids") : json::array();
	const std::vector<Placed> placed = placedLayers(image, ids, axis, index % 3);
	if(placed.size() < 3) throw DocumentError("Distribute three layers or more");
	const double first = placed.front().at, step = (placed.back().at - first) / static_cast<double>(placed.size() - 1);
	std::vector<std::pair<std::uint64_t, std::shared_ptr<imaging::Image>>> moved;
	for(std::size_t i = 1; i + 1 < placed.size(); ++i) {
		const double move = std::round(first + step * static_cast<double>(i) - placed[i].at);
		if(move == 0.0) continue;
		const imaging::Image& old = *document.image(placed[i].pixels);
		const Mapping mapping =
		    axis == 0 ? Mapping{1.0, 0.0, -move, 0.0, 1.0, 0.0} : Mapping{1.0, 0.0, 0.0, 0.0, 1.0, -move};
		moved.emplace_back(placed[i].pixels,
		                   remapped(old, old.width(), old.height(), old.format(), {mapping}, image.limits));
	}
	if(moved.empty()) return;
	document.changeStructure("Distribute Layers", [&](imaging::Structure& changed) {
		for(const auto& [pixels, made] : moved) changed.images[pixels] = made;
	});
}

} // namespace

void transformSelectionTo(ImageDocument& image, const std::array<float, 4>& from, const std::array<float, 4>& to,
                          float angle) {
	const float width = from[2] - from[0], height = from[3] - from[1];
	if(width < 1.0f || height < 1.0f || to[2] - to[0] < 1.0f || to[3] - to[1] < 1.0f) return;
	if(from == to && angle == 0.0f) return;
	transformSelection(image,
	                   json{{"x", (to[0] + to[2] - from[0] - from[2]) / 2.0f},
	                        {"y", (to[1] + to[3] - from[1] - from[3]) / 2.0f},
	                        {"scaleX", (to[2] - to[0]) / width * 100.0f},
	                        {"scaleY", (to[3] - to[1]) / height * 100.0f},
	                        {"angle", angle}},
	                   nullptr);
}

std::optional<std::array<float, 4>> activeLayerBox(const ImageDocument& image) {
	const imaging::Document& document = image.canvas->document();
	const imaging::Layer* layer = document.activeLayer();
	if(layer == nullptr || layer->kind != imaging::LayerKind::pixel) return std::nullopt;
	if(image.layerBoxRevision != document.revision() || image.layerBoxLayer != layer->id) {
		image.layerBoxRevision = document.revision();
		image.layerBoxLayer = layer->id;
		image.layerBoxCache.reset();
		if(const auto box = contentBox(*document.image(layer->pixels)))
			image.layerBoxCache = std::array<float, 4>{static_cast<float>((*box)[0]), static_cast<float>((*box)[1]),
			                                           static_cast<float>((*box)[2]), static_cast<float>((*box)[3])};
	}
	return image.layerBoxCache;
}

void transformLayerTo(ImageDocument& image, const std::array<float, 4>& from, const std::array<float, 4>& to,
                      float angle) {
	const float width = from[2] - from[0], height = from[3] - from[1];
	if(width < 1.0f || height < 1.0f || to[2] - to[0] < 1.0f || to[3] - to[1] < 1.0f) return;
	if(from == to && angle == 0.0f) return;
	settle(image);
	transform(image,
	          json{{"x", std::lround((to[0] + to[2] - from[0] - from[2]) / 2.0f)},
	               {"y", std::lround((to[1] + to[3] - from[1] - from[3]) / 2.0f)},
	               {"scaleX", (to[2] - to[0]) / width * 100.0f},
	               {"scaleY", (to[3] - to[1]) / height * 100.0f},
	               {"angle", angle}},
	          "Free Transform");
}

imaging::Point boxRotationHandle(const std::array<float, 4>& box, float reach) noexcept {
	return {(box[0] + box[2]) / 2.0f, box[1] - reach * 4.0f};
}

int boxHandleAt(const std::array<float, 4>& box, imaging::Point at, float reach) noexcept {
	if(const imaging::Point turn = boxRotationHandle(box, reach);
	   std::abs(turn.x - at.x) <= reach && std::abs(turn.y - at.y) <= reach)
		return 9;
	const float middleX = (box[0] + box[2]) / 2.0f, middleY = (box[1] + box[3]) / 2.0f;
	const std::array<imaging::Point, 8> handles{{{box[0], box[1]},
	                                             {middleX, box[1]},
	                                             {box[2], box[1]},
	                                             {box[2], middleY},
	                                             {box[2], box[3]},
	                                             {middleX, box[3]},
	                                             {box[0], box[3]},
	                                             {box[0], middleY}}};
	for(std::size_t index = 0; index < handles.size(); ++index)
		if(std::abs(handles[index].x - at.x) <= reach && std::abs(handles[index].y - at.y) <= reach)
			return static_cast<int>(index);
	return at.x >= box[0] && at.x <= box[2] && at.y >= box[1] && at.y <= box[3] ? 8 : -1;
}

std::array<float, 4> draggedBox(std::array<float, 4> box, int handle, float dx, float dy) noexcept {
	if(handle == 9) return box; // the rotation handle turns it instead
	if(handle == 8) return {box[0] + dx, box[1] + dy, box[2] + dx, box[3] + dy};
	const bool left = handle == 0 || handle == 6 || handle == 7, right = handle >= 2 && handle <= 4;
	const bool top = handle <= 2, bottom = handle >= 4 && handle <= 6;
	if(left) box[0] = std::min(box[0] + dx, box[2] - 1.0f);
	if(right) box[2] = std::max(box[2] + dx, box[0] + 1.0f);
	if(top) box[1] = std::min(box[1] + dy, box[3] - 1.0f);
	if(bottom) box[3] = std::max(box[3] + dy, box[1] + 1.0f);
	return box;
}

std::vector<ImageOperation> transformOperations() {
	std::vector<ImageOperation> operations{
	    {"canvasSize",
		 {"width", "height", "anchor"},
		 "Makes the canvas larger or smaller around the image, and forgets the history.",
		 canvasSize},
	    {"imageSize", {"width", "height"}, "Resamples the image to a size, and forgets the history.", imageSize},
	    {"rotateCanvas",
		 {"angle"},
		 "Turns the image clockwise by 90, 180 or 270 degrees (a quarter turn forgets the history).",
		 rotateCanvas},
	    {"flipCanvas", {"direction"}, "Mirrors the image horizontally or vertically.", flipCanvas},
	    {"convertFormat",
		 {"format"},
		 "Converts the image to 8 bits a channel (rgba8) or 16-bit floats (rgba16f), and forgets the history.",
		 convertFormat},
	    {"transformLayer",
		 {"id", "x", "y", "scaleX", "scaleY", "angle"},
		 "Moves, scales, flips and turns a pixel layer about its centre.",
		 transformLayer},
	    {"transformSelection",
		 {"x", "y", "scaleX", "scaleY", "angle"},
		 "Moves, scales, flips and turns the selection about the centre of its bounds.",
		 transformSelection},
	    {"alignLayer",
		 {"id", "edge"},
		 "Lines a pixel layer up with an edge or the middle of the selection, or of the image.",
		 alignLayer},
	    {"distributeLayers",
		 {"ids", "edge"},
		 "Spaces three or more pixel layers evenly between the outermost two, by their edges or middles.",
		 distributeLayers},
	};
	std::ranges::move(mergeOperations(), std::back_inserter(operations));
	std::ranges::move(clipboardOperations(), std::back_inserter(operations));
	return operations;
}

} // namespace affresco::format::editing
