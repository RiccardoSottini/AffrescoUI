/// @file
/// The `terminal` widget (TerminalView.hpp): its properties, its keys and the wheel, and how it draws.

#include "TerminalView.hpp"

#include "NodeKeys.hpp"
#include "TypeRegistry.hpp"

#include <affresco/render/RichText.hpp>
#include <affresco/render/Window.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

namespace {

/// Whether a key stays a shortcut: with Super, or with Control and Shift together.
/// @param mods The modifiers.
/// @return Whether it does.
bool isShortcut(Mods mods) noexcept { return mods.super() || (mods.control() && mods.shift()); }

/// Whether two cells are drawn in one run: the same colours and underline, both one column wide.
/// @param first The run's first cell.
/// @param next The next cell.
/// @return Whether they are.
bool sameRun(const TerminalCell& first, const TerminalCell& next) noexcept {
	return first.width == 1 && next.width == 1 && first.defaultForeground == next.defaultForeground &&
	       first.foreground == next.foreground && first.defaultBackground == next.defaultBackground &&
	       first.background == next.background && first.reverse == next.reverse && first.underline == next.underline;
}

/// The lines a `scrollback` keeps: read as a float, as number() reads one, but a value no float holds is kept to
/// the range first, and NaN, no count at all, is as if none were given.
/// @param value The value.
/// @param path Its place, for the error.
/// @return The lines, at most mostScrollbackLines.
/// @throws DocumentError If it is not a number.
std::size_t scrollbackOf(const json& value, const std::string& path) {
	if(!value.is_number()) fail(path, "expected a number");
	const double given = value.get<double>();
	if(std::isnan(given)) return defaultScrollbackLines;
	const float lines = static_cast<float>(std::clamp(given, -1e30, 1e30));
	return static_cast<std::size_t>(std::clamp(lines, 0.0f, static_cast<float>(mostScrollbackLines)));
}

} // namespace

/// Applies the node's properties.
/// @param sessions The engine's terminals.
/// @param values `session`, `service`, `font`, `textColor`, `cursorColor`, `scrollback`, `allowTitle`.
/// @param reader Reads the colours and the font.
/// @param path The node's place, for errors.
void TerminalView::apply(std::shared_ptr<TerminalSessions> sessions, const json& values, const PropertyReader& reader,
                         const std::string& path) {
	if(sessions != sessions_) {
		if(sessions_) sessions_->detach(attached_, *this);
		sessions_ = std::move(sessions);
		attached_.clear();
	}
	id_ = values.contains("session") ? text(values["session"]) : std::string();
	if(id_.size() > mostSessionIdBytes) throw DocumentError(path + ".session: longer than 256 bytes");
	service_ = values.contains("service") ? text(values["service"]) : std::string(defaultService);
	font_ = values.contains("font") ? reader.font(values["font"], path + ".font") : nullptr;
	textColor_ =
	    values.contains("textColor") ? reader.color(values["textColor"], path + ".textColor") : Color::hex(0xcccccc);
	cursorColor_ = values.contains("cursorColor") ? reader.color(values["cursorColor"], path + ".cursorColor")
	                                              : Color::hex(0xaeafad);
	scrollback_ = values.contains("scrollback") ? scrollbackOf(values["scrollback"], path + ".scrollback")
	                                            : defaultScrollbackLines;
	allowTitle_ = values.contains("allowTitle") && boolean(values["allowTitle"], path + ".allowTitle");
	if(TerminalSession* shown = session()) configure(*shown->model);
	invalidate();
}

/// The font it draws with.
/// @return The `font` property's, else the window's; nullptr before it has a window.
const Font* TerminalView::font() const noexcept {
	if(font_) return font_.get();
	return window() ? window()->defaultFont() : nullptr;
}

/// One cell's size, in window units.
/// @return Its width and height; 0 without a font.
Vec2 TerminalView::cellSize() const noexcept {
	const Font* drawn = font();
	if(!drawn) return {0.0f, 0.0f};
	return {std::max(1.0f, drawn->measure(U"M")), std::max(1.0f, drawn->lineHeight())};
}

/// The session it shows.
/// @return It, or nullptr (none attached, or closed).
TerminalSession* TerminalView::session() const noexcept {
	return attached_.empty() || !sessions_ ? nullptr : sessions_->find(attached_);
}

/// Gives a session's screen this view's settings.
/// @param model The screen.
void TerminalView::configure(TerminalModel& model) const {
	model.setScrollbackLimit(scrollback_);
	model.setAllowTitle(allowTitle_);
}

/// Sizes the session to the view: attaches at the first layout, resizes the pty when the size changes.
void TerminalView::arrange() {
	const Vec2 cell = cellSize();
	const Rect& frame = bounds();
	if(cell.x <= 0.0f || frame.width() < cell.x || frame.height() < cell.y) return; // hidden: keep the size it had
	const int columns = std::clamp(static_cast<int>(frame.width() / cell.x), 1, mostTerminalCells);
	const int rows = std::clamp(static_cast<int>(frame.height() / cell.y), 1, mostTerminalCells);
	if(id_.empty() || !sessions_) return;
	if(id_ != attached_) {
		sessions_->detach(attached_, *this);
		attached_.clear();
		scrolledBack_ = 0;
		if(id_ != tried_) {
			tried_ = id_;
			tries_ = 0;
		}
		// While mostTerminals are open there is none: it tries again at the next layouts, a few times
		if(tries_ >= mostAttachTries) return;
		++tries_;
		TerminalSession* made = sessions_->attach(id_, service_, *this, rows, columns);
		if(!made) return;
		attached_ = id_;
		configure(*made->model);
		return;
	}
	if(TerminalSession* shown = session()) sessions_->resize(*shown, rows, columns);
}

/// Sends what a session's screen has for the program, and shows the bottom.
/// @param session The session.
void TerminalView::typed(TerminalSession& session) {
	sessions_->send(session, session.model->takeOutput());
	scrolledBack_ = 0;
	invalidatePaint();
}

/// The session the key being delivered types into: none when it isn't the person's own, since one a step or a
/// binding presses (Window::pressKey()) never reaches the program, which runs with the person's rights.
/// @return The session shown, or nullptr if none is or the key isn't the person's own (a view with no window: any key).
TerminalSession* TerminalView::typedSession() const noexcept {
	return !window() || window()->routingOwnPress() ? session() : nullptr;
}

/// Types a key: Control and a letter as its control code, Enter, Tab, the arrows and the other keys
/// TerminalModel::pressKey() knows as their sequences, Shift+Page Up and Down as scrolling back. Other keys, and
/// shortcuts, go to the document's keys, and so does a key that isn't the person's own (typedSession()).
/// @param event The event.
void TerminalView::keyEvent(const KeyEvent& event) {
	TerminalSession* shown = typedSession();
	if(!shown || event.action == Action::Release || isShortcut(event.mods)) return Panel::keyEvent(event);
	const bool page = event.key == Key::PageUp || event.key == Key::PageDown;
	if(page && event.mods.shift() && !shown->model->alternateScreen()) {
		const long rows = shown->model->rows();
		return scrollLines(event.key == Key::PageUp ? rows : -rows);
	}
	const int code = static_cast<int>(event.key);
	if(event.mods.control() && code >= static_cast<int>(Key::A) && code <= static_cast<int>(Key::Z)) {
		shown->model->typeCharacter(static_cast<char32_t>(int{U'a'} + code - static_cast<int>(Key::A)), event.mods);
		return typed(*shown);
	}
	if(shown->model->pressKey(event.key, event.mods)) return typed(*shown);
	Panel::keyEvent(event);
}

/// Types a character, if it is the person's own (typedSession()).
/// @param event The event.
void TerminalView::charEvent(const CharEvent& event) {
	TerminalSession* shown = typedSession();
	if(!shown) return Panel::charEvent(event);
	shown->model->typeCharacter(event.codepoint);
	typed(*shown);
}

/// Scrolls back by whole lines.
/// @param lines Lines towards the top; negative towards the bottom.
void TerminalView::scrollLines(long lines) {
	const TerminalSession* shown = session();
	if(!shown) return;
	const auto most = static_cast<long>(shown->model->scrollbackSize());
	scrolledBack_ = static_cast<std::size_t>(std::clamp(static_cast<long>(scrolledBack_) + lines, 0L, most));
	invalidatePaint();
}

/// Scrolls the scrollback with the wheel (not the alternate screen, which has none).
/// @param delta Pixels; positive scrolls towards the end.
/// @return Whether it scrolled.
bool TerminalView::scrollContent(Vec2 delta) {
	const TerminalSession* shown = session();
	if(!shown || shown->model->alternateScreen() || shown->model->scrollbackSize() == 0) return false;
	wheel_ -= delta.y / cellSize().y;
	const float whole = std::trunc(wheel_);
	wheel_ -= whole;
	scrollLines(static_cast<long>(whole));
	return true;
}

/// The scrollback's bar, which shows only with the pointer near it.
/// @param axis The axis: it scrolls up and down.
/// @return The bar, or std::nullopt along the other axis and with no scrollback.
std::optional<ScrollBar> TerminalView::scrollBar(ScrollBar::Axis axis) const {
	const TerminalSession* shown = session();
	if(axis != ScrollBar::Axis::Vertical || !shown || shown->model->alternateScreen()) return std::nullopt;
	const std::size_t behind = shown->model->scrollbackSize();
	const float row = cellSize().y;
	return ScrollBar{.area = frame(),
	                 .content = frame().height() + static_cast<float>(behind) * row,
	                 .offset = static_cast<float>(behind - std::min(scrolledBack_, behind)) * row,
	                 .axis = axis,
	                 .color = textColor_.withAlpha(textColor_.a * 0.45f),
	                 .atRest = false};
}

/// Scrolls the scrollback to where its bar was dragged, by whole lines.
/// @param axis The bar's axis.
/// @param offset From the oldest line, in pixels.
void TerminalView::scrollBarTo(ScrollBar::Axis axis, float offset) {
	const std::optional<ScrollBar> bar = scrollBar(axis);
	if(bar) scrollLines(std::lround((bar->offset - offset) / cellSize().y));
}

/// Draws the cursor as focused or not.
/// @param focused Whether it has the focus.
void TerminalView::focusEvent(bool focused) {
	invalidatePaint();
	Panel::focusEvent(focused);
}

/// A cell's text colour.
/// @param cell The cell.
/// @return The colour.
Color TerminalView::foregroundOf(const TerminalCell& cell) const noexcept {
	if(cell.reverse)
		return cell.defaultBackground ? (color().a > 0.0f ? color() : Color::hex(0x1e1e1e))
		                              : Color::hex(cell.background);
	return cell.defaultForeground ? textColor_ : Color::hex(cell.foreground);
}

/// A cell's background, if it isn't the view's.
/// @param cell The cell.
/// @return The colour, or std::nullopt.
std::optional<Color> TerminalView::backgroundOf(const TerminalCell& cell) const noexcept {
	if(cell.reverse) return cell.defaultForeground ? textColor_ : Color::hex(cell.foreground);
	if(cell.defaultBackground) return std::nullopt;
	return Color::hex(cell.background);
}

/// Draws a run of cells: their background, text and underline.
/// @param painter The painter.
/// @param cells The line's cells.
/// @param start The run's first column.
/// @param end Past its last column.
/// @param top The line's top.
void TerminalView::paintRun(Painter& painter, const std::vector<TerminalCell>& cells, int start, int end,
                            float top) const {
	const Vec2 cell = cellSize();
	const TerminalCell& first = cells[static_cast<std::size_t>(start)];
	const float left = bounds().left + static_cast<float>(start) * cell.x;
	const float right = left + static_cast<float>(end - start) * cell.x;
	if(const std::optional<Color> background = backgroundOf(first))
		painter.fillRect({left, top, right, top + cell.y}, *background);
	std::u32string text;
	bool blank = true;
	for(int column = start; column < end; ++column) {
		const char32_t character = cells[static_cast<std::size_t>(column)].character;
		blank = blank && (character == 0 || character == U' ');
		text.push_back(character == 0 ? U' ' : character);
	}
	const Color foreground = foregroundOf(first);
	const float baseline = top + font()->ascent();
	if(!blank) painter.drawText(*font(), text, {left, baseline}, foreground);
	if(first.underline) painter.fillRect({left, baseline + 1.0f, right, baseline + 2.0f}, foreground);
}

/// Draws one line of the scrollback or the screen.
/// @param painter The painter.
/// @param model The screen.
/// @param line The line (TerminalModel::cell()).
/// @param top Its top.
void TerminalView::paintRow(Painter& painter, const TerminalModel& model, std::size_t line, float top) const {
	const int columns = model.columns();
	std::vector<TerminalCell> cells;
	cells.reserve(static_cast<std::size_t>(columns));
	for(int column = 0; column < columns; ++column) cells.push_back(model.cell(line, column));
	for(int start = 0; start < columns;) {
		const TerminalCell& first = cells[static_cast<std::size_t>(start)];
		int end = start + 1;
		if(first.width == 2) end = std::min(columns, start + 2);
		else
			while(end < columns && sameRun(first, cells[static_cast<std::size_t>(end)])) ++end;
		if(first.width != 0) paintRun(painter, cells, start, end, top);
		start = end;
	}
}

/// Draws the cursor: a block while focused, an outline otherwise.
/// @param painter The painter.
/// @param model The screen.
/// @param first The first line shown.
void TerminalView::paintCursor(Painter& painter, const TerminalModel& model, std::size_t first) const {
	const TerminalCursor cursor = model.cursor();
	const std::size_t line = model.scrollbackSize() + static_cast<std::size_t>(cursor.row);
	if(!cursor.visible || line < first || line >= first + static_cast<std::size_t>(model.rows())) return;
	const Vec2 cell = cellSize();
	const float left = bounds().left + static_cast<float>(cursor.column) * cell.x;
	const float top = bounds().top + static_cast<float>(line - first) * cell.y;
	const Rect block{left, top, left + cell.x, top + cell.y};
	if(!hasFocus()) return painter.strokeRoundedRect(block, {}, 1.0f, cursorColor_);
	painter.fillRect(block, cursorColor_);
	const char32_t character = model.cell(line, cursor.column).character;
	if(character != 0)
		painter.drawText(*font(), std::u32string(1, character), {left, top + font()->ascent()},
		                 color().a > 0.0f ? color() : Color::hex(0x1e1e1e));
}

/// Draws the background, the visible lines, the cursor, and the status when no program runs.
/// @param painter Clips to bounds().
void TerminalView::paint(Painter& painter) const {
	Panel::paint(painter);
	const TerminalSession* shown = session();
	if(!shown || !font()) return;
	const TerminalModel& model = *shown->model;
	const std::size_t rows = static_cast<std::size_t>(model.rows());
	const std::size_t back = std::min(scrolledBack_, model.scrollbackSize());
	const std::size_t first = model.scrollbackSize() - back; // the screen's top is line scrollbackSize()
	const float height = cellSize().y;
	for(std::size_t row = 0; row < rows; ++row)
		paintRow(painter, model, first + row, bounds().top + static_cast<float>(row) * height);
	paintCursor(painter, model, first);
	if(shown->status.empty()) return;
	Color dim = textColor_;
	dim.a *= 0.6f;
	painter.drawText(*font(), codepointsOf(shown->status), {bounds().left, bounds().bottom - height + font()->ascent()},
	                 dim);
}

} // namespace affresco::format
