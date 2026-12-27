#pragma once

/// @file
/// html::PageReader: reads a window's laid-out panels as a Page; html::fidelityOf(): what each part becomes.

#include "affresco/html/Page.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace affresco {
class Panel;
class Window;
} // namespace affresco

namespace affresco::html {

/// How a part of an app is shown in a page.
enum class Fidelity : std::uint8_t {
	Element,    ///< As elements of the page: read, found, pressed and typed in as any page.
	Simplified, ///< As elements, without some of its look or of its gestures.
	Drawn,      ///< As a drawing of its own (shapes), pressed and typed in through its engine.
	Boxed,      ///< As a box with its name: it is drawn by the graphics card.
};

/// How a panel is shown, and why, when it isn't as elements.
struct PartReport {
	Fidelity fidelity = Fidelity::Element; ///< How it is shown.
	std::string_view what;                 ///< What it is ("a code editor"), or empty.
	std::string_view lost;                 ///< What the page leaves out, or empty.
};

/// Says how a page shows a panel (not what is inside it).
/// @param panel The panel.
/// @return The report.
[[nodiscard]] PartReport report(const Panel& panel);

/// What an element of a page stands for in its window.
struct Target {
	/// What of the panel it is.
	enum class Kind : std::uint8_t {
		Panel,  ///< The panel itself.
		Row,    ///< A row of a list, a tree or a table (@ref index).
		Cell,   ///< A cell of the row, its column (@ref cell).
		Header, ///< A table's column header (@ref index).
		Tab,    ///< A tab of a strip (@ref index).
		Run,    ///< A run of a label's text (@ref index).
		Other,  ///< Something that takes no input of its own: input goes to the panel.
	};

	affresco::Panel* panel = nullptr; ///< The panel; nullptr for none.
	Kind kind = Kind::Panel;          ///< What of it.
	std::size_t index = 0;            ///< Which.
	std::size_t cell = 0;             ///< Which column.
};

/// Reads a window as a page, again after each change, giving each part the same id each time.
///
/// Every visible part is there, also what scrolling hides: the page scrolls by itself. Rows of long lists that draw
/// their own rows are there around those in view (@ref rowsAround). Main thread only; the window must outlive it.
class PageReader {
public:
	/// A reader of a window.
	/// @param window The window.
	explicit PageReader(Window& window);
	/// Frees what it knows.
	~PageReader();
	PageReader(const PageReader&) = delete;            ///< One window, one reader.
	PageReader& operator=(const PageReader&) = delete; ///< One window, one reader.

	/// Lays the window out and reads it.
	/// @param characters Whether to gather what each font writes too (FontFace::characters), for a file.
	/// @return The page.
	[[nodiscard]] Page read(bool characters = false);
	/// What an element of the last page stands for.
	/// @param id The element's id.
	/// @return It; without a panel when no element has the id, or when its panel has left the window since.
	[[nodiscard]] Target target(std::uint64_t id) const;

	/// How many rows a list that draws its own rows has in the page on each side of those in view.
	static constexpr std::size_t rowsAround = 200;
	/// How many shapes a part's drawing may have: past it, the part is a box with its name.
	static constexpr std::size_t shapesAtMost = 6000;

private:
	struct State;                  ///< The ids and the fonts; defined in PageReader.cpp.
	std::unique_ptr<State> state_; ///< Never null.
};

} // namespace affresco::html
