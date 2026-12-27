/// @file
/// html: the names of tags, attributes and CSS properties.

#include "affresco/html/Page.hpp"

#include <string_view>

namespace affresco::html {

std::string_view name(Tag tag) noexcept {
	switch(tag) {
	case Tag::Division:
		return "div";
	case Tag::Span:
		return "span";
	case Tag::Button:
		return "button";
	case Tag::Input:
		return "input";
	case Tag::TextArea:
		return "textarea";
	case Tag::Heading:
		return "h2";
	case Tag::List:
		return "ul";
	case Tag::ListItem:
		return "li";
	case Tag::Navigation:
		return "nav";
	case Tag::Main:
		return "main";
	case Tag::Table:
		return "table";
	case Tag::Row:
		return "tr";
	case Tag::HeaderCell:
		return "th";
	case Tag::Cell:
		return "td";
	case Tag::Dialog:
		return "dialog";
	case Tag::Canvas:
		return "canvas";
	case Tag::Drawing:
		return "svg";
	case Tag::Path:
		return "path";
	case Tag::Rectangle:
		return "rect";
	case Tag::Text:
		return "text";
	}
	return {};
}

namespace {

/// The name of an attribute of a drawing.
/// @param attribute Which.
/// @return It, or nothing for one name() has.
std::string_view drawingName(Attribute attribute) noexcept {
	switch(attribute) {
	case Attribute::PathData:
		return "d";
	case Attribute::X:
		return "x";
	case Attribute::Y:
		return "y";
	case Attribute::Width:
		return "width";
	case Attribute::Height:
		return "height";
	case Attribute::RadiusX:
		return "rx";
	case Attribute::Fill:
		return "fill";
	case Attribute::FillRule:
		return "fill-rule";
	case Attribute::Stroke:
		return "stroke";
	case Attribute::StrokeWidth:
		return "stroke-width";
	case Attribute::StrokeJoin:
		return "stroke-linejoin";
	case Attribute::StrokeCap:
		return "stroke-linecap";
	case Attribute::StrokeDash:
		return "stroke-dasharray";
	case Attribute::StrokeMiter:
		return "stroke-miterlimit";
	case Attribute::Transform:
		return "transform";
	default:
		return {};
	}
}

} // namespace

std::string_view name(Attribute attribute) noexcept {
	switch(attribute) {
	case Attribute::Role:
		return "role";
	case Attribute::Type:
		return "type";
	case Attribute::Name:
		return "aria-label";
	case Attribute::Description:
		return "aria-description";
	case Attribute::Title:
		return "title";
	case Attribute::Placeholder:
		return "placeholder";
	case Attribute::Value:
		return "value";
	case Attribute::Checked:
		return "checked";
	case Attribute::Minimum:
		return "min";
	case Attribute::Maximum:
		return "max";
	case Attribute::Step:
		return "step";
	case Attribute::MaximumLength:
		return "maxlength";
	case Attribute::ReadOnly:
		return "readonly";
	case Attribute::InputMode:
		return "inputmode";
	case Attribute::SpellCheck:
		return "spellcheck";
	case Attribute::Direction:
		return "dir";
	case Attribute::TabIndex:
		return "tabindex";
	case Attribute::Hidden:
		return "aria-hidden";
	case Attribute::Expanded:
		return "aria-expanded";
	case Attribute::Selected:
		return "aria-selected";
	case Attribute::Pressed:
		return "aria-pressed";
	case Attribute::Disabled:
		return "aria-disabled";
	case Attribute::Live:
		return "aria-live";
	case Attribute::Level:
		return "aria-level";
	case Attribute::Sort:
		return "aria-sort";
	case Attribute::Multiselectable:
		return "aria-multiselectable";
	case Attribute::Position:
		return "aria-posinset";
	case Attribute::SetSize:
		return "aria-setsize";
	case Attribute::Open:
		return "open";
	case Attribute::Address:
		return "href";
	case Attribute::Image:
		return "data-image";
	case Attribute::ScrollLeft:
		return "data-scroll-left";
	case Attribute::ScrollTop:
		return "data-scroll-top";
	case Attribute::Link:
		return "data-link";
	case Attribute::Part:
		return "data-part";
	default:
		return drawingName(attribute);
	}
}

namespace {

/// The name of a style of a text, or of a control.
/// @param style Which.
/// @return It, or nothing for one name() has.
std::string_view textName(Style style) noexcept {
	switch(style) {
	case Style::Color:
		return "color";
	case Style::Font:
		return "font-family";
	case Style::FontSize:
		return "font-size";
	case Style::Stroke:
		return "-webkit-text-stroke-width";
	case Style::FontWeight:
		return "font-weight";
	case Style::FontStyle:
		return "font-style";
	case Style::LineHeight:
		return "line-height";
	case Style::LetterSpacing:
		return "letter-spacing";
	case Style::TextAlign:
		return "text-align";
	case Style::TextShadow:
		return "text-shadow";
	case Style::Decoration:
		return "text-decoration-line";
	case Style::WhiteSpace:
		return "white-space";
	case Style::Cursor:
		return "cursor";
	case Style::Clip:
		return "clip-path";
	case Style::UserSelect:
		return "user-select";
	case Style::On:
		return "--on";
	case Style::Off:
		return "--off";
	case Style::Knob:
		return "--knob";
	case Style::Mark:
		return "--mark";
	default:
		return {};
	}
}

} // namespace

std::string_view name(Style style) noexcept {
	switch(style) {
	case Style::Position:
		return "position";
	case Style::Left:
		return "left";
	case Style::Top:
		return "top";
	case Style::Width:
		return "width";
	case Style::Height:
		return "height";
	case Style::MinimumWidth:
		return "min-width";
	case Style::MinimumHeight:
		return "min-height";
	case Style::Display:
		return "display";
	case Style::Direction:
		return "flex-direction";
	case Style::MarginLeft:
		return "margin-left";
	case Style::MarginTop:
		return "margin-top";
	case Style::MarginRight:
		return "margin-right";
	case Style::PaddingLeft:
		return "padding-left";
	case Style::PaddingTop:
		return "padding-top";
	case Style::PaddingRight:
		return "padding-right";
	case Style::PaddingBottom:
		return "padding-bottom";
	case Style::OverflowX:
		return "overflow-x";
	case Style::OverflowY:
		return "overflow-y";
	case Style::Background:
		return "background-color";
	case Style::BackgroundImage:
		return "background-image";
	case Style::Radius:
		return "border-radius";
	case Style::Shadow:
		return "box-shadow";
	case Style::Backdrop:
		return "backdrop-filter";
	case Style::Opacity:
		return "opacity";
	case Style::Transform:
		return "transform";
	default:
		return textName(style);
	}
}

} // namespace affresco::html
