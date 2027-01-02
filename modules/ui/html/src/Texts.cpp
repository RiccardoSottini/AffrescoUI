/// @file
/// html::Builder: labels, rich text, and the fields to type in.

#include "Builder.hpp"

#include "affresco/render/CodeInput.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/RichText.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"

#include "Css.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace affresco::html {

namespace {

/// How much wider than the engine's a wrapped text's box is, so that a word measured a little wider by the browser
/// stays on its line.
constexpr float wrapSlack = 2.0f;

/// An alignment's name for text-align.
/// @param align The alignment, Start the left.
/// @return It.
std::string_view alignName(Align align) {
	return align == Align::Center ? "center" : align == Align::End ? "right" : "left";
}

/// The height of a label's lines.
/// @param label The label.
/// @param font Its font.
/// @return It.
float textHeight(const Label& label, const Font& font) {
	const TextLayout& laid = label.textLayout();
	return laid.lines().empty() ? font.lineHeight() : laid.height();
}

/// Gives a label's element the room around its text: exactly what the engine left, so its box is as tall as the
/// engine's by its text alone and grows with it.
/// @param label The label.
/// @param height The height of its lines.
/// @param element Its element.
void pad(const Label& label, float height, Element& element) {
	const float padding = label.padding(), room = label.frame().height() - 2.0f * padding - height;
	const float over = label.verticalAlign() == Align::Center ? room / 2.0f
	                   : label.verticalAlign() == Align::End  ? room
	                                                          : 0.0f;
	const auto set = [&element](Style style, float value) {
		if(std::abs(value) >= 0.005f) element.styles.set(style, css::px(value));
	};
	set(Style::PaddingLeft, padding);
	set(Style::PaddingRight, padding);
	// A text taller than its box hangs out of it, cut there: a padding can't be negative
	set(Style::PaddingTop, std::max(0.0f, padding + over));
	set(Style::PaddingBottom, std::max(0.0f, padding + room - over));
}

/// Gives an element the inputmode of a field.
/// @param entry What the field takes.
/// @param element The element.
void setInputMode(TextEntry entry, Element& element) {
	if(entry == TextEntry::Number) element.attributes.set(Attribute::InputMode, "numeric");
	if(entry != TextEntry::Line && entry != TextEntry::Lines) element.attributes.set(Attribute::SpellCheck, "false");
}

/// Gives a run's element its colours and its lines.
/// @param run The run.
/// @param font Its font.
/// @param styles Its element's.
void setLook(const TextRun& run, const Font& font, Values<Style>& styles) {
	if(run.color) styles.set(Style::Color, css::color(*run.color));
	if(run.background) styles.set(Style::Background, css::color(*run.background));
	if(run.shadow) {
		const float by = std::max(1.0f, std::round(font.pixelHeight() / 16.0f));
		styles.set(Style::TextShadow, css::px(by) + " " + css::px(by) + " " + css::color(*run.shadow));
	}
	std::string lines = run.underline || !run.link.empty() ? "underline" : "";
	if(run.strike) lines += lines.empty() ? "line-through" : " line-through";
	if(!lines.empty()) styles.set(Style::Decoration, std::move(lines));
}

/// Gives a label's element its size: as tall as its lines, whatever the browser makes of them, unless they are cut.
/// @param label The label.
/// @param height The height of its lines.
/// @param styles Its element's, with the engine's size.
void setSize(const Label& label, float height, Values<Style>& styles) {
	const float across = label.frame().width(), inner = across - 2.0f * label.padding();
	if(label.textLayout().width() > inner + 1.0f || height > label.frame().height() + 1.0f) { // as the engine cuts it
		styles.set(Style::OverflowX, "hidden");
		styles.set(Style::OverflowY, "hidden");
		return;
	}
	styles.erase(Style::Height);
	styles.erase(Style::Width);
	if(!label.wrap()) return styles.set(Style::MinimumWidth, css::px(across));
	styles.set(Style::Width, css::px(across + wrapSlack));
	styles.set(Style::MarginRight, css::px(-wrapSlack));
}

/// Sets how far apart a label's characters are, over what a bold font sets.
/// @param label The label.
/// @param font The font of its text or of one of its runs.
/// @param styles The styles of that text.
void space(const Label& label, const Font& font, Values<Style>& styles) {
	if(label.letterSpacing() == 0.0f) return;
	const std::string own = css::px(label.letterSpacing());
	styles.set(Style::LetterSpacing,
	           font.style().bold ? "calc(" + own + " + " + std::string(css::boldShare) + ")" : own);
}

} // namespace

void Builder::fill(const Label& label, Element& element) {
	const Font* font = label.font();
	const bool empty = label.codepoints().empty() && label.runs().empty() && label.icon().empty();
	if(!font || empty) return;
	Values<Style>& styles = element.styles;
	setFont(element, *font, window_.defaultFont());
	if(label.textColor() != colors::black) styles.set(Style::Color, css::color(label.textColor()));
	const float height = textHeight(label, *font);
	setSize(label, height, styles);
	pad(label, height, element);
	if(label.wrap()) styles.set(Style::WhiteSpace, "pre-wrap");
	const std::string_view align =
	    label.justify() && label.wrap() ? "justify" : alignName(label.readingAlign(label.horizontalAlign()));
	if(align != "left") styles.set(Style::TextAlign, std::string(align));
	if(label.rightToLeft()) element.attributes.set(Attribute::Direction, "rtl");
	space(label, *font, styles);
	if(!label.runs().empty()) return fillRuns(label, element);

	write(*font, label.codepoints());
	const char32_t icon = label.iconCharacter();
	if(icon == 0) {
		element.text = label.text();
		return;
	}
	// The icon apart, for no reader to spell it
	const bool alone = label.codepoints().empty();
	Element glyph = part(Tag::Span, label, Target::Kind::Other, 0);
	glyph.attributes.set(Attribute::Hidden, "true");
	glyph.attributes.set(Attribute::Part, "run");
	detail::appendUtf8(glyph.text, icon);
	if(!alone) glyph.text += ' ';
	write(*font, std::u32string{icon, U' '});
	element.children.push_back(std::move(glyph));
	if(alone) return;
	Element text = part(Tag::Span, label, Target::Kind::Other, 1);
	text.attributes.set(Attribute::Part, "run");
	text.text = label.text();
	element.children.push_back(std::move(text));
}

void Builder::fillRuns(const Label& label, Element& element) {
	for(std::size_t index = 0; index < label.runs().size(); ++index)
		if(Element made = run(label, index); !made.text.empty()) element.children.push_back(std::move(made));
}

Element Builder::run(const Label& label, std::size_t index) {
	const TextRun& run = label.runs()[index];
	const Font& font = run.font ? *run.font : *label.font();
	Element made = part(Tag::Span, label, run.link.empty() ? Target::Kind::Other : Target::Kind::Run, index);
	made.attributes.set(Attribute::Part, "run");
	setFont(made, font, label.font());
	space(label, font, made.styles);
	if(run.icon.empty()) {
		made.text = detail::toUtf8(run.text);
		write(font, run.text);
	} else if(const char32_t icon = font.codepointNamed(run.icon); icon != 0) {
		detail::appendUtf8(made.text, icon);
		made.attributes.set(Attribute::Hidden, "true");
		write(font, std::u32string(1, icon));
	}
	setLook(run, font, made.styles);
	if(run.link.empty()) return made;
	made.attributes.set(Attribute::Role, "link");
	made.attributes.set(Attribute::TabIndex, "0");
	made.attributes.set(Attribute::Link, std::to_string(index));
	made.styles.set(Style::Cursor, "pointer");
	// Its address is only for a file: here a press goes to the app, which asks before it opens anything
	if(ids_.characters && isWebAddress(run.link)) made.attributes.set(Attribute::Address, run.link);
	return made;
}

void Builder::fill(const TextArea& field, Element& element) {
	const Font* font = field.font();
	if(font) setFont(element, *font, window_.defaultFont());
	if(field.textColor() != colors::black) element.styles.set(Style::Color, css::color(field.textColor()));
	if(field.padding() > 0.0f) {
		element.styles.set(Style::PaddingLeft, css::px(field.padding()));
		element.styles.set(Style::PaddingRight, css::px(field.padding()));
	}
	if(element.tag != Tag::Input) { // inside a button: only read
		element.text = field.secret() ? std::string() : field.text();
		return;
	}
	Values<Attribute>& attributes = element.attributes;
	attributes.set(Attribute::Type, field.secret() ? "password" : "text");
	attributes.set(Attribute::Part, "text");
	// A secret never leaves the engine: the page has as many dots as it has characters
	attributes.set(Attribute::Value, field.secret() ? std::string(field.codepoints().size(), '*') : field.text());
	if(!field.placeholder().empty()) attributes.set(Attribute::Placeholder, field.placeholder());
	if(field.accessibleLabel().empty() && !field.placeholder().empty())
		attributes.set(Attribute::Name, field.placeholder());
	element.styles.set(Style::Mark, css::color(field.placeholderColor()));
	if(field.maxLength() != 0) attributes.set(Attribute::MaximumLength, std::to_string(field.maxLength()));
	setInputMode(field.textEntry(), element);
	if(font && !field.secret()) {
		write(*font, field.codepoints());
		write(*font, detail::fromUtf8(field.placeholder()));
	}
}

void Builder::fill(const TextEditor& editor, Element& element) {
	const Font* font = editor.font();
	if(font) setFont(element, *font, window_.defaultFont());
	if(editor.textColor() != colors::black) element.styles.set(Style::Color, css::color(editor.textColor()));
	element.styles.set(Style::WhiteSpace, editor.wrap() ? "pre-wrap" : "pre");
	std::string text = editor.text();
	if(font && ids_.characters) write(*font, detail::fromUtf8(text));
	if(element.tag != Tag::TextArea) {
		element.text = std::move(text);
		return;
	}
	element.styles.set(Style::OverflowX, editor.wrap() ? "hidden" : "auto");
	element.styles.set(Style::OverflowY, "auto");
	element.attributes.set(Attribute::Part, "text");
	element.attributes.set(Attribute::Value, std::move(text));
	if(editor.readOnly()) element.attributes.set(Attribute::ReadOnly, "");
	setInputMode(editor.textEntry(), element);
}

} // namespace affresco::html
