/// @file
/// Window::setLayerMarks(): the marks of the person's view of an app's layers, the corner mark's words, the overlaps'
/// hatched outlines and the strip's line, drawn by the window above the app and below the Toolbox's strip.

#include "LayerMarks.hpp"
#include "Toolboxing.hpp"

#include "affresco/render/Gradient.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace affresco {

namespace {

constexpr float cornerInset = 6.0f;           ///< The corner mark's distance from the window's bottom.
constexpr float toolboxReach = 24.0f;         ///< How far the Toolbox's corner mark reaches in from the right.
constexpr std::size_t maxOutlines = 64u;      ///< The most overlaps outlined; past them, none.
constexpr float lineGap = 6.0f;               ///< The strip's line's distance above the strip.
constexpr float outlineWidth = 1.0f;          ///< How thick an outline is.
constexpr std::size_t hatchStripes = 8u;      ///< How many stripes cross an outline's inside.
constexpr float hatchAlpha = 0.18f;           ///< How strong a stripe is.
constexpr Color ink = Color::hex(0x111827);   ///< The corner mark's colour, the Toolbox hint's.
constexpr Color amber = Color::hex(0xd97706); ///< The outlines' colour: two layers changed this part.

/// The hatch inside every outline: diagonal stripes of amber, hard-edged, shared by all of them.
/// @return It.
std::shared_ptr<const Gradient> hatch() {
	static const std::shared_ptr<const Gradient> shared = [] {
		auto gradient = std::make_shared<Gradient>();
		gradient->angle = 45.0;
		const Color stripe = amber.withAlpha(hatchAlpha), clear = amber.withAlpha(0.0f);
		for(std::size_t index = 0; index < hatchStripes; ++index) {
			const double from = static_cast<double>(index) / static_cast<double>(hatchStripes);
			const double half = from + 0.5 / static_cast<double>(hatchStripes);
			const double to = static_cast<double>(index + 1u) / static_cast<double>(hatchStripes);
			gradient->stops.push_back(GradientStop{from, stripe});
			gradient->stops.push_back(GradientStop{half, stripe});
			gradient->stops.push_back(GradientStop{half, clear});
			gradient->stops.push_back(GradientStop{to, clear});
		}
		normalizeGradient(*gradient);
		return gradient;
	}();
	return shared;
}

} // namespace

void Window::setLayerMarks(const LayerMarks& marks) {
	damageAll_ = true; // what the marks covered is drawn again, with them or without
	requestLayout();
	if(marks.corner.empty() && marks.overlaps.empty() && marks.toolbox.empty()) { // nothing to mark: nothing kept
		layerMarks_.reset();
		return;
	}
	if(!layerMarks_) layerMarks_ = std::make_unique<LayerMarking>();
	LayerMarking& marking = *layerMarks_;
	marking.marks = marks;
	if(marks.corner.empty()) {
		marking.corner.reset();
		marking.cornerArea = {};
		marking.pressed = false;
	} else {
		if(!marking.corner) {
			marking.corner = std::make_unique<Label>();
			marking.corner->attachTo(this);
			marking.corner->setColor(ink);
			marking.corner->setTextColor(colors::white);
			marking.corner->setCornerRadii(CornerRadii::all(4.0f));
			marking.corner->setPadding(4.0f);
			marking.corner->setFitToText(true);
			marking.corner->setAccessibleRole("button");
		}
		marking.corner->setText(marks.corner);
		marking.corner->setAccessibleLabel(marks.corner);
	}
	if(marks.toolbox.empty()) {
		marking.line.reset();
	} else {
		if(!marking.line) {
			marking.line = std::make_unique<Label>();
			marking.line->attachTo(this);
			marking.line->setColor(ink);
			marking.line->setTextColor(colors::white);
			marking.line->setCornerRadii(CornerRadii::all(4.0f));
			marking.line->setPadding(4.0f);
			marking.line->setFitToText(true);
			marking.line->setAccessibleRole("status");
		}
		marking.line->setText(marks.toolbox);
		marking.line->setAccessibleLabel(marks.toolbox);
	}
	if(marks.overlaps.empty()) {
		marking.outlines.reset();
		marking.pool.clear();
		marking.shown = 0;
	} else if(!marking.outlines) {
		marking.outlines = std::make_unique<Panel>();
		marking.outlines->attachTo(this);
		marking.outlines->setColor(colors::transparent);
	}
}

Panel* Window::layerMark() const noexcept { return layerMarks_ ? layerMarks_->corner.get() : nullptr; }

std::size_t Window::layerOutlines() const noexcept { return layerMarks_ ? layerMarks_->shown : 0u; }

void Window::layoutLayerMarks() {
	if(!layerMarks_) return;
	LayerMarking& marking = *layerMarks_;
	marking.cornerArea = {};
	if(!pickLayerVisible_) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	const Vec2 size{width, height};
	if(marking.outlines) {
		Panel& box = *marking.outlines;
		const std::vector<Rect>& rects = marking.marks.overlaps;
		marking.shown = std::min(rects.size(), maxOutlines);
		while(marking.pool.size() < marking.shown) {
			Panel& outline = box.add<Panel>();
			outline.setColor(colors::transparent);
			outline.setGradient(hatch());
			outline.setBorder(outlineWidth, amber);
			marking.pool.push_back(&outline);
		}
		for(std::size_t index = 0; index < marking.pool.size(); ++index) {
			Panel& outline = *marking.pool[index];
			outline.setVisible(index < marking.shown);
			if(index >= marking.shown) continue;
			const Rect& rect = rects[index];
			outline.setPosition(px(rect.left), px(rect.top));
			outline.setSize(px(std::max(rect.right - rect.left, 0.0f)), px(std::max(rect.bottom - rect.top, 0.0f)));
		}
		box.setSize(px(width), px(height));
		box.layout(area, area, size, true);
		drawn_.push_back(&box);
	}
	if(marking.line && toolbox_ && toolbox_->strip) { // above the strip, while it is open
		Label& line = *marking.line;
		const Rect strip = toolbox_->strip->place(size); // where layoutToolbox() puts it next
		const Vec2 lineSize{std::ceil(line.measuredWidth(width)), std::ceil(line.measuredHeight(height))};
		const float left = std::round(std::max((width - lineSize.x) / 2.0f, 0.0f));
		const float top = std::max(strip.top - lineGap - lineSize.y, 0.0f);
		line.layout(Rect{left, top, left + lineSize.x, top + lineSize.y}, area, size, true);
		drawn_.push_back(&line);
	}
	if(!marking.corner) return;
	Label& corner = *marking.corner;
	const Vec2 cornerSize{std::ceil(corner.measuredWidth(width)), std::ceil(corner.measuredHeight(height))};
	const float right = std::max(width - toolboxReach, 0.0f); // beside the Toolbox's mark, never under it
	const float left = std::max(right - cornerSize.x, 0.0f);
	const float top = std::max(height - cornerInset - cornerSize.y, 0.0f);
	marking.cornerArea = Rect{left, top, left + cornerSize.x, top + cornerSize.y};
	corner.layout(marking.cornerArea, area, size, true);
	drawn_.push_back(&corner);
}

bool Window::overLayerMarks(Vec2 point) const noexcept {
	return layerMarks_ && layerMarks_->corner && layerMarks_->cornerArea.contains(point);
}

// A click acts when it ends where it began, from the person's own press: on the corner mark it says so
// (onLayerMarkPressed)
bool Window::layerMarksButton(const MouseButtonEvent& event) {
	if(!layerMarks_) return false;
	const bool over = overLayerMarks(event.position);
	if(event.button != MouseButton::Left) return over;
	if(event.action == Action::Press) {
		layerMarks_->pressed = over;
		return over;
	}
	if(event.action != Action::Release || !std::exchange(layerMarks_->pressed, false)) return false;
	if(!routingOwnPress() || !over) return true;
	onLayerMarkPressed.emit(); // last: what hears it may change the marks
	return true;
}

} // namespace affresco
