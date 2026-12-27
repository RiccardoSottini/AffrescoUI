/// @file
/// html: the names of tags, attributes and CSS properties.

#include "affresco/html/Page.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace affresco::html {

namespace {

/// Names by the number of what they name. It doesn't compile when one is missing, or is there twice.
/// @tparam Kind The enumeration.
/// @tparam Count How many it has.
/// @param pairs Each value with its name, in any order.
/// @return The names, in the enumeration's order.
template <typename Kind, std::size_t Count>
consteval std::array<std::string_view, Count>
indexed(const std::array<std::pair<Kind, std::string_view>, Count>& pairs) {
	std::array<std::string_view, Count> names{};
	for(const auto& [kind, name] : pairs) names.at(static_cast<std::size_t>(kind)) = name;
	if(std::ranges::contains(names, std::string_view())) throw std::logic_error("a name is missing");
	return names;
}

/// The name of a value.
/// @param names See indexed().
/// @param kind The value.
/// @return It, or nothing for a value the enumeration doesn't have.
template <typename Kind, std::size_t Count>
std::string_view nameIn(const std::array<std::string_view, Count>& names, Kind kind) noexcept {
	const auto at = static_cast<std::size_t>(kind);
	return at < Count ? names[at] : std::string_view(); // NOLINT(*-pro-bounds-constant-array-index): checked
}

/// The names of the tags.
constexpr auto tagNames = indexed(std::to_array<std::pair<Tag, std::string_view>>({
    {Tag::Division, "div"},      {Tag::Span, "span"},  {Tag::Button, "button"},  {Tag::Input, "input"},
    {Tag::TextArea, "textarea"}, {Tag::Heading, "h2"}, {Tag::List, "ul"},        {Tag::ListItem, "li"},
    {Tag::Navigation, "nav"},    {Tag::Main, "main"},  {Tag::Table, "table"},    {Tag::Row, "tr"},
    {Tag::HeaderCell, "th"},     {Tag::Cell, "td"},    {Tag::Dialog, "dialog"},  {Tag::Canvas, "canvas"},
    {Tag::Drawing, "svg"},       {Tag::Path, "path"},  {Tag::Rectangle, "rect"}, {Tag::Text, "text"},
}));

/// The names of the attributes.
constexpr auto attributeNames = indexed(std::to_array<std::pair<Attribute, std::string_view>>({
    {Attribute::PathData, "d"},
    {Attribute::X, "x"},
    {Attribute::Y, "y"},
    {Attribute::Width, "width"},
    {Attribute::Height, "height"},
    {Attribute::RadiusX, "rx"},
    {Attribute::Fill, "fill"},
    {Attribute::FillRule, "fill-rule"},
    {Attribute::Stroke, "stroke"},
    {Attribute::StrokeWidth, "stroke-width"},
    {Attribute::StrokeJoin, "stroke-linejoin"},
    {Attribute::StrokeCap, "stroke-linecap"},
    {Attribute::StrokeDash, "stroke-dasharray"},
    {Attribute::StrokeMiter, "stroke-miterlimit"},
    {Attribute::Transform, "transform"},
    {Attribute::Role, "role"},
    {Attribute::Type, "type"},
    {Attribute::Name, "aria-label"},
    {Attribute::Description, "aria-description"},
    {Attribute::Title, "title"},
    {Attribute::Placeholder, "placeholder"},
    {Attribute::Value, "value"},
    {Attribute::Checked, "checked"},
    {Attribute::Minimum, "min"},
    {Attribute::Maximum, "max"},
    {Attribute::Step, "step"},
    {Attribute::MaximumLength, "maxlength"},
    {Attribute::ReadOnly, "readonly"},
    {Attribute::InputMode, "inputmode"},
    {Attribute::SpellCheck, "spellcheck"},
    {Attribute::Direction, "dir"},
    {Attribute::TabIndex, "tabindex"},
    {Attribute::Hidden, "aria-hidden"},
    {Attribute::Expanded, "aria-expanded"},
    {Attribute::Selected, "aria-selected"},
    {Attribute::Pressed, "aria-pressed"},
    {Attribute::Disabled, "aria-disabled"},
    {Attribute::Live, "aria-live"},
    {Attribute::Level, "aria-level"},
    {Attribute::Sort, "aria-sort"},
    {Attribute::Multiselectable, "aria-multiselectable"},
    {Attribute::Position, "aria-posinset"},
    {Attribute::SetSize, "aria-setsize"},
    {Attribute::Open, "open"},
    {Attribute::Address, "href"},
    {Attribute::Image, "data-image"},
    {Attribute::ScrollLeft, "data-scroll-left"},
    {Attribute::ScrollTop, "data-scroll-top"},
    {Attribute::Link, "data-link"},
    {Attribute::Part, "data-part"},
}));

/// The names of the CSS properties.
constexpr auto styleNames = indexed(std::to_array<std::pair<Style, std::string_view>>({
    {Style::Color, "color"},
    {Style::Font, "font-family"},
    {Style::FontSize, "font-size"},
    {Style::Stroke, "-webkit-text-stroke-width"},
    {Style::FontWeight, "font-weight"},
    {Style::FontStyle, "font-style"},
    {Style::LineHeight, "line-height"},
    {Style::LetterSpacing, "letter-spacing"},
    {Style::TextAlign, "text-align"},
    {Style::TextShadow, "text-shadow"},
    {Style::Decoration, "text-decoration-line"},
    {Style::WhiteSpace, "white-space"},
    {Style::Cursor, "cursor"},
    {Style::Clip, "clip-path"},
    {Style::UserSelect, "user-select"},
    {Style::On, "--on"},
    {Style::Off, "--off"},
    {Style::Knob, "--knob"},
    {Style::Mark, "--mark"},
    {Style::Position, "position"},
    {Style::Left, "left"},
    {Style::Top, "top"},
    {Style::Width, "width"},
    {Style::Height, "height"},
    {Style::MinimumWidth, "min-width"},
    {Style::MinimumHeight, "min-height"},
    {Style::Display, "display"},
    {Style::Direction, "flex-direction"},
    {Style::MarginLeft, "margin-left"},
    {Style::MarginTop, "margin-top"},
    {Style::MarginRight, "margin-right"},
    {Style::PaddingLeft, "padding-left"},
    {Style::PaddingTop, "padding-top"},
    {Style::PaddingRight, "padding-right"},
    {Style::PaddingBottom, "padding-bottom"},
    {Style::OverflowX, "overflow-x"},
    {Style::OverflowY, "overflow-y"},
    {Style::Background, "background-color"},
    {Style::BackgroundImage, "background-image"},
    {Style::Radius, "border-radius"},
    {Style::Shadow, "box-shadow"},
    {Style::Backdrop, "backdrop-filter"},
    {Style::Opacity, "opacity"},
    {Style::Transform, "transform"},
}));

} // namespace

std::string_view name(Tag tag) noexcept { return nameIn(tagNames, tag); }

std::string_view name(Attribute attribute) noexcept { return nameIn(attributeNames, attribute); }

std::string_view name(Style style) noexcept { return nameIn(styleNames, style); }

} // namespace affresco::html
