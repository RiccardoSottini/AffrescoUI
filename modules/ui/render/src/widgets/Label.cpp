/// @file
/// Label (Label.hpp): its text, runs and icon, wrapped and justified lines, selection, and drawing.

#include "affresco/render/Label.hpp"
#include "affresco/render/Painter.hpp"
#include "affresco/render/Window.hpp"

#include "affresco/core/Utf8.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace affresco {

namespace {

/// Places content in a space, along one axis.
/// @param align The placement.
/// @param start Where the space starts.
/// @param available The space's size.
/// @param used The content's size.
/// @return Where the content starts.
float aligned(Align align, float start, float available, float used) noexcept {
	switch(align) {
	case Align::Start:
		return start;
	case Align::Center:
		return start + (available - used) / 2.0f;
	case Align::End:
		return start + available - used;
	}
	return start;
}

/// An icon's name with "left" and "right" swapped, as it reads right to left.
/// @param name The name, e.g. "chevron-left".
/// @return It mirrored, e.g. "chevron-right".
std::string mirroredIconName(std::string_view name) {
	std::string mirrored;
	for(std::size_t i = 0; i < name.size();) {
		if(name.substr(i).starts_with("left")) {
			mirrored += "right";
			i += 4;
		} else if(name.substr(i).starts_with("right")) {
			mirrored += "left";
			i += 5;
		} else {
			mirrored += name[i++];
		}
	}
	return mirrored;
}

} // namespace

Label::Label() { setColor(colors::transparent); }

Label::Label(std::string_view text) : Label() { text_ = detail::fromUtf8(text); }

void Label::setText(std::string_view utf8) {
	text_ = detail::fromUtf8(utf8);
	runs_.clear();
	shownFont_ = 0;
	++textVersion_;
	anchor_ = caret_ = 0;
	invalidate();
}

void Label::setRuns(std::vector<TextRun> runs) {
	runs_ = std::move(runs);
	text_.clear();
	for(const TextRun& run : runs_)
		if(run.icon.empty()) text_ += run.text;
	++textVersion_;
	anchor_ = caret_ = 0;
	invalidate();
}

void Label::setIcon(std::string name) {
	if(name == icon_) return;
	icon_ = std::move(name);
	shownFont_ = 0;
	++textVersion_;
	invalidate();
}

void Label::setIconMirrored(bool mirrored) {
	if(mirrored == iconMirrored_) return;
	iconMirrored_ = mirrored;
	shownFont_ = 0;
	invalidate();
}

void Label::updateShown() {
	const Font* f = font();
	const bool mirrored = iconMirrored_ && rightToLeft();
	if(icon_.empty() || !f || (shownFont_ == f->id() && shownMirrored_ == mirrored)) return;
	if(shownMirrored_ != mirrored) ++textVersion_;
	shownMirrored_ = mirrored;
	shown_.clear();
	char32_t codepoint = mirrored ? f->codepointNamed(mirroredIconName(icon_)) : 0;
	if(!codepoint) codepoint = f->codepointNamed(icon_);
	if(codepoint) {
		shown_ += codepoint;
		if(!text_.empty()) shown_ += U' ';
	}
	shown_ += text_;
	shownFont_ = f->id();
}

char32_t Label::iconCharacter() const noexcept {
	// Found, the icon is put before the text; not found, the text stands alone
	return !icon_.empty() && shown_.size() > text_.size() ? shown_.front() : 0;
}

std::string Label::text() const { return detail::toUtf8(text_); }

void Label::setFont(std::shared_ptr<const Font> font) {
	font_ = std::move(font);
	invalidate();
}

const Font* Label::font() const noexcept {
	if(font_) return font_.get();
	return window() ? window()->defaultFont() : nullptr;
}

void Label::setTextColor(Color color) { setLook(textColor_, color); }

void Label::setPadding(float padding) {
	padding_ = padding;
	invalidate();
}

void Label::setAlignment(Align horizontal, Align vertical) {
	horizontal_ = horizontal;
	vertical_ = vertical;
	invalidate();
}

void Label::setWrap(bool wrap) {
	wrap_ = wrap;
	invalidate();
}

void Label::setJustify(bool justify) {
	if(justify_ == justify) return;
	justify_ = justify;
	invalidatePaint();
}

void Label::setLetterSpacing(float pixels) {
	if(letterSpacing_ == pixels) return;
	letterSpacing_ = pixels;
	invalidate();
}

bool Label::spaced() const noexcept { return letterSpacing_ != 0.0f && runs_.empty(); }

float Label::lineWidth(const Font& font, std::u32string_view line) const {
	const float width = font.measure(line);
	if(!spaced() || line.size() < 2) return width;
	return width + letterSpacing_ * static_cast<float>(line.size() - 1);
}

void Label::setFitToText(bool fit, float maxWidth) {
	fitToText_ = fit;
	fitMaxWidth_ = maxWidth;
	invalidate();
}

void Label::prepareLayout() {
	updateShown();
	const Font* f = font();
	if(!fitToText_ || !f) return;
	if(!runs_.empty()) {
		const float maxTextWidth = wrap_ ? fitMaxWidth_ - 2.0f * padding_ : std::numeric_limits<float>::infinity();
		layout_.layOut(runs_, *f, maxTextWidth, 0.0f, Align::Start);
		laidOut_ = {}; // made for fitting: textLayout() makes it again in the fitted box
		setSize(px(std::ceil(layout_.width()) + 2.0f * padding_),
		        px(std::max(layout_.height(), f->lineHeight()) + 2.0f * padding_));
		return;
	}

	const float maxTextWidth = wrap_ ? fitMaxWidth_ - 2.0f * padding_ : std::numeric_limits<float>::infinity();
	// The text changes only through invalidate(): until then, comparing it with the fitted one would find it the same
	if(fitted_.font != f->id() || fitted_.maxWidth != maxTextWidth || (isLayoutDirty() && fitted_.text != shown())) {
		const std::vector<std::u32string_view> lines = f->wrap(shown(), maxTextWidth, spaced() ? letterSpacing_ : 0.0f);
		float textWidth = 0.0f;
		for(const std::u32string_view line : lines) textWidth = std::max(textWidth, lineWidth(*f, line));
		fitted_ = {shown(), f->id(), maxTextWidth, textWidth, lines.size()};
	}

	const auto lineCount = static_cast<float>(std::max<std::size_t>(fitted_.lines, 1));
	setSize(px(std::ceil(fitted_.width) + 2.0f * padding_), px(lineCount * f->lineHeight() + 2.0f * padding_));
}

Rect Label::contentRect() const noexcept {
	const Rect& f = frame();
	return {f.left + padding_, f.top + padding_, f.right - padding_, f.bottom - padding_};
}

void Label::paint(Painter& painter) const {
	Panel::paint(painter);

	const Font* f = font();
	if(!f || (shown().empty() && runs_.empty())) return;
	if(!runs_.empty() || anchor_ != caret_) {
		const Vec2 origin = blockOrigin();
		if(anchor_ != caret_) paintSelection(painter, origin);
		if(!runs_.empty()) return paintRuns(painter, origin);
	}

	const Rect content = contentRect();
	// Most labels are one line: then there is nothing to wrap, and no list of lines to make
	if(!wrap_ && !shown().contains(U'\n')) {
		paintLine(painter, *f, shown(), aligned(vertical_, content.top, content.height(), f->lineHeight()));
		return;
	}

	const float maxWidth = wrap_ ? content.width() : std::numeric_limits<float>::infinity();
	const std::vector<std::u32string_view> lines = f->wrap(shown(), maxWidth, spaced() ? letterSpacing_ : 0.0f);
	const float textHeight = static_cast<float>(lines.size()) * f->lineHeight();
	float top = aligned(vertical_, content.top, content.height(), textHeight);
	for(std::size_t index = 0; index < lines.size(); ++index) {
		const std::u32string_view line = lines[index];
		if(justifies(line, index + 1 == lines.size()))
			paintJustifiedLine(painter, *f, line, top); // words go left to right
		else paintLine(painter, *f, line, top);
		top += f->lineHeight();
	}
}

bool Label::justifies(std::u32string_view line, bool lastLine) const {
	if(!justify_ || !wrap_ || lastLine || rightToLeft()) return false;
	// A paragraph's last line (the text's, or one a '\n' ends) keeps its natural spacing
	const std::u32string& text = shown();
	const std::size_t end = static_cast<std::size_t>(line.data() - text.data()) + line.size();
	return end < text.size() && text[end] != U'\n';
}

void Label::paintJustifiedLine(Painter& painter, const Font& font, std::u32string_view line, float top) const {
	while(!line.empty() && line.back() == U' ') line.remove_suffix(1);
	const std::size_t gaps = static_cast<std::size_t>(std::ranges::count(line, U' '));
	const Rect content = contentRect();
	if(gaps == 0) return paintLine(painter, font, line, top);
	const float share = std::max(0.0f, content.width() - lineWidth(font, line)) / static_cast<float>(gaps);
	const float baseline = std::round(top + font.ascent());
	const float spacing = spaced() ? letterSpacing_ : 0.0f;
	std::size_t gap = 0;
	for(std::size_t begin = 0; begin < line.size();) {
		const std::size_t space = std::min(line.find(U' ', begin), line.size());
		for(std::size_t index = begin; index < space && spacing != 0.0f; ++index) { // each character, spaced
			const float x = content.left + font.measure(line.substr(0, index)) + spacing * static_cast<float>(index) +
			                share * static_cast<float>(gap);
			painter.drawText(font, line.substr(index, 1), {std::round(x), baseline}, textColor_);
		}
		if(space > begin && spacing == 0.0f) {
			const float left = content.left + font.measure(line.substr(0, begin)) + share * static_cast<float>(gap);
			painter.drawText(font, line.substr(begin, space - begin), {std::round(left), baseline}, textColor_);
		}
		if(space < line.size()) ++gap;
		begin = space + 1;
	}
}

void Label::paintLine(Painter& painter, const Font& font, std::u32string_view line, float top) const {
	const Rect content = contentRect();
	const float left = aligned(readingAlign(horizontal_), content.left, content.width(), lineWidth(font, line));
	// Whole pixels keep glyphs sharp: atlas texels map 1:1 onto screen pixels
	const float baseline = std::round(top + font.ascent());
	if(!spaced()) return painter.drawText(font, line, {std::round(left), baseline}, textColor_);
	// Each character where the font puts it, moved by the spacing of those before it
	for(std::size_t index = 0; index < line.size(); ++index) {
		const float x = left + font.measure(line.substr(0, index)) + letterSpacing_ * static_cast<float>(index);
		painter.drawText(font, line.substr(index, 1), {std::round(x), baseline}, textColor_);
	}
}

/* Rich text and selection */

namespace {

/// Whether a code point is in a Private Use Area, where icon fonts put their glyphs.
/// @param codepoint The code point.
/// @return true for U+E000 to U+F8FF and planes 15 and 16.
bool privateUse(char32_t codepoint) noexcept {
	return (codepoint >= 0xE000 && codepoint <= 0xF8FF) || codepoint >= 0xF0000;
}

} // namespace

void Label::setSelectable(bool selectable) {
	if(selectable == selectable_) return;
	selectable_ = selectable;
	if(cursor() == (selectable ? Cursor::Arrow : Cursor::IBeam)) setCursor(selectable ? Cursor::IBeam : Cursor::Arrow);
	if(!selectable) select(0, 0);
}

void Label::select(std::size_t from, std::size_t to) {
	const std::size_t length = textLayout().text().size();
	anchor_ = std::min(from, length);
	caret_ = std::min(to, length);
	invalidatePaint();
}

std::string Label::selectedText() const {
	const auto [from, to] = selection();
	const std::u32string& text = textLayout().text();
	std::u32string picked;
	for(std::size_t index = from; index < std::min(to, text.size()); ++index)
		if(!privateUse(text[index])) picked += text[index];
	return detail::toUtf8(picked);
}

void Label::setSelectionColor(Color color) { setLook(selectionColor_, color); }

const TextLayout& Label::textLayout() const {
	const Font* f = font();
	if(!f) return layout_;
	const Rect content = contentRect();
	const float maxWidth = wrap_ ? content.width() : std::numeric_limits<float>::infinity();
	const Align horizontal = readingAlign(horizontal_);
	const bool justified = justify_ && wrap_ && !rightToLeft(); // words go left to right
	const LaidOut key{textVersion_, f->id(), maxWidth, content.width(), horizontal, shown().size(), justified};
	if(key == laidOut_) return layout_;
	if(runs_.empty()) {
		layout_.layOutPlain(shown(), *f, maxWidth, content.width(), horizontal);
	} else {
		layout_.layOut(runs_, *f, maxWidth, content.width(), horizontal);
	}
	if(justified) layout_.justify(content.width());
	laidOut_ = key;
	return layout_;
}

Vec2 Label::blockOrigin() const {
	const Rect content = contentRect();
	return {content.left, aligned(vertical_, content.top, content.height(), textLayout().height())};
}

void Label::paintRuns(Painter& painter, Vec2 origin) const {
	const TextLayout& laid = textLayout();
	const std::u32string_view text = laid.text();
	const std::span<const TextLayout::Line> lines = laid.lines();
	for(std::size_t number = 0; number < lines.size(); ++number) {
		const TextLayout::Line& line = lines[number];
		// Whole pixels keep glyphs sharp, as in paintLine()
		const float baseline = std::round(origin.y + line.top + line.ascent);
		const float share = justifiedShare(line, number + 1 == lines.size());
		std::size_t spacesBefore = 0; // the line's spaces before the piece, each widened by the share
		for(std::size_t index = line.firstPiece; index < line.endPiece; ++index) {
			const TextLayout::Piece& piece = laid.pieces()[index];
			const TextRun& run = runs_[piece.run];
			const Color color = run.color.value_or(textColor_);
			const std::size_t inside = share > 0.0f ? spacesIn(text, piece.begin, std::min(piece.end, line.end)) : 0;
			const float left = std::round(origin.x + piece.x + share * static_cast<float>(spacesBefore));
			const float right = left + piece.width + share * static_cast<float>(inside);
			if(share > 0.0f) {
				paintJustifiedPiece(painter, piece, run, color, {left, baseline}, share);
				spacesBefore += inside;
				continue;
			}
			if(run.background)
				painter.fillRect(
				    {left, std::round(origin.y + line.top), right, std::round(origin.y + line.top + line.height)},
				    *run.background);
			const std::u32string_view part = text.substr(piece.begin, piece.end - piece.begin);
			if(run.shadow) {
				// Moved by a sixteenth of the size, at least a pixel, so it shows at every size
				const float by = std::max(1.0f, std::round(piece.font->pixelHeight() / 16.0f));
				painter.drawText(*piece.font, part, {left + by, baseline + by}, *run.shadow);
			}
			painter.drawText(*piece.font, part, {left, baseline}, color);
			if(run.underline || !run.link.empty())
				painter.fillRect({left, baseline + 1.0f, right, baseline + 2.0f}, color);
			if(run.strike) {
				// Through the middle of the lower-case letters, about a third of the ascent up
				const float through = std::round(baseline - piece.font->ascent() * 0.3f);
				painter.fillRect({left, through, right, through + 1.0f}, color);
			}
		}
	}
}

std::size_t Label::spacesIn(std::u32string_view text, std::size_t begin, std::size_t end) noexcept {
	end = std::min(end, text.size());
	if(begin >= end) return 0;
	const std::u32string_view::const_iterator first = text.begin() + static_cast<std::ptrdiff_t>(begin);
	return static_cast<std::size_t>(std::count(first, first + static_cast<std::ptrdiff_t>(end - begin), U' '));
}

float Label::justifiedShare(const TextLayout::Line& line, bool lastLine) const {
	if(!justify_ || !wrap_ || rightToLeft() || lastLine) return 0.0f;
	const std::u32string_view text(textLayout().text());
	if(line.end >= text.size() || text[line.end] == U'\n') return 0.0f; // a paragraph's last line keeps its spacing
	std::size_t end = line.end;
	while(end > line.begin && text[end - 1] == U' ') --end; // the spaces it ends with aren't widened
	const std::size_t gaps = spacesIn(text, line.begin, end);
	if(gaps == 0) return 0.0f;
	return std::max(0.0f, contentRect().width() - line.width) / static_cast<float>(gaps);
}

void Label::paintJustifiedPiece(Painter& painter, const TextLayout::Piece& piece, const TextRun& run, Color color,
                                Vec2 at, float share) const {
	const std::u32string_view part =
	    std::u32string_view(textLayout().text()).substr(piece.begin, piece.end - piece.begin);
	const Font& font = *piece.font;
	const float lineTop = at.y - font.ascent(), lineBottom = lineTop + font.lineHeight();
	std::size_t gap = 0;
	for(std::size_t begin = 0; begin < part.size();) {
		const std::size_t space = std::min(part.find(U' ', begin), part.size());
		if(space > begin) {
			const std::u32string_view word = part.substr(begin, space - begin);
			const float left = std::round(at.x + font.measure(part.substr(0, begin)) + share * static_cast<float>(gap));
			const float right = left + font.measure(word);
			if(run.background) painter.fillRect({left, lineTop, right, lineBottom}, *run.background);
			if(run.shadow) {
				const float by = std::max(1.0f, std::round(font.pixelHeight() / 16.0f));
				painter.drawText(font, word, {left + by, at.y + by}, *run.shadow);
			}
			painter.drawText(font, word, {left, at.y}, color);
			if(run.underline || !run.link.empty()) painter.fillRect({left, at.y + 1.0f, right, at.y + 2.0f}, color);
			if(run.strike) {
				const float through = std::round(at.y - font.ascent() * 0.3f);
				painter.fillRect({left, through, right, through + 1.0f}, color);
			}
		}
		if(space < part.size()) ++gap;
		begin = space + 1;
	}
}

void Label::paintSelection(Painter& painter, Vec2 origin) const {
	const TextLayout& laid = textLayout();
	const auto [from, to] = selection();
	for(const TextLayout::Line& line : laid.lines()) {
		if(to <= line.begin || from >= line.end) continue;
		const float left = laid.caretX(line, std::max(from, line.begin));
		const float right = laid.caretX(line, std::min(to, line.end));
		painter.fillRect({origin.x + std::min(left, right), origin.y + line.top, origin.x + std::max(left, right),
		                  origin.y + line.top + line.height},
		                 selectionColor_);
	}
}

void Label::keyEvent(const KeyEvent& event) {
	Panel::keyEvent(event);
	if(!selectable_ || event.action == Action::Release || !(event.mods.super() || event.mods.control())) return;
	if(window() && window()->keyTaken()) return; // a binding ran for it
	if(event.key == Key::C && anchor_ != caret_ && window()) window()->setClipboardText(selectedText());
	if(event.key == Key::A) select(0, textLayout().text().size());
}

void Label::mouseButtonEvent(const MouseButtonEvent& event) {
	Panel::mouseButtonEvent(event);
	if(event.button != MouseButton::Left) return;
	if(event.action == Action::Release) {
		selecting_ = false;
		return;
	}
	const TextLayout& laid = textLayout();
	const Vec2 origin = blockOrigin();
	const Vec2 at{event.position.x - origin.x, event.position.y - origin.y};
	if(const auto piece = runs_.empty() ? std::nullopt : laid.pieceAt(at)) {
		// A copy: the handler may change the runs
		if(const std::string link = runs_[laid.pieces()[*piece].run].link; !link.empty()) return onLink(link);
	}
	if(!selectable_) return;
	anchor_ = caret_ = laid.positionAt(at);
	selecting_ = true;
	invalidatePaint();
}

void Label::mouseMoveEvent(const MouseMoveEvent& event) {
	Panel::mouseMoveEvent(event);
	if(!selecting_) return;
	const Vec2 origin = blockOrigin();
	const std::size_t at = textLayout().positionAt({event.position.x - origin.x, event.position.y - origin.y});
	if(at == caret_) return;
	caret_ = at;
	invalidatePaint();
}

void Label::focusEvent(bool focused) {
	if(!focused) {
		selecting_ = false;
		if(anchor_ != caret_) select(0, 0);
	}
	Panel::focusEvent(focused);
}

} // namespace affresco
