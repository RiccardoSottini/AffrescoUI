/// @file
/// @brief TextEditor's minimap: a narrow overview of the rows at the right, with the visible ones marked, that scrolls
/// the editor when pressed or dragged.

#include "affresco/render/TextEditor.hpp"

#include "editor/TextEditorShared.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace affresco {

namespace {

constexpr float minimapRowHeight = 2.0f;   ///< Height of one row in the minimap, in pixels.
constexpr float minimapColumnWidth = 1.0f; ///< Width of one column in the minimap, in pixels.

/// @brief A row's text drawn as one bar: from its first non-blank column to its last.
/// @param text The row's line.
/// @param start The row's first column.
/// @param end One past its last.
/// @return The first and one past the last non-blank column (equal: blank).
std::pair<std::size_t, std::size_t> inkOf(const std::u32string& text, std::size_t start, std::size_t end) noexcept {
	end = std::min(end, text.size());
	std::size_t first = start;
	while(first < end && (text[first] == U' ' || text[first] == U'\t')) ++first;
	std::size_t last = end;
	while(last > first && (text[last - 1] == U' ' || text[last - 1] == U'\t')) --last;
	return {first - start, last - start};
}

/// @brief Where a run of one colour in a row ends: at a blank, another colour, or the row's ink's end.
/// @param text The row's line.
/// @param colors The line's colours.
/// @param start The row's first column.
/// @param column The run's first column in the row (not blank, coloured).
/// @param to One past the row's last column of ink.
/// @return One past the run's last column in the row.
std::size_t runEnd(const std::u32string& text, const std::vector<Color>& colors, std::size_t start, std::size_t column,
                   std::size_t to) noexcept {
	const Color& color = colors[start + column];
	std::size_t end = column + 1;
	while(end < to && start + end < colors.size() && colors[start + end] == color &&
	      !editor::isBlank(text[start + end]))
		++end;
	return end;
}

} // namespace

void TextEditor::setMinimap(bool shown) {
	if(shown == minimap_) return;
	minimap_ = shown;
	minimapDragging_ = false;
	if(wrap_) rebuildRows();
	invalidate();
}

void TextEditor::setMinimapSize(float width) {
	width = std::clamp(width, minimapWidths.first, minimapWidths.second);
	if(width == minimapSize_) return;
	minimapSize_ = width;
	if(minimap_ && wrap_) rebuildRows();
	invalidate();
}

void TextEditor::setMinimapText(bool text) {
	if(text == minimapText_) return;
	minimapText_ = text;
	invalidatePaint();
}

void TextEditor::setMinimapViewportOnHover(bool enabled) {
	if(enabled == minimapViewportOnHover_) return;
	minimapViewportOnHover_ = enabled;
	invalidatePaint();
}

float TextEditor::minimapWidth() const noexcept { return minimap_ ? minimapSize_ + 4.0f : 0.0f; }

Rect TextEditor::minimapFrame() const noexcept {
	const Rect& box = frame();
	const float right = box.right - scrollBarWidth - 4.0f;
	return {right - minimapSize_, box.top, right, box.bottom};
}

float TextEditor::minimapOffset() const noexcept {
	// The minimap scrolls with the editor when its rows don't fit
	const float rows = static_cast<float>(rowCount()) * minimapRowHeight;
	const float height = frame().height();
	if(rows <= height) return 0.0f;
	const float lh = lineHeight();
	const float maxScroll = std::max(static_cast<float>(rowCount()) * lh - lh, 1.0f);
	return std::clamp(scroll_.y / maxScroll, 0.0f, 1.0f) * (rows - height);
}

void TextEditor::paintMinimap(Painter& painter, const Layout& layout) const {
	if(!minimap_) return;
	const Rect map = minimapFrame();
	paintMinimapBackground(painter, map);
	const float offset = minimapOffset();
	const auto first = static_cast<std::size_t>(offset / minimapRowHeight);
	const std::size_t last =
	    std::min(rowCount(), first + static_cast<std::size_t>(map.height() / minimapRowHeight) + 1);
	if(!minimapText_)
		for(std::size_t row = first; row < last; ++row) paintMinimapRow(painter, map, offset, row, rowSpan(row));
	else if(first < last)
		colorLines(rowSpan(first).line, rowSpan(last - 1).line + 1, [&](std::size_t line) {
			if(hidden(line)) return;
			for(std::size_t row = std::max(rowOf({line, 0}), first); row < last; ++row) {
				const RowSpan span = rowSpan(row);
				if(span.line != line) break;
				paintMinimapRow(painter, map, offset, row, span);
			}
		});
	paintMinimapSlider(painter, map, offset, layout);
}

void TextEditor::paintMinimapBackground(Painter& painter, const Rect& map) const {
	if(color().a > 0.0f) {
		painter.fillRect(map, color());
		// Text scrolled under the minimap stays hidden on its right too, up to the editor's edge
		painter.fillRect({map.right, map.top, frame().right, map.bottom}, color());
	} else {
		painter.fillRect(map, lineColor_);
	}
}

void TextEditor::paintMinimapRow(Painter& painter, const Rect& map, float offset, std::size_t row,
                                 const RowSpan& span) const {
	const std::u32string& text = lines_[span.line]; // nothing else reads the lines while it is in use
	const auto [from, to] = inkOf(text, span.start, span.end);
	if(from == to) return;
	const float top = map.top + static_cast<float>(row) * minimapRowHeight - offset;
	const auto x = [&](std::size_t column) {
		return std::min(map.left + 2.0f + static_cast<float>(column) * minimapColumnWidth, map.right - 2.0f);
	};
	if(!minimapText_) {
		if(x(from) < x(to))
			painter.fillRect({x(from), top, x(to), top + minimapRowHeight - 0.5f}, textColor_.withAlpha(0.35f));
		return;
	}
	// Runs of one colour, blanks skipped, each code point a column
	for(std::size_t column = from; column < to;) {
		const std::size_t at = span.start + column;
		if(editor::isBlank(text[at]) || at >= colors_.size()) {
			++column;
			continue;
		}
		const std::size_t end = runEnd(text, colors_, span.start, column, to);
		if(x(column) < x(end))
			painter.fillRect({x(column), top, x(end), top + minimapRowHeight - 0.5f}, colors_[at].withAlpha(0.6f));
		column = end;
	}
}

void TextEditor::paintMinimapSlider(Painter& painter, const Rect& map, float offset, const Layout& layout) const {
	// The visible rows, as a slider (only while the pointer is over the minimap, when asked)
	if(minimapViewportOnHover_ && !minimapHovered_ && !minimapDragging_) return;
	const float sliderTop = map.top + scroll_.y / layout.lineHeight * minimapRowHeight - offset;
	const float sliderHeight = frame().height() / layout.lineHeight * minimapRowHeight;
	painter.fillRect({map.left, std::max(sliderTop, map.top), map.right, std::min(sliderTop + sliderHeight, map.bottom)},
	                 lineNumberColor_.withAlpha(0.18f));
}

bool TextEditor::minimapPress(Vec2 position, bool pressed) {
	if(!pressed) {
		const bool was = minimapDragging_;
		minimapDragging_ = false;
		return was;
	}
	if(!minimap_ || !minimapFrame().contains(position)) return false;
	minimapDragging_ = true;
	minimapDrag(position);
	return true;
}

bool TextEditor::minimapDrag(Vec2 position) {
	if(!minimapDragging_) return false;
	// The row under the pointer comes to the middle of the editor
	const float row = (position.y - frame().top + minimapOffset()) / minimapRowHeight;
	const float lh = lineHeight();
	setScroll({scroll_.x, std::round(row * lh - frame().height() / 2.0f)});
	return true;
}

} // namespace affresco
