#pragma once

/// @file
/// html::Builder: makes the elements of one reading of a window (PageReader), split by what they show: labels, fields,
/// lists and drawings. Private to the module.

#include "affresco/html/PageReader.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Panel.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace affresco {
class ImageView;
class Label;
class ListView;
class PathView;
class Slider;
class TableView;
class Tabs;
class TextArea;
class TextEditor;
class Toggle;
struct ListItem;
} // namespace affresco

namespace affresco::html {

/// What an element's id stands for.
struct PartKey {
	const Panel* panel = nullptr;            ///< The panel.
	Target::Kind kind = Target::Kind::Panel; ///< What of it.
	std::uint64_t index = 0;                 ///< Which: a place, or a hash of an item's id.
	std::uint64_t cell = 0;                  ///< Which column, or which copy of an id used twice.

	/// Equal when every field is.
	bool operator==(const PartKey&) const = default;
};

/// Hashes a PartKey.
struct PartHash {
	/// The hash of a key.
	/// @param key The key.
	/// @return It.
	[[nodiscard]] std::size_t operator()(const PartKey& key) const noexcept {
		std::uint64_t hash = std::hash<const void*>{}(key.panel);
		for(const std::uint64_t part : {static_cast<std::uint64_t>(key.kind), key.index, key.cell})
			hash = (hash ^ part) * 0x100000001b3U ^ (hash >> 29U);
		return static_cast<std::size_t>(hash);
	}
};

/// What a reader keeps from one reading to the next: the ids it gave.
struct Ids {
	std::unordered_map<PartKey, std::uint64_t, PartHash> given;  ///< The id of each part.
	std::unordered_map<std::uint64_t, Target> targets;           ///< What each element of the last page stands for.
	std::uint64_t next = 1;                                      ///< The next id.
	std::unordered_map<const unsigned char*, std::string> faces; ///< The name each font file got.
	bool characters = false; ///< Whether to gather what each font writes (FontFace::characters).
};

/// Whether an editor is shown as a field of the page: one without line numbers, for prose (a message, a note). One with
/// them is for code, whose colours and columns only the engine draws.
/// @param panel The panel.
/// @return true if it is such an editor.
[[nodiscard]] bool isTextField(const Panel& panel);

/// A panel as input reaches it: a page is read from a window that isn't const.
/// @param panel The panel.
/// @return It.
[[nodiscard]] inline Panel* changeable(const Panel& panel) noexcept {
	return const_cast<Panel*>(&panel); // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

/// A font as styles name it.
struct FontStyles {
	std::string families; ///< font-family: the names of its files, then the system's.
	std::string size;     ///< font-size.
	std::string line;     ///< line-height.
};

/// Makes the elements of a page.
class Builder {
public:
	/// A builder of one page.
	/// @param window The window, laid out.
	/// @param ids The ids given so far.
	/// @param page The page: its fonts and pictures are added as they are met.
	Builder(Window& window, Ids& ids, Page& page);

	/// The element of a panel, with what is inside it.
	/// @param panel The panel.
	/// @param inside Whether it is inside a button or a text, where only spans may be.
	/// @return It, not placed yet.
	[[nodiscard]] Element panel(const Panel& panel, bool inside);
	/// Places an element where its panel is in the window, over everything before it (an overlay).
	/// @param element The element.
	/// @param frame Its frame.
	static void placeAt(Element& element, const Rect& frame);
	/// The id of the element of a panel, if this page has it.
	/// @param panel The panel.
	/// @return It, or 0.
	[[nodiscard]] std::uint64_t idOf(const Panel* panel) const;

	/// The id of a part, the same as in the last page.
	/// @param key The part. A key met twice in a page counts on: an item's id may be used twice.
	/// @param target What the element stands for.
	/// @return It.
	std::uint64_t id(PartKey key, const Target& target);
	/// What each element stands for, and what each font writes into its page's fonts: the page is made.
	/// @return The targets; the builder has none left.
	[[nodiscard]] std::unordered_map<std::uint64_t, Target> finish();
	/// An element of a part.
	/// @param tag Its tag.
	/// @param panel The panel.
	/// @param kind What of it.
	/// @param index Which.
	/// @param cell Which column.
	/// @return It.
	Element part(Tag tag, const Panel& panel, Target::Kind kind, std::size_t index, std::size_t cell = 0);
	/// Gives an element a font.
	/// @param element The element.
	/// @param font The font.
	/// @param base The font it has already from what it is in, or nullptr.
	/// @return Its look.
	const FontStyles& setFont(Element& element, const Font& font, const Font* base = nullptr);
	/// A font's look, its files added to the page.
	/// @param font The font.
	/// @return It.
	const FontStyles& styles(const Font& font);
	/// Notes that a text is written in a font (FontFace::characters).
	/// @param font The font.
	/// @param text The text.
	void write(const Font& font, std::u32string_view text);
	/// Notes a picture the page shows.
	/// @param bitmap The picture.
	/// @return Its name for Attribute::Image.
	std::string picture(const std::shared_ptr<const Bitmap>& bitmap);

	/// Draws what a panel paints itself as shapes, in the space of the panel.
	/// @param panel The panel.
	/// @param element Where the drawings go, first.
	/// @return false when it is too much for shapes: nothing was added.
	bool draw(const Panel& panel, Element& element);
	/// Draws what a panel paints over its children, after them: its scroll bars, a playhead.
	/// @param panel The panel.
	/// @param element Where the drawings go, last.
	void drawOver(const Panel& panel, Element& element);

private:
	/// A box's look: background, corners, border, shadow, opacity, transform, cursor.
	/// @param panel The panel.
	/// @param element Its element.
	static void look(const Panel& panel, Element& element);
	/// What assistive technology reads of a panel: its role, name, description and states; and its tooltip.
	/// @param panel The panel.
	/// @param element Its element.
	static void meaning(const Panel& panel, Element& element);
	/// What assistive technology reads of a panel's state.
	/// @param state The state.
	/// @param role The panel's role.
	/// @param attributes Its element's.
	static void states(const AccessibleState& state, std::string_view role, Values<Attribute>& attributes);
	/// Fills an element with what its panel shows by itself, by its type.
	/// @param panel The panel.
	/// @param element Its element.
	/// @return Whether it is a drawing, which may have more to draw over its children (drawOver()).
	bool contents(const Panel& panel, Element& element);
	/// Puts a panel's children in its element, where the engine placed them.
	/// @param panel The panel.
	/// @param element Its element.
	/// @param inside Whether only spans may be in it.
	void children(const Panel& panel, Element& element, bool inside);
	/// Puts what is in a panel whose element can hold nothing (a field, a text) beside that element, over it.
	/// @param panel The panel.
	/// @param element The element that has its element.
	/// @param start Where that element's content starts, in window units.
	/// @param inside Whether only spans may be in it.
	void over(const Panel& panel, Element& element, Vec2 start, bool inside);
	/// Makes an element scroll as its panel does.
	/// @param panel The panel, scrollable.
	/// @param element Its element.
	/// @param end Where the last child ends, from the content's start.
	/// @param flows Whether the children are in the flow.
	void scrolling(const Panel& panel, Element& element, Vec2 end, bool flows);

	/// An empty box where a scrolled content ends, which the browser scrolls to.
	/// @param panel The panel that scrolls.
	/// @param tag A tag that may be in its element.
	/// @param end Where the content ends.
	/// @return It.
	Element contentEnd(const Panel& panel, Tag tag, Vec2 end);

	/// Fills the element of a label. @param label The label. @param element Its element.
	void fill(const Label& label, Element& element);
	/// Fills it with its runs. @param label The label. @param element Its element.
	void fillRuns(const Label& label, Element& element);
	/// The element of one of its runs. @param label The label. @param index The run. @return It, without a text if the
	/// run shows nothing.
	Element run(const Label& label, std::size_t index);
	/// Fills the element of a line of text to type in. @param field The field. @param element Its element.
	void fill(const TextArea& field, Element& element);
	/// Fills the element of a text of several lines. @param editor The editor. @param element Its element.
	void fill(const TextEditor& editor, Element& element);
	/// Fills the element of a switch. @param toggle The switch. @param element Its element.
	static void fill(const Toggle& toggle, Element& element);
	/// Fills the element of a slider. @param slider The slider. @param element Its element.
	static void fill(const Slider& slider, Element& element);
	/// Fills the element of a picture. @param image The picture. @param element Its element.
	void fill(const ImageView& image, Element& element);
	/// Fills the element of a path. @param path The path. @param element Its element.
	void fill(const PathView& path, Element& element);
	/// Fills the element of a strip of tabs. @param tabs The strip. @param element Its element.
	void fill(const Tabs& tabs, Element& element);
	/// Fills the element of a list, a tree or a table. @param list The list. @param element Its element.
	void fill(const ListView& list, Element& element);
	/// Adds a list's rows around those in view. @param list The list. @param element Its element.
	void addRows(const ListView& list, Element& element);
	/// A row of a list. @param list The list. @param row The row. @param tag Its tag. @return Its element.
	Element row(const ListView& list, std::size_t row, Tag tag);
	/// Adds a table's cells to one of its rows. @param table The table. @param item The item. @param row The row.
	/// @param element The row's element.
	void addCells(const TableView& table, const ListItem& item, std::size_t row, Element& element);
	/// A table's header. @param table The table. @return Its element.
	Element header(const TableView& table);
	/// Adds a text in one line to a row. @param list The list. @param item The item. @param row The row's element.
	/// @param left Where the text starts, from the row's left.
	void addItem(const ListView& list, const ListItem& item, Element& row, float left);
	/// Fills the element of a part that is drawn. @param panel The part. @param element Its element.
	/// @param how How it is shown (report()).
	/// @return Whether it is drawn, rather than a box with its name.
	bool fillDrawn(const Panel& panel, Element& element, const PartReport& how);

	Window& window_;                                                        ///< The window.
	Ids& ids_;                                                              ///< See Ids.
	Page& page_;                                                            ///< The page being made.
	std::unordered_map<std::uint64_t, Target> targets_;                     ///< This page's.
	std::unordered_map<std::uint64_t, FontStyles> fonts_;                   ///< By Font::id().
	std::unordered_map<std::string, std::unordered_set<char32_t>> written_; ///< What is written, by font-family.
	std::unordered_set<std::uint64_t> pictures_;                            ///< The pictures in Page::images.
};

} // namespace affresco::html
