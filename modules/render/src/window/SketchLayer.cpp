/// @file
/// detail::SketchLayer: what Window::sketch() draws (the ink, the tidy shapes, the previews of where marks land, the
/// hint and Done), placed from the points, marks and rectangles the mode gives it.

#include "Sketching.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace affresco::detail {

namespace {

constexpr float inkWidth = 3.0f;             ///< How thick the ink is.
constexpr float fadedAlpha = 0.3f;           ///< How strong the ink under a tidy shape is.
constexpr float shapeWidth = 2.0f;           ///< How thick a tidy shape is.
constexpr float dashLength = 6.0f;           ///< A region's dash, and its gap.
constexpr float outlineWidth = 2.0f;         ///< How thick a preview's outline is, as the pick's.
constexpr float tintAlpha = 0.12f;           ///< How strong the tint over a preview's container is.
constexpr float captionGap = 4.0f;           ///< The room between a preview's frame and its caption.
constexpr float captionWidth = 360.0f;       ///< The widest a caption is before it wraps, as the pick's.
constexpr float hintWidth = 480.0f;          ///< The widest the hint is before it wraps, as the pick's.
constexpr float doneGap = 8.0f;              ///< The room between the hint and Done.
constexpr float sideMargin = 16.0f;          ///< The room the hint and Done leave at the window's sides.
constexpr Color dark = Color::hex(0x111827); ///< The hint's background and Done's text: the pick's hint's colour.

/// Whether a rectangle has no area: a preview's "none".
/// @param rect The rectangle.
/// @return true if it is empty.
bool isEmpty(const Rect& rect) noexcept { return rect.width() <= 0.0f || rect.height() <= 0.0f; }

/// Puts a panel over a rectangle, or hides it when the rectangle is empty.
/// @param panel The panel.
/// @param rect Where, in window units.
void coverOrHide(Panel& panel, const Rect& rect) {
	panel.setVisible(!isEmpty(rect));
	if(isEmpty(rect)) return;
	panel.setPosition(px(rect.left), px(rect.top));
	panel.setSize(px(rect.width()), px(rect.height()));
}

/// A stroke's points as a path: a line through them.
/// @param points The points.
/// @param path Gets them, as one more subpath.
void addLine(std::span<const Vec2> points, VectorPath& path) {
	if(points.empty()) return;
	path.moveTo(points.front());
	if(points.size() == 1U) path.lineTo(points.front()); // a dot: its round caps draw it
	for(std::size_t index = 1; index < points.size(); ++index) path.lineTo(points[index]);
}

/// Makes one of the layer's labels: a colour behind its text, sized to it, wrapping.
/// @param layer The layer.
/// @param background Its background.
/// @param text Its text's colour.
/// @return It, hidden.
Label& note(Panel& layer, Color background, Color text) {
	auto& made = layer.add<Label>();
	made.setColor(background);
	made.setTextColor(text);
	made.setPadding(6.0f);
	made.setCornerRadii(CornerRadii::all(4.0f));
	made.setWrap(true);
	made.setVisible(false);
	return made;
}

/// Makes a path of the layer: the ink's stroke, round, no fill, hidden.
/// @param box Where it goes.
/// @param color Its colour.
/// @return It.
PathView& inkPathView(Panel& box, Color color) {
	auto& made = box.add<PathView>();
	made.setStrokeColor(color);
	StrokeStyle style;
	style.width = inkWidth;
	style.join = LineJoin::round;
	style.cap = LineCap::round;
	made.setStrokeStyle(std::move(style));
	made.setVisible(false);
	return made;
}

/// Makes a box of the layer: transparent, holding parts drawn in the order made.
/// @param layer The layer.
/// @return It.
Panel& box(Panel& layer) {
	auto& made = layer.add<Panel>();
	made.setColor(colors::transparent);
	return made;
}

/// Grows a pool of a layer's parts to a size.
/// @tparam Part The parts' type.
/// @tparam Make What makes one: a callable returning a Part&.
/// @param pool The pool.
/// @param size How many it needs.
/// @param make Makes one more.
template <typename Part, typename Make> void growPool(std::vector<Part*>& pool, std::size_t size, Make make) {
	while(pool.size() < size) pool.push_back(&make());
}

} // namespace

SketchLayer::SketchLayer(Color color)
    : color_(color), inkBox_(&box(*this)), previewBox_(&box(*this)), kept_(&inkPathView(*inkBox_, color)),
      faded_(&inkPathView(*inkBox_, color.withAlpha(color.a * fadedAlpha))), hint_(&note(*this, dark, colors::white)),
      done_(&note(*this, color, dark)) {
	setColor(colors::transparent);
	hint_->setPadding(10.0f);
	done_->setPadding(10.0f);
	done_->setText("Done");
	done_->setFitToText(true);
	done_->setAccessibleRole("button");
}

void SketchLayer::drawStroke(std::span<const Vec2> points) {
	// Path k holds the points from k * (pointsPerPath - 1), sharing its first with the one before it
	constexpr std::size_t step = pointsPerPath - 1U;
	const std::size_t paths = points.size() <= 1U ? points.size() : (points.size() - 2U) / step + 1U;
	if(paths == 0U) liveBuilt_ = 0;
	growPool(live_, paths, [this] -> PathView& { return inkPathView(*inkBox_, color_); });
	for(std::size_t index = std::min(liveBuilt_, paths); index < paths; ++index) {
		const std::size_t first = index * step;
		const std::size_t count = std::min(pointsPerPath, points.size() - first);
		VectorPath path;
		addLine(points.subspan(first, count), path);
		live_[index]->setPath(std::move(path));
		live_[index]->setVisible(true);
		if(count == pointsPerPath) liveBuilt_ = index + 1U; // whole: no later point changes it
	}
	for(std::size_t index = paths; index < live_.size(); ++index) live_[index]->setVisible(false);
}

void SketchLayer::drawMarks(std::span<const Stroke> strokes, std::span<const Mark> marks) {
	std::vector<bool> tidied(strokes.size(), false);
	shapesShown_ = 0;
	for(const Mark& mark : marks) {
		VectorPath shape = tidy(mark);
		if(shape.empty()) continue;
		for(const std::size_t stroke : mark.strokes)
			if(stroke < tidied.size()) tidied[stroke] = true;
		growPool(shapes_, shapesShown_ + 1U, [this] -> PathView& { return inkPathView(*inkBox_, color_); });
		PathView& view = *shapes_[shapesShown_++];
		StrokeStyle style = view.strokeStyle();
		style.width = shapeWidth;
		const bool region = mark.shape == MarkShape::Box || mark.shape == MarkShape::Ellipse;
		style.dash = region ? std::vector<float>{dashLength, dashLength} : std::vector<float>{};
		view.setStrokeStyle(std::move(style));
		view.setPath(std::move(shape));
		view.setVisible(true);
	}
	for(std::size_t index = shapesShown_; index < shapes_.size(); ++index) shapes_[index]->setVisible(false);
	VectorPath kept, faded;
	for(std::size_t index = 0; index < strokes.size(); ++index)
		addLine(strokes[index].points, tidied[index] ? faded : kept);
	kept_->setVisible(!kept.empty());
	faded_->setVisible(!faded.empty());
	kept_->setPath(std::move(kept));
	faded_->setPath(std::move(faded));
}

void SketchLayer::place(std::span<const PlacePreview> previews, const std::string& hint, float top, Vec2 window) {
	const Length across = px(window.x), down = px(window.y);
	for(Panel* whole : {static_cast<Panel*>(this), inkBox_, previewBox_}) whole->setSize(across, down);
	for(const auto& path : inkBox_->children()) path->setSize(across, down); // the ink is in window units
	placePreviews(previews, window);
	placeHint(hint, top, window);
}

void SketchLayer::placePreviews(std::span<const PlacePreview> previews, Vec2 window) {
	previewsShown_ = std::min(previews.size(), maxSketchMarks + 1U);
	growPool(outlines_, previewsShown_, [this] -> Panel& {
		auto& outline = previewBox_->add<Panel>();
		outline.setColor(color_.withAlpha(tintAlpha));
		outline.setBorder(outlineWidth, color_);
		return outline;
	});
	growPool(lines_, previewsShown_, [this] -> Panel& { // Sculpt's drop line: a bar of the colour
		auto& line = previewBox_->add<Panel>();
		line.setColor(color_);
		return line;
	});
	growPool(captions_, previewsShown_, [this] -> Label& {
		Label& caption = note(*previewBox_, color_, dark);
		caption.setFitToText(true, captionWidth);
		AccessibleState live;
		live.live = LiveRegion::Polite; // read when it changes, the focus staying where it is
		caption.setAccessibleState(live);
		return caption;
	});
	for(std::size_t index = 0; index < outlines_.size(); ++index) {
		const bool shown = index < previewsShown_;
		const PlacePreview none;
		const PlacePreview& preview = shown ? previews[index] : none;
		coverOrHide(*outlines_[index], preview.outline);
		coverOrHide(*lines_[index], preview.line);
		captions_[index]->setVisible(shown && !preview.caption.empty());
		if(!shown || preview.caption.empty()) continue;
		captions_[index]->setText(preview.caption);
		placeCaption(*captions_[index], isEmpty(preview.outline) ? preview.line : preview.outline, window);
	}
}

void SketchLayer::placeCaption(Label& caption, const Rect& target, Vec2 window) {
	const Vec2 size{caption.measuredWidth(window.x), caption.measuredHeight(window.y)};
	float top = target.top - captionGap - size.y;
	if(top < 0.0f) top = target.bottom + captionGap; // no room above it
	top = std::clamp(top, 0.0f, std::max(window.y - size.y, 0.0f));
	const float left = std::clamp(target.left, 0.0f, std::max(window.x - size.x, 0.0f));
	caption.setPosition(px(std::round(left)), px(std::round(top)));
}

void SketchLayer::placeHint(const std::string& hint, float top, Vec2 window) {
	done_->setVisible(true);
	const float doneWidth = done_->measuredWidth(window.x);
	hint_->setVisible(!hint.empty());
	float hintSize = 0.0f;
	if(!hint.empty()) {
		hint_->setText(hint);
		const float room = window.x - doneWidth - doneGap - 2.0f * sideMargin;
		hint_->setFitToText(true, std::clamp(room, doneWidth, hintWidth));
		hintSize = hint_->measuredWidth(window.x) + doneGap;
	}
	const float left = std::round(std::max((window.x - hintSize - doneWidth) / 2.0f, 0.0f));
	hint_->setPosition(px(left), px(top));
	done_->setPosition(px(left + hintSize), px(top));
}

const Rect& SketchLayer::doneArea() const noexcept { return done_->frame(); }

} // namespace affresco::detail
