/// @file
/// Window::setWiring() (Window.hpp, "The Toolbox"): the Toolbox's Wire. With Tool::Wire, a line drawn from one part
/// to another offers what the wire can do, in a choice (Choose.cpp); with Sculpt or Wire, the wires there are shown as
/// thin lines above the app. Lines are axis-aligned segments (a horizontal then a vertical one), so they need no
/// drawing of their own and stay sharp at every scale.

#include "WiresLayer.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco {

namespace {

constexpr float lineWidth = 2.0f;                  ///< How thick a wire is.
constexpr float endSize = 6.0f;                    ///< The dot at each end of a wire.
constexpr Color wireColor = Color::hex(0x3b82f6);  ///< A wire's colour, as a pick's outline.
constexpr Color drawnColor = Color::hex(0x2563eb); ///< The line being drawn: a shade stronger.
constexpr float wireAlpha = 0.85f;                 ///< How strong a wire there is; the line drawn is opaque.

/// One rectangle of a line, with its colour.
struct Segment {
	Rect box{};       ///< Where, in window coordinates.
	Color color{};    ///< Its colour.
	bool end = false; ///< An end's dot: rounded.
};

/// The middle of a rectangle.
/// @param box The rectangle.
/// @return Its centre.
Vec2 centreOf(const Rect& box) noexcept { return {(box.left + box.right) / 2.0f, (box.top + box.bottom) / 2.0f}; }

/// The point of a rectangle nearest to another.
/// @param box The rectangle.
/// @param point The other point.
/// @return The point inside or on @p box nearest to @p point.
Vec2 nearest(const Rect& box, Vec2 point) noexcept {
	return {std::clamp(point.x, box.left, std::max(box.left, box.right)),
	        std::clamp(point.y, box.top, std::max(box.top, box.bottom))};
}

/// Adds the segments of a line from one point to another: across at the start's height, then down or up to the end,
/// with a dot at each end.
/// @param start Where it starts.
/// @param end Where it ends.
/// @param color Its colour.
/// @param segments Where they go.
void addLine(Vec2 start, Vec2 end, Color color, std::vector<Segment>& segments) {
	const float half = lineWidth / 2.0f;
	segments.push_back(
	    {{std::min(start.x, end.x) - half, start.y - half, std::max(start.x, end.x) + half, start.y + half}, color});
	segments.push_back(
	    {{end.x - half, std::min(start.y, end.y) - half, end.x + half, std::max(start.y, end.y) + half}, color});
	for(const Vec2 at : std::array{start, end})
		segments.push_back(
		    {{at.x - endSize / 2.0f, at.y - endSize / 2.0f, at.x + endSize / 2.0f, at.y + endSize / 2.0f},
			 color,
			 true});
}

/// The segments of a wire from one part to another: from the point of the first nearest the second's centre to the
/// point of the second nearest that.
/// @param from The first part's area.
/// @param to The second part's area.
/// @param segments Where they go.
void addWire(const Rect& from, const Rect& to, std::vector<Segment>& segments) {
	const Vec2 start = nearest(from, centreOf(to));
	addLine(start, nearest(to, start), wireColor.withAlpha(wireAlpha), segments);
}

/// The segments of every wire shown: each wire between two shown parts, then the line being drawn, if any.
/// @param handlers What tells the wires there are.
/// @param from Where the line being drawn starts; nullptr for none.
/// @param end Where it ends.
/// @return The segments.
std::vector<Segment> segmentsOf(const WireHandlers& handlers, const Panel* from, Vec2 end) {
	std::vector<Segment> segments;
	if(handlers.wires)
		for(const WireEnds& wire : handlers.wires())
			if(wire.from && wire.to && wire.from->isShown() && wire.to->isShown())
				addWire(wire.from->bounds(), wire.to->bounds(), segments);
	if(from) addLine(centreOf(from->bounds()), end, drawnColor, segments);
	return segments;
}

/// Places one segment's panel.
/// @param panel The panel.
/// @param segment Where and how it is drawn.
void place(Panel& panel, const Segment& segment) {
	panel.setColor(segment.color);
	panel.setCornerRadii(CornerRadii::all(segment.end ? endSize / 2.0f : 0.0f));
	panel.setPosition(px(segment.box.left), px(segment.box.top));
	panel.setSize(px(segment.box.right - segment.box.left), px(segment.box.bottom - segment.box.top));
}

} // namespace

void Window::setWiring(WireHandlers handlers) {
	if(!wiring_) wiring_ = std::make_unique<Wiring>();
	wiring_->handlers = std::move(handlers);
	requestLayout();
}

Panel* Window::wiresLayer() const noexcept { return wiring_ && wiring_->shown ? wiring_->layer.get() : nullptr; }

void Window::layoutWires() {
	if(!wiring_) return;
	Wiring& wiring = *wiring_;
	if(tool_ != Tool::Wire) wiring.from = nullptr; // another tool drops a line being drawn
	const bool showing = pickLayerVisible_ && (tool_ == Tool::Sculpt || tool_ == Tool::Wire);
	const std::vector<Segment> segments =
	    showing ? segmentsOf(wiring.handlers, wiring.from, wiring.end) : std::vector<Segment>{};
	wiring.shown = !segments.empty();
	if(!wiring.shown) return;
	if(!wiring.layer) {
		wiring.layer = std::make_unique<Panel>();
		wiring.layer->attachTo(this);
		wiring.layer->setColor(colors::transparent);
	}
	while(wiring.segments.size() < segments.size()) wiring.segments.push_back(&wiring.layer->add<Panel>());
	for(std::size_t i = 0; i < wiring.segments.size(); ++i) {
		wiring.segments[i]->setVisible(i < segments.size());
		if(i < segments.size()) place(*wiring.segments[i], segments[i]);
	}
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	wiring.layer->layout(area, area, Vec2{width, height}, true);
	drawn_.push_back(wiring.layer.get());
}

bool Window::wireButton(const MouseButtonEvent& event, Panel* hit) {
	if(tool_ != Tool::Wire) return false;
	if(!wiring_) wiring_ = std::make_unique<Wiring>(); // nothing offered, but the line is drawn
	if(event.button != MouseButton::Left) return true;
	Wiring& wiring = *wiring_;
	if(event.action == Action::Press) {
		wiring.from = hit != &root_ ? hit : nullptr; // the window's own background is no part
		wiring.end = event.position;
		requestLayout();
		return true;
	}
	const Panel* from = std::exchange(wiring.from, nullptr);
	requestLayout();
	if(!from || !hit || hit == &root_ || hit == from || !wiring.handlers.offers) return true;
	WireMenu menu = wiring.handlers.offers(*from, *hit);
	if(menu.options.options.empty()) return true;
	menu.options.area = hit->bounds();
	choose(std::move(menu.options), [chosen = std::move(menu.chosen)](const ChooseResult& result) {
		if(!result.closed && chosen) chosen(result.option);
	});
	return true;
}

bool Window::wireMove(Vec2 position) {
	if(tool_ != Tool::Wire) return false;
	if(wiring_ && wiring_->from) {
		wiring_->end = position;
		requestLayout();
	}
	return true;
}

bool Window::wireKey(const KeyEvent& event) {
	if(tool_ != Tool::Wire) return false;
	if(wiring_ && wiring_->from && event.key == Key::Escape && event.action == Action::Press) {
		wiring_->from = nullptr;
		requestLayout();
	}
	return true;
}

} // namespace affresco
