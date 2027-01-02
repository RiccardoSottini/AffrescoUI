/// @file
/// html::Builder: switches, sliders, pictures, paths, tabs, and the parts that are drawn.

#include "Builder.hpp"

#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Controls.hpp"
#include "affresco/render/ImageView.hpp"
#include "affresco/render/PathView.hpp"
#include "affresco/render/Tabs.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"

#include "Css.hpp"
#include "DrawingPainter.hpp"

#include <string>
#include <utility>

namespace affresco::html {

namespace {

/// A stroke's join in SVG.
/// @param join The join.
/// @return Its name.
std::string_view name(LineJoin join) {
	return join == LineJoin::round ? "round" : join == LineJoin::bevel ? "bevel" : "miter";
}

/// A stroke's cap in SVG.
/// @param cap The cap.
/// @return Its name.
std::string_view name(LineCap cap) {
	return cap == LineCap::round ? "round" : cap == LineCap::square ? "square" : "butt";
}

/// Gives a path's shape its stroke.
/// @param path The path.
/// @param scale How much a stroke measured in the path's own units grows.
/// @param shape The shape.
void setStroke(const PathView& path, float scale, Element& shape) {
	const StrokeStyle& style = path.strokeStyle();
	Values<Attribute>& attributes = shape.attributes;
	attributes.set(Attribute::Stroke, css::color(path.strokeColor()));
	// The window fades a stroke out over its feather on both sides: it looks half of it wider on each
	attributes.set(Attribute::StrokeWidth, css::number(style.width * scale + std::min(path.feather(), 1.0f)));
	attributes.set(Attribute::StrokeJoin, std::string(name(style.join)));
	attributes.set(Attribute::StrokeCap, std::string(name(style.cap)));
	attributes.set(Attribute::StrokeMiter, css::number(style.miterLimit));
	std::string dash;
	for(const float length : style.dash) {
		const float grown = length * scale;
		dash += (dash.empty() ? "" : " ") + css::number(grown);
	}
	if(!dash.empty()) attributes.set(Attribute::StrokeDash, std::move(dash));
}

/// A path moved and scaled, as data.
/// @param path The path.
/// @param transform How its units become window units.
/// @return SVG path data.
std::string placed(const VectorPath& path, const PathTransform& transform) {
	std::string data = path.data(); // only letters, spaces and numbers this library wrote
	std::string out;
	bool across = true;
	for(std::size_t at = 0; at < data.size();) {
		const char c = data[at];
		if((c >= 'A' && c <= 'Z') || c == ' ') {
			out += c;
			++at;
			if(c != ' ') across = true;
			continue;
		}
		const std::size_t end = std::min(data.find_first_of(" MLCZ", at), data.size());
		const double value = std::strtod(data.substr(at, end - at).c_str(), nullptr);
		out += css::number(across ? value * transform.scale.x + transform.offset.x
		                          : value * transform.scale.y + transform.offset.y);
		across = !across;
		at = end;
	}
	return out;
}

} // namespace

void Builder::fill(const Toggle& toggle, Element& element) {
	Values<Attribute>& attributes = element.attributes;
	if(element.tag == Tag::Input) {
		attributes.set(Attribute::Type, "checkbox");
		attributes.set(Attribute::Checked, toggle.isChecked() ? "true" : "false");
		if(toggle.look() == Toggle::Look::Switch) attributes.set(Attribute::Role, "switch");
	}
	attributes.set(Attribute::Part, toggle.look() == Toggle::Look::Switch ? "switch" : "checkbox");
	element.styles.set(Style::On, css::color(toggle.onColor()));
	element.styles.set(Style::Off, css::color(toggle.offColor()));
	element.styles.set(Style::Knob, css::color(toggle.knobColor()));
}

void Builder::fill(const Slider& slider, Element& element) {
	Values<Attribute>& attributes = element.attributes;
	if(element.tag == Tag::Input) {
		attributes.set(Attribute::Type, "range");
		attributes.set(Attribute::Minimum, css::number(slider.minimum()));
		attributes.set(Attribute::Maximum, css::number(slider.maximum()));
		attributes.set(Attribute::Step, slider.step() > 0.0 ? css::number(slider.step()) : "any");
		attributes.set(Attribute::Value, css::number(slider.value()));
	}
	attributes.set(Attribute::Part, "slider");
	const double span = slider.maximum() - slider.minimum();
	const double at = span > 0.0 ? (slider.value() - slider.minimum()) / span : 0.0;
	element.styles.set(Style::On, css::color(slider.fillColor()));
	element.styles.set(Style::Off, css::color(slider.trackColor()));
	element.styles.set(Style::Knob, css::color(slider.knobColor()));
	element.styles.set(Style::Mark, css::number(at * 100.0) + "%");
}

void Builder::fill(const ImageView& image, Element& element) {
	if(!image.bitmap()) return;
	const Rect& frame = image.frame();
	const Rect at = ImageView::fitted(image.fit(), frame, image.bitmap()->width(), image.bitmap()->height());
	Element picture = part(Tag::Canvas, image, Target::Kind::Other, 0);
	picture.attributes.set(Attribute::Image, this->picture(image.bitmap()));
	placeAt(picture, {at.left - frame.left, at.top - frame.top, 0.0f, 0.0f});
	picture.styles.set(Style::Width, css::px(at.width()));
	picture.styles.set(Style::Height, css::px(at.height()));
	if(image.fit() == ImageFit::cover ||
	   !image.cornerRadii().isSquare()) { // what is past the box is cut, round corners too
		element.styles.set(Style::OverflowX, "hidden");
		element.styles.set(Style::OverflowY, "hidden");
	}
	element.children.push_back(std::move(picture));
}

void Builder::fill(const PathView& path, Element& element) {
	const Rect& frame = path.frame();
	const Vec2 size{frame.width(), frame.height()};
	const PathTransform transform = path.transformFor(size);
	const std::string data = placed(path.path(), transform);
	if(data.empty()) return;
	const bool evenOdd = path.fillRule() == FillRule::evenOdd;
	const auto whole = [&](Element& child) {
		placeAt(child, {});
		child.styles.set(Style::Width, css::px(size.x));
		child.styles.set(Style::Height, css::px(size.y));
		child.attributes.set(Attribute::Hidden, "true");
	};
	if(const auto& gradient = path.fillGradient()) { // over the whole panel, seen through the path
		Element filled = part(Tag::Span, path, Target::Kind::Other, 0);
		whole(filled);
		filled.styles.set(Style::BackgroundImage, css::gradient(*gradient));
		filled.styles.set(Style::Clip, std::string("path(") + (evenOdd ? "evenodd, \"" : "\"") + data + "\")");
		element.children.push_back(std::move(filled));
	}
	Element drawing = part(Tag::Drawing, path, Target::Kind::Other, 1);
	whole(drawing);
	Element shape = part(Tag::Path, path, Target::Kind::Other, 2);
	shape.attributes.set(Attribute::PathData, data);
	const bool fills = !path.fillGradient() && path.fillColor().a > 0.0f;
	shape.attributes.set(Attribute::Fill, fills ? css::color(path.fillColor()) : "none");
	if(evenOdd) shape.attributes.set(Attribute::FillRule, "evenodd");
	const bool strokes = path.strokeColor().a > 0.0f;
	if(strokes) setStroke(path, path.viewBox() && path.fit() != ImageFit::fill ? transform.scale.x : 1.0f, shape);
	drawing.children.push_back(std::move(shape));
	if(fills || strokes) element.children.push_back(std::move(drawing));
}

void Builder::fill(const Tabs& tabs, Element& element) {
	if(!element.attributes.find(Attribute::Role)) element.attributes.set(Attribute::Role, "tablist");
	draw(tabs, element);
	// The tabs' looks are drawn; over them, a button for each, seen by none but found, read and pressed
	for(std::size_t index = 0; index < tabs.tabs().size(); ++index) {
		const Tab& tab = tabs.tabs()[index];
		const Rect at = tabs.tabRect(index);
		const Rect& frame = tabs.frame();
		if(at.right <= frame.left || at.left >= frame.right || at.width() <= 0.0f) continue; // scrolled out
		Element button = part(Tag::Button, tabs, Target::Kind::Tab, index);
		button.attributes.set(Attribute::Role, "tab");
		button.attributes.set(Attribute::Name, tab.label);
		button.attributes.set(Attribute::Selected, tab.id == tabs.active() ? "true" : "false");
		placeAt(button, {at.left - frame.left, at.top - frame.top, 0.0f, 0.0f});
		button.styles.set(Style::Width, css::px(at.width()));
		button.styles.set(Style::Height, css::px(at.height()));
		element.children.push_back(std::move(button));
	}
	element.styles.set(Style::OverflowX, "hidden");
	element.styles.set(Style::OverflowY, "hidden");
}

bool Builder::draw(const Panel& panel, Element& element) {
	DrawingPainter painter(*this, panel);
	panel.paintContent(painter);
	std::vector<Element> drawings = painter.take();
	if(painter.full()) return false;
	// What a panel paints of its own box is in the drawing: not twice
	for(const Style style : {Style::Background, Style::BackgroundImage, Style::Shadow, Style::Backdrop, Style::Radius})
		element.styles.erase(style);
	for(Element& drawing : drawings) element.children.push_back(std::move(drawing));
	return true;
}

void Builder::drawOver(const Panel& panel, Element& element) {
	constexpr std::size_t first = 500'000; // apart from the ids of what is under the children
	DrawingPainter painter(*this, panel, first);
	panel.paintContentOver(painter);
	std::vector<Element> drawings = painter.take();
	if(painter.full()) return;
	for(Element& drawing : drawings) element.children.push_back(std::move(drawing));
}

bool Builder::fillDrawn(const Panel& panel, Element& element, const PartReport& how) {
	Values<Attribute>& attributes = element.attributes;
	std::string name = accessibleName(panel);
	if(name.empty()) name = std::string(how.what);
	attributes.set(Attribute::Name, name);
	attributes.set(Attribute::Part, "island");
	attributes.set(Attribute::TabIndex, "0");
	element.styles.set(Style::OverflowX, "hidden");
	element.styles.set(Style::OverflowY, "hidden");
	const bool drawn = how.fidelity == Fidelity::Drawn && draw(panel, element);
	if(!attributes.find(Attribute::Role)) attributes.set(Attribute::Role, drawn ? "application" : "img");
	if(drawn) return true;
	Element caption = part(Tag::Span, panel, Target::Kind::Other, 0);
	caption.text = std::move(name);
	caption.attributes.set(Attribute::Part, "caption");
	caption.attributes.set(Attribute::Hidden, "true");
	element.children.push_back(std::move(caption));
	return false;
}

} // namespace affresco::html
