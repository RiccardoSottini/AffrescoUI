#pragma once

/// @file
/// ListView: a virtualised list of rows with selection, keyboard navigation and type-to-find, the base of the
/// tree and the table.

#include "affresco/render/Panel.hpp"
#include "affresco/render/RowWindow.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

class Font;

/// One item of a list, a tree or a table.
struct ListItem {
	std::string id;                 ///< What names it in the selection and in signals; unique within the list.
	std::vector<std::string> cells; ///< Its text, UTF-8: the label first; a table has one per column.
	std::uint32_t depth = 0;        ///< Its level in a tree: 0 for a root.
	std::size_t end = 0;     ///< One past its last descendant, in the model's order (its own index + 1 for none).
	bool expandable = false; ///< Has children, or may get them: a tree shows a chevron.
	std::string icon = {};   ///< A glyph drawn before the label, by name (Font::codepointNamed()), or empty.
	std::optional<Color> iconColor = {}; ///< The icon's colour; the text's if not set.
	/// Parts of the label drawn highlighted, each its first character and how many (codepoints): a search's
	/// matches.
	std::vector<std::pair<std::uint32_t, std::uint32_t>> marks = {};

	/// Equal when every field is.
	bool operator==(const ListItem&) const = default;
};

/// Where the items of a list come from: the seam a data model plugs into. A tree's items are in pre-order, each
/// with its depth and the end of its subtree.
class ItemModel {
public:
	/// Destroys the model.
	virtual ~ItemModel() = default;
	/// How many items.
	[[nodiscard]] virtual std::size_t size() const noexcept = 0;
	/// One item.
	/// @param index Less than size().
	[[nodiscard]] virtual const ListItem& item(std::size_t index) const noexcept = 0;
};

/// A model that holds its items.
class ItemList : public ItemModel {
public:
	/// A model of these items.
	/// @param items In order; a tree's in pre-order.
	explicit ItemList(std::vector<ListItem> items) : items_(std::move(items)) {}
	[[nodiscard]] std::size_t size() const noexcept override { return items_.size(); }
	[[nodiscard]] const ListItem& item(std::size_t index) const noexcept override { return items_[index]; }

private:
	std::vector<ListItem> items_; ///< The items.
};

/// How many items the user can select.
enum class SelectionMode : std::uint8_t {
	None,     ///< None; the cursor still moves and Enter opens.
	Single,   ///< One at a time.
	Multiple, ///< Any: Cmd or Ctrl adds or removes one, Shift selects a range.
};

/// Where something dragged over a list would land, relative to a row.
enum class DropPlace : std::uint8_t {
	Before, ///< Above the row.
	Inside, ///< Into it (a tree's item).
	After,  ///< Below the row.
};

/// A place something dragged over a list would land.
struct DropTarget {
	std::size_t row = 0;                ///< The row, or the number of rows past the last.
	DropPlace place = DropPlace::After; ///< Where, relative to it.

	/// Equal when both fields are.
	bool operator==(const DropTarget&) const = default;
};

/// A list of rows of which only those in view are laid out and drawn, so it holds a million items as easily
/// as ten. The items come from a ItemModel; the selection is given (setSelection()) and the list reports what the user
/// does (onSelectionChanged, onOpened), so it always shows its owner's state.
///
/// A click selects; with SelectionMode::Multiple, Cmd or Ctrl toggles a row and Shift selects from the anchor. The
/// keyboard moves the cursor (Up, Down, Page Up, Page Down, Home, End; Shift extends), Enter or a double click opens,
/// and typing jumps to the next row whose label starts with what was typed in the last second.
class ListView : public Panel {
public:
	/// An empty list with the default look.
	ListView();

	/// Sets the items. The selection and the cursor keep the items whose ids are still there.
	/// @param model The items, or nullptr for none.
	void setModel(std::shared_ptr<const ItemModel> model);
	/// The items.
	[[nodiscard]] const std::shared_ptr<const ItemModel>& model() const noexcept { return model_; }
	/// Sets how many items the user can select; selected items beyond that stay selected until the next change.
	/// @param mode The mode.
	void setSelectionMode(SelectionMode mode) noexcept { selectionMode_ = mode; }
	/// How many items the user can select.
	[[nodiscard]] SelectionMode selectionMode() const noexcept { return selectionMode_; }
	/// Sets the selection, without firing onSelectionChanged.
	/// @param ids The selected items' ids.
	void setSelection(std::vector<std::string> ids);
	/// The selected items' ids, sorted.
	[[nodiscard]] const std::vector<std::string>& selection() const noexcept { return selection_; }
	/// Whether an item is selected.
	/// @param id Its id.
	[[nodiscard]] bool isSelected(std::string_view id) const noexcept;
	/// Sets every row's height.
	/// @param height In pixels; at least 1.
	void setRowHeight(float height);
	/// Sets the font of the rows.
	/// @param font The font, or nullptr for the window's default.
	void setFont(std::shared_ptr<const Font> font);
	/// Sets the colours.
	/// @param text The rows' text.
	/// @param selectedText A selected row's text.
	/// @param selectedBackground A selected row's background.
	/// @param accent The cursor's outline, the drop indicator and a tree's guides.
	void setColors(Color text, Color selectedText, Color selectedBackground, Color accent);

	/// Every row's height, in pixels.
	[[nodiscard]] float rowHeight() const noexcept { return rowHeight_; }
	/// The font the rows use: setFont()'s, or the window's default.
	[[nodiscard]] const Font* font() const noexcept;
	/// The rows' text colour.
	[[nodiscard]] Color textColor() const noexcept { return text_; }
	/// A selected row's text colour.
	[[nodiscard]] Color selectedTextColor() const noexcept { return selectedText_; }
	/// A selected row's background.
	[[nodiscard]] Color selectedBackground() const noexcept { return selectedBackground_; }
	/// The colour of the cursor's outline, the drop indicator, a tree's guides and a table's lines.
	[[nodiscard]] Color accent() const noexcept { return accent_; }

	/// How many rows are shown, scrolled into view or not.
	[[nodiscard]] std::size_t rowCount() const noexcept { return rows_.size(); }
	/// The item a row shows.
	/// @param row Less than rowCount().
	[[nodiscard]] std::size_t itemAt(std::size_t row) const noexcept { return rows_[row]; }
	/// The row under a point.
	/// @param position In window units.
	/// @return The row, or rowCount() for none.
	[[nodiscard]] std::size_t rowAt(Vec2 position) const noexcept;
	/// Where a row is drawn, scrolled, whole even where the list's edges cut it: its width is the list's.
	/// @param row Less than rowCount().
	/// @return Its rectangle, in the space of frame().
	[[nodiscard]] Rect rowRect(std::size_t row) const noexcept;
	/// The row that shows an item.
	/// @param item The item's index in the model.
	/// @return The row, or rowCount() when the item isn't shown (e.g. inside a collapsed folder).
	[[nodiscard]] virtual std::size_t rowOf(std::size_t item) const noexcept;
	/// The cursor: the item the keyboard acts on.
	/// @return Its index in the model, or the model's size for none.
	// NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method): public API; Panel::cursor() is the mouse cursor
	[[nodiscard]] std::size_t cursor() const noexcept { return cursor_; }
	/// How far the rows are scrolled, in pixels.
	[[nodiscard]] float scrollPosition() const noexcept { return scroll_; }
	/// Scrolls so a row is fully in view.
	/// @param row The row.
	void scrollToRow(std::size_t row);
	/// Where something dropped at a point would land.
	/// @param position In window units.
	[[nodiscard]] DropTarget dropTargetAt(Vec2 position) const noexcept;
	/// Shows where something dragged over the list would land.
	/// @param target A target from dropTargetAt(), or std::nullopt to hide it.
	void showDropIndicator(std::optional<DropTarget> target);

	/// A press selects a row.
	/// @return true.
	[[nodiscard]] bool takesPress() const noexcept override { return true; }
	/// Its role when none was given.
	/// @return "listbox".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "listbox"; }
	/// Adds an element for each row in view, and for some past its edges.
	/// @param node The element.
	void describeElement(AccessibleNode& node) const override;
	[[nodiscard]] std::optional<Rect> partRect(const AccessiblePart& part) const override;
	bool actOnPart(const AccessiblePart& part, AccessibleAction action) override;

	Signal<const std::vector<std::string>&> onSelectionChanged; ///< The user changed the selection (the ids, sorted).
	Signal<const std::string&> onOpened; ///< The user pressed Enter on an item or double-clicked it (its id).
	[[nodiscard]] std::optional<ScrollBar> scrollBar(ScrollBar::Axis axis) const override;

protected:
	void arrange() override;
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	void keyEvent(const KeyEvent& event) override;
	void charEvent(const CharEvent& event) override;
	/// Repaints: the cursor's outline shows only while the list has the focus.
	/// @param focused Whether it gained the focus.
	void focusEvent(bool focused) override;
	bool scrollContent(Vec2 delta) override;
	/// Whether its rows go past its edges.
	/// @param horizontal Whether along x: they never do.
	/// @return true if they do.
	[[nodiscard]] bool pans(bool horizontal) const noexcept override {
		return !horizontal && window_.total() > viewport();
	}
	void paint(Painter& painter) const override;

	/// Fills the rows from the model: every item, in order. A tree skips collapsed subtrees, a table sorts.
	/// @param rows Empty; gets the items' indices.
	virtual void buildRows(std::vector<std::size_t>& rows);
	/// Draws a row's content over its background.
	/// @param painter Where.
	/// @param font The font.
	/// @param row The row.
	/// @param area Its rectangle.
	/// @param color Its text colour.
	virtual void paintRow(Painter& painter, const Font& font, std::size_t row, const Rect& area, Color color) const;
	/// Handles a key before the list does (a tree's Left and Right).
	/// @param event The key.
	/// @return Whether it was handled.
	virtual bool rowKey(const KeyEvent& event);
	/// Handles a press on a row before it selects (a tree's chevron).
	/// @param row The row.
	/// @param position In window units.
	/// @return Whether it was handled.
	virtual bool rowPress(std::size_t row, Vec2 position);
	/// Draws over the rows, under the drop indicator and the scroll bar (a table's header, a tree's sticky
	/// rows).
	/// @param painter Where.
	/// @param font The font.
	virtual void paintOverlay(Painter& painter, const Font& font) const;
	/// Called when the rows in view or their scroll position may have changed, after their text was decoded.
	virtual void viewChanged() {}
	/// Whether a drop can land inside a row, not only between rows.
	[[nodiscard]] virtual bool dropsInside() const noexcept { return false; }
	/// Adds what a subclass's rows have to a row's element: a tree's level and whether it is open, a table's cells.
	/// @param row The row.
	/// @param element The row's element, with its id, name, bounds, state and place among the rows.
	virtual void describeRow(std::size_t row, AccessibleNode& element) const {
		static_cast<void>(row);
		static_cast<void>(element);
	}
	/// The height above the rows a subclass draws in (a table's header).
	[[nodiscard]] virtual float headerHeight() const noexcept { return 0.0f; }
	/// How many cells of each item the rows draw: 1, or a table's columns.
	[[nodiscard]] virtual std::size_t shownCells() const noexcept { return 1; }

	/// Rebuilds the rows (buildRows()), keeping the cursor, and lays out again.
	/// @param anchored Whether the item at the top of the view stays there (scroll anchoring), once scrolled; else the
	/// scroll position stays.
	void rebuildRows(bool anchored = true);
	/// Where each row sits.
	[[nodiscard]] const RowWindow& rowWindow() const noexcept { return window_; }
	/// A visible row's cell, decoded for drawing.
	/// @param row The row, within the rows drawn.
	/// @param cell The cell.
	/// @return Its text, or empty for a row not decoded yet.
	[[nodiscard]] std::u32string_view shownText(std::size_t row, std::size_t cell) const noexcept;
	/// Moves the cursor to a row and selects as a click would.
	/// @param row The row.
	/// @param mods The modifier keys held.
	void moveCursor(std::size_t row, Mods mods);
	/// Draws an item's icon, if it has one its font can draw, at the start of its label.
	/// @param painter Where.
	/// @param font The font.
	/// @param item The item.
	/// @param origin The label's start: left edge and baseline.
	/// @param color The text's colour, for an icon without its own.
	/// @return How far the label moves right for it: 0 without an icon.
	[[nodiscard]] float paintIcon(Painter& painter, const Font& font, const ListItem& item, Vec2 origin,
	                              Color color) const;
	/// Highlights the parts of a label an item marks, behind its text.
	/// @param painter Where.
	/// @param font The font.
	/// @param item The item.
	/// @param label The label as shown.
	/// @param left Where the label starts.
	/// @param area The row.
	void paintMarks(Painter& painter, const Font& font, const ListItem& item, std::u32string_view label, float left,
	                const Rect& area) const;
	/// The left padding of a row's text.
	[[nodiscard]] static constexpr float padding() noexcept { return 8.0f; }

	/// The row of an item, by its id.
	/// @param id The id.
	/// @return The row, or rowCount() when no row shows it.
	[[nodiscard]] std::size_t rowOfId(std::string_view id) const noexcept;

	std::vector<std::size_t> rows_; ///< The items shown, in order: see itemAt().

private:
	/// Rebuilds the rows and scrolls so an item sits where it was.
	/// @param item The item at the top of the view, or past the model's end to keep the scroll position.
	/// @param offset How far the view's top was below the item's top.
	void rebuildRowsKeeping(std::size_t item, float offset);
	/// Decodes the text of the rows in view, plus a margin, when they changed.
	void decodeShown();
	/// Clamps the scroll position to the rows.
	void clampScroll() noexcept;
	/// Replaces the selection and fires onSelectionChanged when it changed.
	/// @param ids The new selection, any order.
	void changeSelection(std::vector<std::string> ids);
	/// Selects the rows from the anchor to a row.
	/// @param row The row.
	void selectRange(std::size_t row);
	/// Finds the next row whose label starts with the typed text.
	/// @param from The first row to look at.
	/// @return The row, or rowCount().
	[[nodiscard]] std::size_t findTyped(std::size_t from) const noexcept;
	/// The height of the viewport the rows scroll in.
	[[nodiscard]] float viewport() const noexcept;
	/// Draws the drop indicator.
	/// @param painter Where.
	void paintOverRows(Painter& painter) const;

	std::shared_ptr<const ItemModel> model_;              ///< See model().
	RowWindow window_;                                    ///< Where each row sits.
	SelectionMode selectionMode_ = SelectionMode::Single; ///< See setSelectionMode().
	std::vector<std::string> selection_;                  ///< See selection().
	std::size_t cursor_ = 0;                              ///< See cursor().
	std::size_t anchor_ = 0;                              ///< Where a Shift range starts: an item index.
	float rowHeight_ = 24.0f;                             ///< See setRowHeight().
	std::shared_ptr<const Font> font_;                    ///< See setFont().
	Color text_ = colors::black;                          ///< See setColors().
	Color selectedText_ = colors::white;                  ///< See setColors().
	Color selectedBackground_ = colors::accent;           ///< See setColors().
	Color accent_ = colors::accent;                       ///< See setColors().
	float scroll_ = 0.0f;                                 ///< See scrollPosition().
	RowRange decoded_;                                    ///< The rows whose text shown_ holds.
	std::vector<std::u32string> shown_;                   ///< Their cells, shownCells() per row.
	std::optional<DropTarget> dropIndicator_;             ///< See showDropIndicator().
	std::string typed_;                                   ///< What type-to-find has, UTF-8.
	double typedAt_ = -1.0;                               ///< When the last character was typed, on the window's clock.
	std::size_t lastPressRow_ = 0;                        ///< The row of the last press, for double clicks.
	double lastPress_ = -1.0;                             ///< When it was, on the window's clock.
};

} // namespace affresco
