#pragma once

/// @file
/// TextEditor: a multi-line text editor, with optional line numbers, that applications can extend.

#include "affresco/core/TextPattern.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/TextEditorView.hpp"
#include "affresco/render/TextModel.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace affresco {

namespace detail {
class ViewRows;
} // namespace detail

/// Colours, folds and pairs brackets for an editor from a model of its text (for example a parser that follows the
/// edits), instead of TextEditor::colorLine() and the indentation; see TextEditor::setHighlighter().
class EditorHighlighter {
public:
	virtual ~EditorHighlighter() = default;
	/// Starts over with a model: the editor's at installation, and each model setModel() gives.
	/// @param model The text.
	virtual void reset(const TextModel& model) = 0;
	/// Follows an edit of the model, just made.
	/// @param model The text, after it.
	/// @param change The edit.
	virtual void changed(const TextModel& model, const TextChange& change) = 0;
	/// Colours one drawn line.
	/// @param model The text.
	/// @param line The line.
	/// @param text Its code points.
	/// @param colors One per code point, given the text colour, to paint over.
	virtual void colorLine(const TextModel& model, std::size_t line, std::u32string_view text,
	                       std::vector<Color>& colors) = 0;
	/// The range a line folds.
	/// @param model The text.
	/// @param line The line.
	/// @param range Gets it, or nothing when the line folds nothing.
	/// @return false to fold by indentation instead (the default).
	virtual bool foldable(const TextModel& model, std::size_t line, std::optional<FoldRange>& range) {
		(void)model, (void)line, (void)range;
		return false;
	}
	/// The bracket that pairs with one.
	/// @param model The text.
	/// @param at The bracket.
	/// @param other Gets its pair, or nothing when it has none.
	/// @return false to pair by counting brackets instead (the default).
	virtual bool matchingBracket(const TextModel& model, TextPosition at, std::optional<TextPosition>& other) {
		(void)model, (void)at, (void)other;
		return false;
	}
};

/// A multi-line text editor, with the usual keys (Cmd on macOS, Ctrl elsewhere).
///
/// Click to place the caret, drag to select (double click: a word, triple: a line). Arrows, Home/End, Page Up/Down;
/// Alt+arrows jump words, Cmd+arrows go to line or document ends; Shift extends the selection. Typing replaces the
/// selection; Enter keeps the line's indentation; Tab and Shift+Tab indent; Cmd+A/C/X/V/Z, Cmd+Shift+Z. Draws optional
/// line numbers in a gutter, highlights the caret's line and scrolls with the wheel. Tabs become spaces; the caret
/// doesn't blink, so an idle editor costs nothing. The text is a TextModel, so a file of any size opens and edits fast:
/// only the lines drawn are decoded and coloured.
///
/// The view (TextEditorView.cpp, TextEditorCursors.cpp, TextEditorFind.cpp): word wrap, folding, decorations, extra
/// cursors (Alt+click, Cmd+Alt+Up/Down, Cmd+D, Alt+Shift+drag for a column; Escape clears them), find and replace
/// (plain, whole word or PCRE2 with match limits), bracket matching, indentation guides and IME composition. Several
/// editors may show one model (setModel()): each keeps its caret where the others' edits move the text.
///
/// Applications extend it by subclassing: colorLine() colours the text (e.g. syntax), and the event hooks can add
/// commands with the protected editing API (beginEdit(), the text operations, endEdit()), which keeps undo working.
class TextEditor : public Panel {
public:
	using Position = TextPosition; ///< A place in the text: a line and a code point within it, both from 0.

	static constexpr std::size_t maxTabSize = 16; ///< Spaces per indentation level, at most.

	static constexpr std::size_t maxDecorations = 10'000;    ///< Decorations kept, at most; the rest are dropped.
	static constexpr std::size_t maxDecorationsPerLine = 8;  ///< Decorations starting on one line, at most.
	static constexpr std::size_t maxCursors = 10'000;        ///< Extra cursors, at most.
	static constexpr std::size_t maxFolds = 10'000;          ///< Folded ranges, at most.
	static constexpr std::size_t maxRulers = 16;             ///< Rulers, at most.
	static constexpr std::size_t maxMatches = 10'000;        ///< Matches counted or replaced at once, at most.
	static constexpr std::size_t maxBracketScan = 100'000;   ///< Code points scanned for a matching bracket.
	static constexpr std::size_t maxCompositionLength = 256; ///< Code points of IME composition shown, at most.

	/// An empty editor with a dark background and an I-beam cursor.
	TextEditor();
	/// Stops listening to the model.
	~TextEditor() override;
	TextEditor(const TextEditor&) = delete;
	TextEditor& operator=(const TextEditor&) = delete;

	/// Replaces the text, without firing onTextChanged, unless it is the same. The caret stays where it was if
	/// the line still exists; the undo history is kept, so an outside change can be undone like a typed one.
	/// @param utf8 UTF-8 text, lines separated by "\n" ("\r\n" too); tabs become spaces.
	void setText(std::string_view utf8);
	/// The same, with a string the caller gives away: a large text becomes the model's storage without a copy
	/// (see TextModel::assign). Only an rvalue std::string picks this overload.
	/// @param utf8 UTF-8 text, as for setText(std::string_view).
	template <class String>
	    requires std::same_as<String, std::string>
	void setText(String&& utf8) {
		setOwnedText(std::forward<String>(utf8));
	}
	/// The text, as UTF-8 with "\n" between lines (a copy: model() reads it without one).
	[[nodiscard]] std::string text() const { return model_->text(); }
	/// The text model: its lines, ranges and size, read without copying the text.
	[[nodiscard]] const TextModel& model() const noexcept { return *model_; }
	/// Shows another model, for example a file buffer that several editors share; the caret goes to its start, folds
	/// and extra cursors go, and the model's undo history is the editor's.
	/// @param model The model; nullptr for a new, empty one.
	void setModel(std::shared_ptr<TextModel> model);
	/// The model, to share with another editor.
	[[nodiscard]] const std::shared_ptr<TextModel>& sharedModel() const noexcept { return model_; }

	/// Makes the text read-only (it can still be selected, copied, searched and set by setText()).
	/// @param readOnly true to refuse typing, pasting, cutting, replacing and undo.
	void setReadOnly(bool readOnly) noexcept { readOnly_ = readOnly; }
	/// Whether the text is read-only.
	[[nodiscard]] bool readOnly() const noexcept { return readOnly_; }

	/* View: TextEditorView.cpp */

	/// Wraps long lines at the panel's width (at a space when one fits), or scrolls them sideways.
	/// @param wrap true to wrap.
	void setWrap(bool wrap);
	/// Whether long lines wrap.
	[[nodiscard]] bool wrap() const noexcept { return wrap_; }
	/// The lines indented more than a line, after it: the range fold() would hide.
	/// @param line The line.
	/// @return The range, or nothing when no line after it is indented more (or it is past the end).
	[[nodiscard]] std::optional<FoldRange> foldable(std::size_t line) const;
	/// Hides the lines indented more than a line, after it.
	/// @param line The line.
	/// @return Whether anything was folded.
	bool fold(std::size_t line);
	/// Shows the lines folded under a line again.
	/// @param line The line.
	/// @return Whether a fold was there.
	bool unfold(std::size_t line);
	/// Folds a line, or unfolds it if it is folded.
	/// @param line The line.
	void toggleFold(std::size_t line);
	/// Replaces the folds (out-of-range and empty ones are dropped, at most maxFolds kept).
	/// @param folds The ranges, in any order; they may nest.
	void setFolds(std::vector<FoldRange> folds);
	/// Sets the folds a document gives, only when they differ from those it gave last (so folding by the user
	/// between two updates of the document stays).
	/// @param folds As for setFolds().
	void offerFolds(std::vector<FoldRange> folds);
	/// Shows every line again.
	void unfoldAll();
	/// The folded ranges, by first line.
	[[nodiscard]] const std::vector<FoldRange>& folds() const noexcept { return folds_; }
	/// The rows shown: the lines, plus the extra rows of wrapped lines, minus the folded lines.
	[[nodiscard]] std::size_t rowCount() const noexcept;
	/// Sets the scroll offset (kept inside the content), for example to follow another editor.
	/// @param offset Pixels scrolled right and down.
	void setScroll(Vec2 offset);
	/// Pixels scrolled right and down.
	[[nodiscard]] Vec2 scroll() const noexcept { return scroll_; }
	/// Shows text being composed by an input method at the caret, underlined, without editing (empty: none).
	/// @param text The composed text (at most maxCompositionLength code points are shown).
	void setComposition(std::u32string text);
	/// Shows text being composed by an input method, given in UTF-8: see setComposition(std::u32string).
	/// @param text The composed text, in UTF-8.
	void setComposition(std::string_view text);
	/// Shows the matching bracket of one next to the caret.
	/// @param shown true to show it.
	void setBracketMatching(bool shown);
	/// Underlines the matching brackets instead of filling their background.
	/// @param underline true to underline them (in the bracket colour, 2 pixels thick).
	void setBracketUnderline(bool underline);
	/// Whether the matching brackets are underlined.
	[[nodiscard]] bool bracketUnderline() const noexcept { return bracketUnderline_; }
	/// Sets the spaces per indentation level: what Tab inserts up to, Shift+Tab removes, a tab in the text
	/// becomes and the indentation guides step by. Text already shown keeps its spaces.
	/// @param spaces The spaces, from 1 to maxTabSize (clamped; 4 by default).
	void setTabSize(std::size_t spaces);
	/// The spaces per indentation level.
	[[nodiscard]] std::size_t tabSize() const noexcept { return tabSize_; }
	/// Draws a thin line at each indentation level.
	/// @param shown true to draw them.
	void setIndentGuides(bool shown);
	/// Draws a small dot, in the guides' colour, in the middle of each space, so blanks can be seen.
	/// @param shown true to draw them.
	void setVisibleWhitespace(bool shown);
	/// Draws a chevron in the gutter beside each line that folds (pointing down) and each folded line (pointing
	/// right); a click on it folds or unfolds the line.
	/// @param shown true to draw them.
	void setFoldMarkers(bool shown);
	/// Whether the gutter shows fold markers.
	[[nodiscard]] bool foldMarkers() const noexcept { return foldMarkers_; }
	/// Draws a thin vertical line, the whole height of the text, at each of some columns (in the guides' colour), for
	/// example to show where lines should end.
	/// @param columns The columns, counted from 0 in spaces (at most maxRulers kept).
	void setRulers(std::vector<std::size_t> columns);
	/// The columns rulers are drawn at.
	[[nodiscard]] const std::vector<std::size_t>& rulers() const noexcept { return rulers_; }
	/// Shows a minimap at the right: an overview of the rows, with the visible ones marked, that scrolls the
	/// editor when pressed or dragged.
	/// @param shown true to show it.
	void setMinimap(bool shown);
	/// Draws the minimap's rows as their text, each character a pixel in its syntax colour, instead of one bar
	/// per row.
	/// @param text true for the text.
	void setMinimapText(bool text);
	/// Whether the minimap draws its rows as their text.
	[[nodiscard]] bool minimapText() const noexcept { return minimapText_; }
	static constexpr float minimapSize = 60.0f; ///< Default width of the minimap, in pixels.
	static constexpr std::pair<float, float> minimapWidths = {20.0f, 240.0f}; ///< The narrowest and widest minimap.
	/// Sets the minimap's width.
	/// @param width In pixels, clamped to minimapWidths (the default is minimapSize).
	void setMinimapSize(float width);
	/// The minimap's width, in pixels, when shown.
	[[nodiscard]] float minimapPreferredWidth() const noexcept { return minimapSize_; }
	/// Marks the visible rows in the minimap only while the pointer is over it.
	/// @param enabled true for only then, false for always.
	void setMinimapViewportOnHover(bool enabled);
	/// Whether the minimap marks the visible rows only while the pointer is over it.
	[[nodiscard]] bool minimapViewportOnHover() const noexcept { return minimapViewportOnHover_; }
	/// A mark on the scroll bar: a row that has something to find again.
	struct ScrollMark {
		std::size_t row = 0; ///< The row, from 0.
		Color color;         ///< Its colour.

		/// Whether two marks are the same.
		bool operator==(const ScrollMark&) const = default;
	};
	/// Marks the scroll bar at the rows of the decorations (squiggles, gutter marks, backgrounds), of find's
	/// matches and of the caret, each where its row is in the whole text, in its colour.
	/// @param shown true to mark them.
	void setScrollMarks(bool shown);
	/// Whether the scroll bar has marks.
	[[nodiscard]] bool scrollMarks() const noexcept { return scrollMarks_; }
	/// The scroll bar's marks, by row (none unless setScrollMarks()): the decorations' in theirs, find's
	/// matches in the match colour, then the caret's in the caret colour; at most one per row and colour.
	[[nodiscard]] std::vector<ScrollMark> scrollMarkList() const;
	/// Outlines find's matches instead of filling their background.
	/// @param outline true to outline them (in the match colour, 1 pixel thick).
	void setMatchOutline(bool outline);
	/// Whether find's matches are outlined.
	[[nodiscard]] bool matchOutline() const noexcept { return matchOutline_; }
	/// How the caret is drawn.
	enum class CaretStyle {
		Line,     ///< A thin bar before the character.
		Block,    ///< A box over the character, which shows through in the background colour.
		Underline ///< A bar under the character.
	};
	/// Sets how the caret (and each extra one) is drawn.
	/// @param style The style.
	void setCaretStyle(CaretStyle style);
	/// How the caret is drawn.
	/// @return See setCaretStyle().
	[[nodiscard]] CaretStyle caretStyle() const noexcept { return caretStyle_; }

	/* Decorations and cursors: TextEditorCursors.cpp */

	/// Replaces the decorations: at most maxDecorations, and maxDecorationsPerLine starting on one line (the
	/// rest are dropped). They move with the lines as the text is edited.
	/// @param decorations The decorations, in any order.
	void setDecorations(std::vector<EditorDecoration> decorations);
	/// The decorations, by first line.
	[[nodiscard]] const std::vector<EditorDecoration>& decorations() const noexcept { return decorations_; }
	/// Adds a cursor (with its selection) to the caret: typing, deleting and moving act on all of them.
	/// @param selection Its anchor and caret (clamped to the text).
	/// @return Whether it was added (not past maxCursors, and not where a cursor is).
	bool addCursor(EditorSelection selection);
	/// The cursors besides the caret, in text order.
	[[nodiscard]] const std::vector<EditorSelection>& cursors() const noexcept { return cursors_; }
	/// Leaves only the caret.
	void clearCursors();

	/* Commands: TextEditorCommands.cpp */

	/// The commands runCommand() knows, by name: selections (goTo is selectRange()), line operations, case
	/// conversion, transpose, toggleComment, the edit commands (undo, redo, cut, copy, paste, selectAll,
	/// indentLines, outdentLines, unfoldAll), and scrolling the caret's row to the middle, the top or the bottom of
	/// the view (recenter, recenterTop, recenterBottom).
	[[nodiscard]] static const std::vector<std::string_view>& commandNames();
	/// Runs a command, as one undo step (ignored when it edits and the text is read-only).
	/// @param name One of commandNames().
	/// @return Whether the name is known.
	bool runCommand(std::string_view name);
	/// Selects a range (clamped to the text), leaving only the caret, and reveals it.
	/// @param anchor The fixed end.
	/// @param caret The moving end.
	void selectRange(Position anchor, Position caret);
	/// Comments the selected lines out with a line prefix, or removes it if every non-blank one has it.
	/// @param prefix The prefix, such as "//" or "#".
	void toggleComment(std::string_view prefix);

	/* Find and replace: TextEditorFind.cpp */

	/// Highlights the matches of a pattern on the lines drawn (empty: none).
	/// @param text The text, or a regular expression.
	/// @param options Plain, whole word or regular expression; the case.
	/// @return An error for a pattern that doesn't compile (then nothing is highlighted).
	std::optional<std::string> setFind(std::string_view text, PatternOptions options);
	/// Selects the next match after the caret (or before it), wrapping around the text.
	/// @param backwards true for the previous one.
	/// @return Whether one was found.
	bool findNext(bool backwards = false);
	/// Replaces the selected match (then selects the next one), or finds the next one.
	/// @param replacement The text; with a regular expression, $1 and ${name} insert its groups.
	/// @return Whether something was replaced.
	bool replaceNext(std::string_view replacement);
	/// Replaces every match, at most maxMatches, as one undo step.
	/// @param replacement As for replaceNext().
	/// @return How many were replaced.
	std::size_t replaceAll(std::string_view replacement);
	/// How many matches the text has, counted up to maxMatches.
	[[nodiscard]] std::size_t matchCount() const;
	/// Whether a find pattern is set (and compiles).
	[[nodiscard]] bool finding() const noexcept { return find_.valid(); }
	/// Limits find and replace to the selection, as it is when turned on (an empty selection: no limit).
	/// @param inSelection true to limit them, false for the whole text.
	void setFindInSelection(bool inSelection);
	/// A step of find and replace a find bar asks for.
	enum class FindStep {
		First,     ///< The first match from the selection's start (as the pattern is typed).
		Next,      ///< The next match.
		Previous,  ///< The previous match.
		Replace,   ///< replaceNext().
		ReplaceAll ///< replaceAll().
	};
	/// Runs a step once per request: a step whose request was run already does nothing.
	/// @param step The step.
	/// @param replacement The replacement, for Replace and ReplaceAll.
	/// @param request A number that changes for each new step.
	/// @return Whether it ran.
	bool findStep(FindStep step, std::string_view replacement, std::uint64_t request);

	/// Sets the font.
	/// @param font The font, or nullptr for the window's default.
	void setFont(std::shared_ptr<const Font> font);
	/// The font in use: its own, else the window's default, else nullptr (nothing is drawn).
	[[nodiscard]] const Font* font() const noexcept;

	/// Shows or hides the line numbers.
	/// @param shown true to show them in a gutter on the left.
	void setLineNumbers(bool shown);
	/// Whether it shows the line numbers.
	[[nodiscard]] bool showsLineNumbers() const noexcept { return lineNumbers_; }
	/// Sets the numbers the gutter shows instead of each line's own (a diff shows each text's numbers).
	/// @param numbers One per line, from line 0 (0: none shown); lines past the end show their own. Empty: all do.
	void setLineLabels(std::vector<std::size_t> numbers);
	/// Sets the text colour (what colorLine() gives by default).
	/// @param color The colour.
	void setTextColor(Color color);
	/// The text colour.
	[[nodiscard]] Color textColor() const noexcept { return textColor_; }
	/// Sets the colour of the line numbers.
	/// @param color The colour.
	void setLineNumberColor(Color color);
	/// Sets the colour of the caret's line number.
	/// @param color The colour.
	void setActiveLineNumberColor(Color color);
	/// Sets the background of the caret's line (drawn while nothing is selected).
	/// @param color The colour; transparent for none.
	void setLineColor(Color color);
	/// Sets the background of the selected text.
	/// @param color The colour.
	void setSelectionColor(Color color);
	/// Sets the caret's colour.
	/// @param color The colour.
	void setCaretColor(Color color);
	/// Restores the text, line number, caret line, selection and caret colours to their defaults.
	void resetColors();
	/// Sets the colour of the indentation guides.
	/// @param color The colour.
	void setGuideColor(Color color);
	/// Sets the background of find matches.
	/// @param color The colour.
	void setMatchColor(Color color);
	/// Sets the background of matching brackets.
	/// @param color The colour.
	void setBracketColor(Color color);

	/// Where the caret is.
	[[nodiscard]] Position caret() const noexcept { return caret_; }
	/// The selection's other end (the caret when nothing is selected).
	[[nodiscard]] Position anchor() const noexcept { return anchor_; }
	/// How many code points are selected (line breaks count as one).
	[[nodiscard]] std::size_t selectedLength() const;
	/// The text, one element per line (at least one), decoded when read.
	[[nodiscard]] const TextLines& lines() const noexcept { return lines_; }

	/// What the editor shows: the lines of its first and last visible rows, counted from 1, how many rows
	/// fit, how many lines there are, and how tall a row is.
	struct View {
		std::size_t first = 0; ///< The line of the first visible row, from 1.
		std::size_t last = 0;  ///< The line of the last visible row, from 1.
		std::size_t rows = 0;  ///< How many whole rows fit.
		std::size_t lines = 0; ///< How many lines the text has.
		float rowHeight = 0;   ///< A row's height, in window units: a scroll bar's pixels as rows.
		/// Whether two views are the same.
		bool operator==(const View&) const = default;
	};
	/// What the editor shows now.
	/// @return See View.
	[[nodiscard]] View view() const;

	/// @copydoc affresco::Panel::takeTyped
	[[nodiscard]] bool takeTyped() noexcept override { return std::exchange(typedNow_, false); }

	Signal<const std::string&> onTextChanged; ///< The user edited the text (not setText()); UTF-8.
	Signal<Position> onCaretMoved;            ///< The caret or the selection changed, by the user or by an edit.
	Signal<Vec2> onScrolled;                  ///< The scroll offset changed (by the wheel, the caret or setScroll()).
	Signal<View> onViewChanged;               ///< What view() returns changed: a scroll, an edit or a new size.
	/// A left press on the gutter (line numbers, gutter decorations) that didn't unfold a line: the line, the
	/// keys held. Only fired, and the press only kept from moving the caret, while something listens.
	Signal<std::size_t, Mods> onGutterClicked;
	/// The pointer, not dragging, moved onto a word or off one: where the word starts and its text (UTF-8), or
	/// line SIZE_MAX and "" off any word. Only worked out while something listens.
	Signal<Position, const std::string&> onWordHovered;

	/// The code point under the resting mouse changed: its position, or nothing when the mouse left the text,
	/// a button went down or the text scrolled (an anchor for hover cards).
	Signal<std::optional<Position>> onHoverPosition;

	/// The box a code point takes on screen (at a line's end: a box half a line wide), for example to place a popup at
	/// the caret.
	/// @param at The position.
	/// @return It in window units, or nothing without a font or when the position is in a fold or scrolled out of the
	/// panel.
	[[nodiscard]] std::optional<Rect> rectAt(Position at) const;
	/// The caret's box: rectAt(caret()).
	[[nodiscard]] std::optional<Rect> caretRect() const { return rectAt(caret_); }

	/* Editing as a script does it: each call is one undo step and fires the signals, like the user's own edit */

	/// Puts text in place of the selection (or at the caret), the caret after it, as a paste does: brackets
	/// aren't closed and the indentation isn't changed.
	/// @param utf8 UTF-8 text, lines separated by "\n".
	/// @return Whether the text changed (not while read only).
	bool insertText(std::string_view utf8);
	/// Removes the text between two positions; the caret goes to where it was.
	/// @param from One end (clamped to the text).
	/// @param to The other end (clamped to the text).
	/// @return The text removed, as UTF-8 (empty while read only).
	std::string removeText(Position from, Position to);
	/// The text between two positions, as removeText() would remove it.
	/// @param from One end (clamped to the text).
	/// @param to The other end (clamped to the text).
	/// @return It, as UTF-8.
	[[nodiscard]] std::string textBetween(Position from, Position to) const;
	/// The position one code point or one word on from another, crossing line breaks as the arrows do.
	/// @param from The position (clamped to the text).
	/// @param forward true for on, false for back.
	/// @param word true to go a word.
	/// @return It; from itself at the text's ends.
	[[nodiscard]] Position nextPosition(Position from, bool forward, bool word) const;
	[[nodiscard]] std::optional<ScrollBar> scrollBar(ScrollBar::Axis axis) const override;

	/// A finger scrolls the text; once it has rested, it selects. On the minimap it scrolls by it at once.
	/// @param position The finger, in the editor's layout space.
	/// @return It.
	[[nodiscard]] TouchDrag touchDrag(Vec2 position) const noexcept override;
	/// An on-screen keyboard types text into it; with line numbers, code, which it doesn't correct.
	/// @return Which; None when it is read only.
	[[nodiscard]] TextEntry textEntry() const noexcept override;
	/// Its role when none was given.
	/// @return "textbox".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "textbox"; }
	/// Adds the start of its text to its element.
	/// @param node The element.
	void describeElement(AccessibleNode& node) const override;
	/// The caret, which stays above an on-screen keyboard.
	/// @return It, in the editor's layout space; the editor's frame while the caret isn't drawn.
	[[nodiscard]] Rect textEntryArea() const override { return caretRect().value_or(frame()); }

protected:
	/// What an edit was, so consecutive typing can be undone in one step.
	enum class Edit {
		Other,    ///< Its own undo step.
		Typing,   ///< Merged with the typing just before it.
		Deleting, ///< Merged with the deleting just before it.
	};

	void keyEvent(const KeyEvent& event) override;
	/// The editor's own handling of a key (caret moves, editing, clipboard, undo), without the signals.
	/// @param event The event, pressed or repeated.
	void builtInKey(const KeyEvent& event);
	void charEvent(const CharEvent& event) override;
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	void mouseMoveEvent(const MouseMoveEvent& event) override;
	void scrollEvent(const ScrollEvent& event) override;
	/// Scrolls the text by a finger's move.
	/// @param delta Pixels, along one axis.
	/// @param gesture Unused.
	/// @return true if it scrolled; false at its end.
	bool panContent(Vec2 delta, std::uint64_t gesture) override;
	/// A finger scrolls the text.
	/// @param horizontal Unused: along both axes.
	/// @return true.
	[[nodiscard]] bool pans(bool horizontal) const noexcept override {
		static_cast<void>(horizontal);
		return true;
	}
	void focusEvent(bool focused) override;
	void hoverEvent(bool hovered) override;
	void arrange() override;
	void scrollBarTo(ScrollBar::Axis axis, float offset) override;
	void paint(Painter& painter) const override;
	void paintOver(Painter& painter) const override;

	/// Colours one line; called for each drawn line, top to bottom. The state each line starts with is kept, so
	/// lines above the drawn ones are coloured once, and again only after an edit above them or recolor(). The default
	/// gives every code point textColor().
	/// @param line The text of the line.
	/// @param state Carried from one line to the next (e.g. "inside a block comment"); 0 at the first line.
	/// @param colors One colour per code point, to fill (already sized to the line).
	virtual void colorLine(std::u32string_view line, int& state, std::vector<Color>& colors) const;

	/// Colours every line again: call it when colorLine() would give other results (e.g. a new language).
	void recolor();

public:
	/// Colours, folds and pairs brackets with a highlighter (for example a grammar's), in place of colorLine() and the
	/// indentation.
	/// @param highlighter It; nullptr for none.
	void setHighlighter(std::unique_ptr<EditorHighlighter> highlighter);
	/// The highlighter, or nullptr.
	[[nodiscard]] EditorHighlighter* highlighter() const noexcept { return highlighter_.get(); }

protected:
	/// Gives the gutter's label of a line (by default its number, from 1).
	/// @param line The line.
	/// @param out Gets the label (empty: none).
	virtual void lineLabel(std::size_t line, std::u32string& out) const;

	/// Enter: replaces the selection with a new line that keeps the indentation. Subclasses may override it.
	virtual void newLine();

	/* Editing API for subclasses: call beginEdit(), change the text, set the selection, then endEdit() */

	/// Says that the next endEdit() ends what the person's own keystroke asked for, when it is one: it goes in
	/// one place, as what the key says. A paste, an undo, or anything a script does never does this.
	void markTyped() noexcept;
	/// Starts an undo step, keeping the caret and selection to restore.
	/// @param kind The edit; consecutive typing (or deleting) is one undo step.
	void beginEdit(Edit kind);
	/// Finishes an edit: ends the undo step, reveals the caret, fires the signals.
	void endEdit();
	/// Keeps the extra cursors around the undo step just ended, for undo and redo to restore them.
	void recordCursorStep();
	/// The text between two positions.
	/// @param from The start.
	/// @param to The end (not before @p from).
	[[nodiscard]] std::u32string textIn(Position from, Position to) const;
	/// Deletes the text between two positions.
	/// @param from The start.
	/// @param to The end (not before @p from).
	void erase(Position from, Position to);
	/// Inserts text, which may contain "\n".
	/// @param at Where.
	/// @param text The text.
	/// @return The position after it.
	Position insert(Position at, std::u32string_view text);
	/// Replaces the selection (or inserts at the caret) and puts the caret after the new text.
	/// @param text The text.
	void replaceSelection(std::u32string_view text);
	/// Sets the selection without an edit (no undo step, no signal; endEdit() or moveCaret() fire it).
	/// @param anchor The fixed end.
	/// @param caret The moving end.
	void setSelection(Position anchor, Position caret) noexcept;
	/// Moves the caret outside an edit, revealing it and firing onCaretMoved.
	/// @param to The new position.
	/// @param extend true to keep the selection's anchor (Shift held).
	/// @param keepX true to keep the column the caret aims for (vertical moves).
	void moveCaret(Position to, bool extend, bool keepX = false);
	/// The selection, start first.
	[[nodiscard]] std::pair<Position, Position> selection() const noexcept;
	/// Whether anything is selected.
	[[nodiscard]] bool hasSelection() const noexcept { return caret_ != anchor_; }
	/// The first and last line the selection (or the caret) touches.
	[[nodiscard]] std::pair<std::size_t, std::size_t> selectedLines() const noexcept;
	/// Leading spaces of a line.
	/// @param line The line.
	[[nodiscard]] std::size_t indentOf(std::size_t line) const;
	/// Indents (or outdents) the selected lines by one level, as one edit.
	/// @param outdent true to remove a level.
	void indentLines(bool outdent);

private:
	static constexpr float textPadding = 6.0f;      ///< Space above the first line, in pixels.
	static constexpr float scrollBarWidth = 4.0f;   ///< Thickness of the scroll bar, in pixels.
	static constexpr std::size_t exactWidth = 4096; ///< Up to this many lines, the widest is measured, not estimated.

	/// One row on screen: a line, or the part of a wrapped line between two columns.
	struct RowSpan {
		std::size_t line = 0;  ///< The line.
		std::size_t start = 0; ///< Its first column.
		std::size_t end = 0;   ///< One past its last column (the line's length on its last row).
	};

	/// setText() of a string the caller gives away.
	/// @param utf8 The text, moved in.
	void setOwnedText(std::string utf8);
	/// Replaces the text, unless it is the same, as one undo step that keeps the caret where it can.
	/// @param utf8 The text, without tabs or "\r".
	/// @param owned The string @p utf8 views when the model may take it, or nullptr to copy it.
	void assignText(std::string_view utf8, std::string* owned);
	/// Keeps the colouring states, the widest line, the rows and what moves with the text in step with an edit.
	/// @param change The edit.
	void textChanged(const TextChange& change);
	/// The widest line, in pixels: measured for up to exactWidth lines, else estimated from the longest line's
	/// bytes, then grown by the lines edited since.
	/// @param font The font.
	[[nodiscard]] float widestLine(const Font& font) const;
	/// The widest of some lines in the font last measured with (widestFont_), and which.
	/// @param first The first line.
	/// @param last The last line.
	/// @return Its width (0 if all are empty) and its line (@p first then).
	[[nodiscard]] std::pair<float, std::size_t> widestOf(std::size_t first, std::size_t last) const;
	/// Keeps the measured widest line (up to exactWidth lines) in step with an edit, measuring only the lines it
	/// wrote; forgets it, to be measured again, when the edit shrank the widest line or the text is too large.
	/// @param change The edit.
	void keepWidestMeasured(const TextChange& change);
	/// Whether the text can be edited now: not read-only.
	[[nodiscard]] bool editable() const noexcept { return !readOnly_; }

	/// The height of one line, in pixels.
	[[nodiscard]] float lineHeight() const noexcept;
	/// The gutter's width: the line numbers and the space after them, or a small margin without them.
	[[nodiscard]] float gutterWidth() const noexcept;
	/// Where a column starts on a line, relative to the start of the text.
	/// @param line The line.
	/// @param column The column.
	[[nodiscard]] float columnX(std::size_t line, std::size_t column) const;
	/// The column nearest to an x position on a line.
	/// @param line The line.
	/// @param x Relative to the start of the text.
	[[nodiscard]] std::size_t columnAt(std::size_t line, float x) const;
	/// The text position under a point.
	/// @param point In window units.
	[[nodiscard]] Position positionAt(Vec2 point) const;
	/// How many whole rows fit in the panel.
	[[nodiscard]] std::size_t visibleLines() const noexcept;
	/// Scrolls by an amount, inside the content.
	/// @param delta Pixels right and down.
	/// @return true if the offset changed.
	bool scrollText(Vec2 delta);
	/// Keeps the scroll offset inside the content.
	void clampScroll();
	/// Fires onViewChanged if view() changed since it last did.
	void noteView();
	/// Scrolls so the caret is visible.
	void revealCaret();
	/// The position one code point, or one word, to the left or right.
	/// @param from Where to start.
	/// @param forward true for right.
	/// @param word true to jump a word.
	[[nodiscard]] Position step(Position from, bool forward, bool word) const;
	/// Undoes (or redoes) the newest step.
	/// @param redo true to redo.
	void undo(bool redo);
	/// Cmd+C or Cmd+X: copies the selection to the clipboard.
	/// @param cut true to delete it too.
	void copy(bool cut);
	/// Cmd+V: inserts the clipboard's text.
	void paste();
	/// Selects the word (or run of spaces or symbols) around a position.
	/// @param at The position.
	void selectWord(Position at);
	/// Moves the caret by rows, keeping the x it aims for (Up, Down, Page Up, Page Down).
	/// @param rows Rows down (negative: up).
	/// @param extend true to keep the selection's anchor.
	void moveRows(long rows, bool extend);
	/// Clamps a position to the text.
	/// @param at The position.
	/// @return The nearest position in the text.
	[[nodiscard]] Position clamped(Position at) const noexcept;

	/* Rows (TextEditorView.cpp): with neither wrap nor folds, a row is a line and rows_ is null */

	/// Whether rows differ from lines: wrap or folds are on.
	[[nodiscard]] bool viewActive() const noexcept { return rows_ != nullptr; }
	/// The line and columns of a row.
	/// @param row The row, below rowCount().
	[[nodiscard]] RowSpan rowSpan(std::size_t row) const;
	/// The row a position is on (a folded line's: the fold's shown line).
	/// @param at The position.
	[[nodiscard]] std::size_t rowOf(Position at) const;
	/// Where each row of a line starts, when wrapped: {0} for a line on one row.
	/// @param line The line.
	/// @param starts Gets the columns.
	void lineBreaks(std::size_t line, std::vector<std::size_t>& starts) const;
	/// The width a wrapped row may take, in pixels.
	[[nodiscard]] float wrapWidth() const noexcept;
	/// The rows a line takes when wrapped.
	/// @param line The line.
	[[nodiscard]] std::uint32_t wrappedRows(std::size_t line) const;
	/// Works out every line's rows again (wrap, folds or the width changed), or drops the rows.
	void rebuildRows();
	/// Keeps the rows in step with an edit.
	/// @param change The edit.
	void rowsChanged(const TextChange& change);
	/// Whether a line is hidden in a fold.
	/// @param line The line.
	[[nodiscard]] bool hidden(std::size_t line) const noexcept;
	/// The first line after a line's fold, if it starts one that is folded (else line + 1).
	/// @param line The line.
	[[nodiscard]] std::size_t nextShown(std::size_t line) const noexcept;
	/// Where a position is on its row, relative to the start of the text.
	/// @param at The position.
	[[nodiscard]] float xOnRow(Position at) const;
	/// The position nearest an x on a row.
	/// @param row The row.
	/// @param x Relative to the start of the text.
	[[nodiscard]] Position positionOnRow(std::size_t row, float x) const;
	/// Unfolds the folds that hide a line (the caret went there).
	/// @param line The line.
	void unfoldAround(std::size_t line);
	/// Finds the code point under the mouse and fires onHoverPosition if it changed.
	/// @param point The mouse, or nothing when it left the text.
	void hoverAt(std::optional<Vec2> point);
	/// Moves folds and decorations with an edit, and drops what it removed.
	/// @param change The edit.
	void shiftView(const TextChange& change);

	/* Cursors (TextEditorCursors.cpp) */

	/// Where a position goes after an edit.
	/// @param at The position.
	/// @param change The edit.
	[[nodiscard]] static Position shifted(Position at, const TextChange& change) noexcept;
	/// Runs an edit at the caret and at each extra cursor, as one undo step, then merges cursors that meet.
	/// @param kind The edit.
	/// @param body Edits at caret_ and anchor_ (each cursor in turn is put there).
	void forEachCursor(Edit kind, const std::function<void()>& body);
	/// Moves every extra cursor as a caret move would (arrows), then merges those that meet.
	/// @param move Gives the new selection of one.
	void moveCursors(const std::function<EditorSelection(EditorSelection)>& move);
	/// Sorts the extra cursors, drops those at the caret's place and merges those that overlap.
	void mergeCursors();
	/// Handles the keys of the view: extra cursors, Escape, folding.
	/// @param event The key.
	/// @return Whether it was handled.
	bool viewKey(const KeyEvent& event);
	/// Typing keys with extra cursors: characters, Enter, Tab, Backspace and Delete at each.
	/// @param event The key.
	/// @return Whether it was handled.
	bool cursorsKey(const KeyEvent& event);
	/// The view keys with Command or Control: find next, next occurrence, cursor rows, folding.
	/// @param event The key.
	/// @return Whether it was handled.
	bool commandViewKey(const KeyEvent& event);
	/// Moving keys with extra cursors: arrows, Home and End move each.
	/// @param event The key.
	/// @return Whether it was handled, or std::nullopt if it isn't a moving key.
	std::optional<bool> cursorsMoveKey(const KeyEvent& event);
	/// Editing keys with extra cursors: Enter, Tab, Backspace, Delete and paste at each.
	/// @param event The key.
	/// @return Whether it was handled.
	bool cursorsEditKey(const KeyEvent& event);
	/// The keys that move the caret: arrows, Home, End, Page Up and Page Down.
	/// @param event The key.
	/// @return Whether it was one.
	bool caretKey(const KeyEvent& event);
	/// Up or Down: to the text's start or end with Cmd, else by a row.
	/// @param down Down, not Up.
	/// @param mods The modifiers (Shift extends the selection).
	void verticalKey(bool down, Mods mods);
	/// Left or Right: to the line's end with Cmd, to the selection's end, else by a character or a word.
	/// @param right Right, not Left.
	/// @param mods The modifiers (Shift extends the selection).
	void horizontalKey(bool right, Mods mods);
	/// The keys that edit: Enter, Tab, Backspace and Delete (ignored when not editable).
	/// @param event The key.
	/// @return Whether it was one.
	bool editingKey(const KeyEvent& event);
	/// Tab when editable: indents or outdents the selected lines (Shift, or a selection), else types spaces to
	/// the next tab stop.
	/// @param mods The modifiers.
	void tabKey(Mods mods);
	/// Backspace or Delete: the selection, else the character or word before or after the caret.
	/// @param forward Delete, not Backspace.
	/// @param mods The modifiers (Alt or Control: a word; Cmd with Backspace: to the line's start).
	void deleteKey(bool forward, Mods mods);
	/// The keys with Command or Control: select all, copy, cut, paste, undo and redo.
	/// @param event The key.
	void commandKey(const KeyEvent& event);
	/// Cmd+D: selects the word at the caret, or adds a cursor at the next occurrence of the selection.
	void selectNextOccurrence();
	/// Replaces whole lines, as one edit, and selects a range of the result.
	/// @param first The first line replaced.
	/// @param last The last line replaced (from @p first to it).
	/// @param with The new lines (at least one).
	/// @param anchor The selection's fixed end afterwards.
	/// @param caret Its moving end.
	void replaceLines(std::size_t first, std::size_t last, const std::vector<std::u32string>& with, Position anchor,
	                  Position caret);
	/// Runs a command that scrolls the view: recenter, recenterTop and recenterBottom (the caret's row to the
	/// middle, the top or the bottom of the view).
	/// @param name The command.
	/// @return Whether the name is one.
	bool viewCommand(std::string_view name);
	/// insertLineBefore and insertLineAfter: a new line above or below the caret's, at its indentation, with the
	/// caret on it (nothing in a read-only editor).
	/// @param after Whether below.
	void insertLine(bool after);
	/// A click in the gutter's fold markers (when shown): folds or unfolds the line beside it.
	/// @param x Where, across (window units).
	/// @param line The line clicked.
	/// @return Whether it was on a marker and the line folded or unfolded.
	bool clickFoldMarker(float x, std::size_t line);
	/// A left press in the gutter: a fold marker, a folded line's unfolding, or onGutterClicked.
	/// @param at The position under the press.
	/// @param event The press.
	/// @return Whether the gutter took it.
	bool gutterPress(Position at, const MouseButtonEvent& event);
	/// A left press in the text: counts the clicks, then places the caret, or selects the word or the line.
	/// @param at The position under the press.
	/// @param mods The modifiers (Shift extends the selection).
	void textPress(Position at, Mods mods);
	/// Fires onWordHovered when the word under the mouse changed.
	/// @param point The mouse.
	void hoverWord(Vec2 point);
	/// Runs a command that changes the selected lines: duplicate, delete, move, join, sort, reverse, unique.
	/// @param name The command.
	/// @return Whether the name is one.
	bool lineCommand(std::string_view name);
	/// duplicateLines: the lines again below them, the selection moved with the copy.
	/// @param first The first line.
	/// @param last The last line.
	void duplicateLines(std::size_t first, std::size_t last);
	/// deleteLines: the lines removed, the caret on the line that takes their place.
	/// @param first The first line.
	/// @param last The last line.
	void deleteLines(std::size_t first, std::size_t last);
	/// moveLinesUp and moveLinesDown: the lines swapped with the one above or below (nothing at the text's end).
	/// @param first The first line.
	/// @param last The last line.
	/// @param down Whether down.
	void moveLines(std::size_t first, std::size_t last, bool down);
	/// joinLines: the lines (or this one and the next) made one, each next line's indentation as one space.
	/// @param first The first line.
	/// @param last The last line.
	void joinLines(std::size_t first, std::size_t last);
	/// sortLines, reverseLines and uniqueLines: the lines (all of them if one is selected) rearranged.
	/// @param first The first line.
	/// @param last The last line.
	/// @param how The command's name.
	void rearrangeLines(std::size_t first, std::size_t last, std::string_view how);
	/// A copy of lines.
	/// @param first The first line.
	/// @param last The last line.
	/// @return Their text.
	[[nodiscard]] std::vector<std::u32string> linesIn(std::size_t first, std::size_t last) const;
	/// expandToLine: the selection grown to whole lines (one more line when it already is).
	void expandToLine();
	/// expandToWord: the word at the caret selected, when nothing is.
	void expandToWord();
	/// selectAllOccurrences: a cursor on every occurrence of the selection (or the word at the caret).
	void selectAllOccurrences();
	/// splitIntoLines: a multi-line selection cut into one selection per line.
	void splitIntoLines();
	/// Runs a command that changes the selection's text at each cursor: case conversion and transpose.
	/// @param name The command.
	/// @return Whether the name is one.
	bool textCommand(std::string_view name);
	/// Runs an edit command that keys also reach: undo, redo, cut, copy, paste, selectAll, indentLines,
	/// outdentLines and unfoldAll (TextEditorEditCommands.cpp).
	/// @param name The command.
	/// @return Whether the name is one.
	bool editCommand(std::string_view name);
	/// Cmd+Alt+Up/Down: adds a cursor on the row above or below the outermost one.
	/// @param down true for below.
	void addCursorRow(bool down);
	/// Alt+Shift+drag: one selection per line between two points, between their x positions.
	/// @param from Where the drag started.
	/// @param to Where the pointer is.
	void selectColumn(Vec2 from, Vec2 to);

	/* Find (TextEditorFind.cpp) */

	/// Finds the matches on one line, from a column.
	/// @param line The line.
	/// @param from The first column.
	/// @param cap At most this many.
	/// @param out Gets each match's column and length, in code points.
	void lineMatches(std::size_t line, std::size_t from, std::size_t cap,
	                 std::vector<std::pair<std::size_t, std::size_t>>& out) const;
	/// Whether a match lies in the find scope (setFindInSelection()), or there is none.
	/// @param line Its line.
	/// @param column Its column.
	/// @param length Its length, in code points.
	[[nodiscard]] bool inScope(std::size_t line, std::size_t column, std::size_t length) const noexcept;
	/// Whether some lines are all commented out, and where toggleComment() puts a comment mark.
	/// @param first The first line.
	/// @param last The last line.
	/// @param mark The comment mark.
	/// @return Whether every non-blank line starts with the mark after its indentation, and the smallest
	/// indentation of those lines (SIZE_MAX if all are blank).
	[[nodiscard]] std::pair<bool, std::size_t> commentedAt(std::size_t first, std::size_t last,
	                                                       std::u32string_view mark) const;
	/// A match replaceAll() replaces.
	struct Replacement {
		Position from{};       ///< Its start.
		Position to{};         ///< Its end.
		std::u32string text{}; ///< What replaces it.
	};
	/// Adds the replacements of one line's matches in the find scope, until there are maxMatches.
	/// @param line The line.
	/// @param replacement The replacement, with its group references.
	/// @param out Gets them.
	/// @return false if a replacement could not be expanded.
	bool lineReplacements(std::size_t line, std::string_view replacement, std::vector<Replacement>& out) const;
	/// Keeps visibleMatches_ the matches of the rows drawn.
	/// @param firstLine The first line drawn.
	/// @param lastLine One past the last.
	void findVisibleMatches(std::size_t firstLine, std::size_t lastLine) const;
	/// The bracket next to the caret and its match, when bracket matching is on.
	[[nodiscard]] std::optional<std::pair<Position, Position>> matchingBrackets() const;

	/// Where paint() draws, worked out once per frame.
	struct Layout {
		float lineHeight;  ///< See lineHeight().
		float gutter;      ///< See gutterWidth().
		float textLeft;    ///< Where the text's columns start, scrolled.
		float firstTop;    ///< Where the first row's top is, scrolled.
		float baseline;    ///< From a row's top to its baseline.
		std::size_t first; ///< The first row drawn.
		std::size_t last;  ///< One past the last.
	};
	/// The top of a row, in whole pixels.
	/// @param layout The frame's layout.
	/// @param row The row.
	[[nodiscard]] static float lineTop(const Layout& layout, std::size_t row) noexcept;
	/// Draws one row: its selections, then its text in runs of one colour.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param row Its index.
	void paintLine(Painter& painter, const Font& font, const Layout& layout, RowSpan span, std::size_t row) const;
	/// Draws a row's part of the selection, then of the extra cursors' selections that reach its line.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param row Its index.
	void paintSelections(Painter& painter, const Font& font, const Layout& layout, RowSpan span, std::size_t row) const;
	/// Where a row's spaces get their dots (shown whitespace), those inside the text area.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param shaped Its line, shaped.
	/// @param text Its line.
	/// @param top The row's top.
	/// @return A small square at each space's middle.
	[[nodiscard]] std::vector<Rect> spaceDots(const Layout& layout, RowSpan span, const Font::ShapedText& shaped,
	                                          std::u32string_view text, float top) const;
	/// Draws the selected part of a row, if any of it is.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param row Its index.
	/// @param selection The selection, start first.
	void paintSelection(Painter& painter, const Font& font, const Layout& layout, RowSpan span, std::size_t row,
	                    std::pair<Position, Position> selection) const;
	/// Whether a selection covers any of a row.
	/// @param span The row.
	/// @param selection The selection, start first.
	/// @param lastRow Whether the row is its line's last (its line break can be selected).
	/// @return Whether it does.
	[[nodiscard]] static bool rowSelected(RowSpan span, std::pair<Position, Position> selection, bool lastRow) noexcept;
	/// The columns of a row that a selection covers, one past the row's end for a selected line break.
	/// @param span The row.
	/// @param selection The selection, start first.
	/// @return The first column and one past the last, or std::nullopt if none.
	[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
	selectedColumns(RowSpan span, std::pair<Position, Position> selection) const;
	/// Draws a range of columns of a row as a rectangle, or several where the text's direction changes.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param row Its index.
	/// @param columns The columns, first first; a second past the row's end adds a space's width.
	/// @param color The colour.
	void paintColumns(Painter& painter, const Layout& layout, RowSpan span, std::size_t row,
	                  std::pair<std::size_t, std::size_t> columns, Color color) const;
	/// Draws a range of columns of a row as paintColumns() does, only the bottom of the row.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	/// @param span The row.
	/// @param row Its index.
	/// @param columns The columns, first first; a second past the row's end adds a space's width.
	/// @param color The colour.
	/// @param thickness How much of the row's bottom, in pixels; 0 for all of it; negative for an outline of the whole
	/// row, that many pixels thick.
	void paintColumns(Painter& painter, const Layout& layout, RowSpan span, std::size_t row,
	                  std::pair<std::size_t, std::size_t> columns, Color color, float thickness) const;
	/// Draws the gutter over the text scrolled under it, the line labels, fold markers and gutter icons.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintGutter(Painter& painter, const Font& font, const Layout& layout) const;
	/// Draws a line's fold mark in the gutter: with fold markers, a chevron beside a line that folds or is
	/// folded; without, a short bar beside a folded line.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	/// @param line The line.
	/// @param top Its first row's top, in window units.
	void paintFoldMark(Painter& painter, const Layout& layout, std::size_t line, float top) const;
	/// Draws the caret, when focused.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	void paintFocusedCaret(Painter& painter, const Layout& layout) const;

	/* The minimap: TextEditorMinimap.cpp */

	/// The width the minimap takes from the text (0: none).
	[[nodiscard]] float minimapWidth() const noexcept;
	/// Where the minimap is drawn.
	[[nodiscard]] Rect minimapFrame() const noexcept;
	/// Pixels the minimap is scrolled, when its rows don't fit.
	[[nodiscard]] float minimapOffset() const noexcept;
	/// Draws the minimap, if shown.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	void paintMinimap(Painter& painter, const Layout& layout) const;
	/// Draws the minimap's ground (and, on an opaque editor, the strip right of it up to the editor's edge).
	/// @param painter The painter.
	/// @param map Where the minimap is drawn.
	void paintMinimapBackground(Painter& painter, const Rect& map) const;
	/// Draws one row in the minimap: its ink as one bar, or as runs of its colours.
	/// @param painter The painter.
	/// @param map Where the minimap is drawn.
	/// @param offset Pixels the minimap is scrolled.
	/// @param row The row.
	/// @param span The row's span of its line.
	void paintMinimapRow(Painter& painter, const Rect& map, float offset, std::size_t row, const RowSpan& span) const;
	/// Draws the visible rows' slider (unless it shows only on hover and the pointer is elsewhere).
	/// @param painter The painter.
	/// @param map Where the minimap is drawn.
	/// @param offset Pixels the minimap is scrolled.
	/// @param layout The frame's layout.
	void paintMinimapSlider(Painter& painter, const Rect& map, float offset, const Layout& layout) const;
	/* The scroll bar's marks: TextEditorScrollMarks.cpp */
	/// Draws the scroll bar's marks, if shown.
	/// @param painter The painter.
	void paintScrollMarks(Painter& painter) const;
	/// The lines with a find match (at most maxMatches), found again only when the text or the query changes.
	[[nodiscard]] const std::vector<std::size_t>& matchLines() const;
	/// Colours some lines, as drawn: by the highlighter, or else from the colouring state each line starts with.
	/// @param first The first line.
	/// @param last One past the last.
	/// @param body Called with each line coloured, its colours in colors_; folded lines may be skipped.
	void colorLines(std::size_t first, std::size_t last, const std::function<void(std::size_t)>& body) const;
	/// Starts or ends scrolling by the minimap.
	/// @param position The pointer.
	/// @param pressed true for a press, false for a release.
	/// @return true if the minimap took the event.
	bool minimapPress(Vec2 position, bool pressed);
	/// Scrolls while the minimap is dragged.
	/// @param position The pointer.
	/// @return true if the minimap took the event.
	bool minimapDrag(Vec2 position);
	/// Draws what goes behind the text: background decorations, find matches, brackets, extra selections.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintUnder(Painter& painter, const Font& font, const Layout& layout) const;
	/// Draws the background decorations of the lines shown, those that reach from above too.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	/// @param firstLine The first line shown.
	/// @param lastLine The last line shown.
	void paintDecorationsUnder(Painter& painter, const Layout& layout, std::size_t firstLine,
	                           std::size_t lastLine) const;
	/// Finds the find matches of the lines shown, then draws them.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	/// @param firstLine The first line shown.
	/// @param lastLine The last line shown.
	void paintMatches(Painter& painter, const Layout& layout, std::size_t firstLine, std::size_t lastLine) const;
	/// Draws the brackets matching at the caret, if any.
	/// @param painter The painter.
	/// @param layout The frame's layout.
	void paintBrackets(Painter& painter, const Layout& layout) const;
	/// Draws what goes over the text: squiggles, inline text, guides, extra carets and the composition.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintAbove(Painter& painter, const Font& font, const Layout& layout) const;
	/// The x of a column on its row, relative to the text's start.
	/// @param span The row.
	/// @param column The column.
	/// @return Its x.
	[[nodiscard]] float rowX(RowSpan span, std::size_t column) const;
	/// Draws the indentation guides and the folded lines' ellipses.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintGuides(Painter& painter, const Font& font, const Layout& layout) const;
	/// Draws the squiggle and inline decorations.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintDecorationsAbove(Painter& painter, const Font& font, const Layout& layout) const;
	/// Draws the extra carets and the IME composition.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	void paintCarets(Painter& painter, const Font& font, const Layout& layout) const;
	/// Draws one caret in the caret style.
	/// @param painter The painter.
	/// @param font The font.
	/// @param layout The frame's layout.
	/// @param at Where it is.
	/// @param x Its left, on its row.
	/// @param top Its row's top.
	void paintCaret(Painter& painter, const Font& font, const Layout& layout, Position at, float x, float top) const;
	/// Calls a function for each row drawn that a range of lines shows.
	/// @param layout The frame's layout.
	/// @param from The first line.
	/// @param to The last line.
	/// @param body Gets each row and its span.
	void forRowsOf(const Layout& layout, std::size_t from, std::size_t to,
	               const std::function<void(std::size_t, RowSpan)>& body) const;

	/// The text; shared, as a file buffer may be shown by several editors at once (setModel()).
	std::shared_ptr<TextModel> model_ = std::make_shared<TextModel>();
	TextLines lines_{*model_};          ///< See lines().
	Connection modelConnection_ = 0;    ///< To model_->onChanged.
	Position caret_;                    ///< Where typing happens.
	Position anchor_;                   ///< The selection's other end (== caret_: none).
	float preferredX_ = -1.0f;          ///< The x vertical moves aim for (< 0: the caret's).
	Vec2 scroll_;                       ///< Pixels scrolled right and down.
	bool revealPending_ = false;        ///< The caret was revealed before the editor had a height: arrange() does it.
	bool dragging_ = false;             ///< A button press is selecting text.
	Position hoveredWord_{SIZE_MAX, 0}; ///< Where the word under the pointer starts, for onWordHovered.
	double lastClickTime_ = -1.0;       ///< When the last press happened, for double clicks.
	Position lastClickAt_;              ///< Where it happened.
	int clicks_ = 0;                    ///< Presses in a row at one place (1, 2 or 3).
	bool editing_ = false;              ///< This editor is changing the model: its caret is set by the edit, not moved.
	bool typedNext_ = false;            ///< The next endEdit() ends a keystroke of the person's (markTyped()).
	bool typedNow_ = false;             ///< What onTextChanged reports now is that (takeTyped()).
	bool readOnly_ = false;             ///< See setReadOnly().

	Edit lastEdit_ = Edit::Other;        ///< The edit that made the newest undo step (Other: start a new step).
	mutable std::vector<int> states_{0}; ///< The colouring state each line starts with, for the lines coloured so far.
	std::unique_ptr<EditorHighlighter> highlighter_; ///< See setHighlighter().
	mutable float widest_ = -1.0f;                   ///< See widestLine(); < 0: to work out.
	mutable const Font* widestFont_ = nullptr;       ///< The font widest_ was measured with.
	mutable float widestMeasured_ = -1.0f; ///< The widest line of a text of up to exactWidth lines, kept through edits
	                                       ///< (see keepWidestMeasured()); < 0: to measure.
	mutable std::size_t widestIndex_ = 0;  ///< The line widestMeasured_ is the width of.
	mutable std::vector<Color> colors_;              ///< One line's colours, reused from frame to frame.
	mutable std::vector<std::tuple<std::size_t, float, float>> runs_; ///< One row's colour runs: end, x and width.
	mutable std::vector<std::size_t> breaks_;                         ///< One line's row starts, reused.
	mutable std::u32string label_;                                    ///< One line's gutter label, reused.

	bool wrap_ = false;                         ///< See setWrap().
	std::vector<FoldRange> folds_;              ///< See folds().
	std::vector<FoldRange> givenFolds_;         ///< See offerFolds().
	std::unique_ptr<detail::ViewRows> rows_;    ///< The rows of each line, while wrap or folds are on.
	std::vector<std::uint32_t> wrapRows_;       ///< Each line's wrapped rows (folds aside), while wrapping.
	float rowsWidth_ = -1.0f;                   ///< The width wrapRows_ was worked out for.
	const Font* rowsFont_ = nullptr;            ///< The font it was worked out with.
	std::vector<EditorDecoration> decorations_; ///< See decorations().
	std::size_t decorationSpan_ = 0;            ///< The most lines one decoration spans, to find those drawn.
	std::vector<EditorSelection> cursors_;      ///< See cursors().
	std::vector<EditorSelection>* editedCursors_ = nullptr; ///< In forEachCursor(): every cursor, moved by edits.
	std::size_t activeCursor_ = SIZE_MAX;                   ///< In forEachCursor(): the one being edited (not moved).
	bool columnDragging_ = false;                           ///< Alt+Shift+drag is selecting a column.
	Vec2 columnFrom_;                                       ///< Where it started.
	std::optional<Position> hovered_;                       ///< See onHoverPosition.

	/// The extra cursors before and after an undo step.
	struct CursorStep {
		std::vector<EditorSelection> before; ///< Restored by undo.
		std::vector<EditorSelection> after;  ///< Restored by redo.
	};
	std::vector<CursorStep> undoCursors_;        ///< One per undo step of the model, newest last.
	std::vector<CursorStep> redoCursors_;        ///< One per redo step of the model, newest last.
	std::vector<EditorSelection> cursorsBefore_; ///< The extra cursors when the edit began.
	bool cursorsMerge_ = false;                  ///< The edit joins the newest undo step.
	bool cursorsPending_ = false;                ///< An edit began, and recordCursorStep() hasn't kept it.

	TextPattern find_;                                       ///< The find pattern; invalid: none.
	std::string findText_;                                   ///< Its text.
	PatternOptions findOptions_;                             ///< Its options.
	std::uint64_t findGeneration_ = 0;                       ///< Counts setFind() calls, for the cached matches.
	std::optional<std::pair<Position, Position>> findScope_; ///< See setFindInSelection().
	std::uint64_t findRequest_ = 0;                          ///< The last request findStep() ran.
	/// The matches of the rows drawn last: line, column and length.
	struct VisibleMatch {
		std::size_t line;   ///< The line.
		std::size_t column; ///< The first code point.
		std::size_t length; ///< Code points.
	};
	mutable std::vector<VisibleMatch> visibleMatches_;               ///< See VisibleMatch.
	mutable std::vector<std::pair<std::size_t, std::size_t>> found_; ///< One line's matches, reused.
	mutable std::string subject_;                                    ///< One line in UTF-8, reused.
	/// What visibleMatches_ was found for: the model's version, the lines and findGeneration_.
	mutable std::array<std::uint64_t, 4> matchesKey_{};
	bool brackets_ = false;           ///< See setBracketMatching().
	bool bracketUnderline_ = false;   ///< See setBracketUnderline().
	bool guides_ = false;             ///< See setIndentGuides().
	bool whitespace_ = false;         ///< See setVisibleWhitespace().
	bool foldMarkers_ = false;        ///< See setFoldMarkers().
	std::size_t tabSize_ = 4;         ///< See setTabSize().
	std::vector<std::size_t> rulers_; ///< See setRulers().
	std::u32string composition_;      ///< See setComposition().
	bool minimap_ = false;            ///< See setMinimap().
	bool minimapDragging_ = false;    ///< A press on the minimap is scrolling.
	bool minimapText_ = false;        ///< See setMinimapText().
	float minimapSize_ = minimapSize; ///< See setMinimapSize().
	bool minimapViewportOnHover_ = false; ///< See setMinimapViewportOnHover().
	bool minimapHovered_ = false;     ///< The pointer is over the minimap.
	bool scrollMarks_ = false;        ///< See setScrollMarks().
	mutable std::vector<std::size_t> matchLines_;     ///< See matchLines().
	mutable std::array<std::uint64_t, 2> matchLinesKey_{}; ///< What matchLines_ was found for: the version, findGeneration_.
	mutable bool matchLinesFound_ = false;            ///< matchLines_ was found at least once.
	bool matchOutline_ = false;       ///< See setMatchOutline().
	CaretStyle caretStyle_ = CaretStyle::Line; ///< See setCaretStyle().
	View lastView_;                            ///< What onViewChanged last told.

	std::shared_ptr<const Font> font_;    ///< nullptr: the window's default.
	bool lineNumbers_ = false;            ///< See setLineNumbers().
	std::vector<std::size_t> lineLabels_; ///< See setLineLabels().
	std::size_t largestLabel_ = 0;        ///< The largest of lineLabels_, for the gutter's width.
	Color textColor_;                     ///< See setTextColor().
	Color lineNumberColor_;               ///< See setLineNumberColor().
	Color activeLineNumberColor_;         ///< See setActiveLineNumberColor().
	Color lineColor_;                     ///< See setLineColor().
	Color selectionColor_;                ///< See setSelectionColor().
	Color caretColor_;                    ///< See setCaretColor().
	Color guideColor_;                    ///< See setGuideColor().
	Color matchColor_;                    ///< See setMatchColor().
	Color bracketColor_;                  ///< See setBracketColor().
};

} // namespace affresco
