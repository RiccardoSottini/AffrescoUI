#pragma once

/// @file
/// platform::PageField: the text field with the focus, kept the same as a real one of the page's: what the page's holds
/// and selects, and what an edit of it does to the engine's. The page's field is edited by whatever edits one there (a
/// keyboard, a correction, dictation, an input method, a password manager), and the edit reaches the engine's as the
/// keys, characters and pastes that would have made it, so the field's own rules decide what comes of it. Nothing here
/// needs a browser.

#include "affresco/render/Input.hpp"
#include "affresco/render/TextModel.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

class Panel;
class TextArea;
class TextEditor;
class Window;

namespace platform {

/// The text field of a window that has the focus, for a page. Main thread only.
class PageField {
public:
	/// What the page's field should hold. A secret is dots, as many as it has characters.
	struct View {
		std::string text;     ///< Its text, UTF-8. Of a long text only the lines around the caret.
		std::size_t from = 0; ///< Where its selection starts, in UTF-16 units, as a page counts.
		std::size_t to = 0;   ///< Where it ends; the caret when they are equal.

		/// Equal when every field is.
		bool operator==(const View&) const = default;
	};

	/// No field yet.
	/// @param window The window; it outlives this object.
	explicit PageField(Window& window) noexcept : window_(&window) {}

	/// Follows the panel with the focus.
	/// @return Whether it is a text field the page can hold (isPageField()).
	bool follow();
	/// What the page's field should hold now. It is taken to hold it from then on.
	/// @return The view.
	[[nodiscard]] View view();

	/// The page's field was edited: does the same to the panel.
	/// @param utf8 What it holds.
	/// @param caret Where its selection ends, in UTF-16 units.
	void edited(std::string_view utf8, std::size_t caret);
	/// The page's field selects something else.
	/// @param from Where the selection starts, in UTF-16 units.
	/// @param to Where it ends.
	void selected(std::size_t from, std::size_t to);
	/// Undoes or redoes, as its shortcut does.
	/// @param redo Whether to redo.
	void undo(bool redo);

private:
	/// Whether the panel followed is still the one with the focus.
	[[nodiscard]] bool isHere() const noexcept;
	/// Replaces a part of a line of text.
	/// @param from Where the part starts, in characters of held_.
	/// @param after What the page's field holds.
	void replaceInArea(std::size_t from, std::u32string_view after);
	/// Replaces a part of an editor's text.
	/// @param from Where the part starts, in characters of held_.
	/// @param to Where it ends.
	/// @param text What takes its place.
	void replaceInEditor(std::size_t from, std::size_t to, std::u32string_view text);
	/// Types a text, or pastes one that is long or of several lines.
	/// @param text The text.
	void enter(std::u32string_view text);
	/// Presses and lets go of a key.
	/// @param key The key.
	/// @param times How many times.
	void press(Key key, std::size_t times = 1);
	/// A place in the editor's text.
	/// @param offset In characters of held_.
	/// @return It.
	[[nodiscard]] TextPosition placeOf(std::size_t offset) const noexcept;
	/// Holds the lines of an editor around its caret.
	/// @param editor The editor.
	/// @return Where its selection is, in characters of held_.
	std::pair<std::size_t, std::size_t> holdLines(const TextEditor& editor);

	Window* window_;               ///< The window.
	Panel* panel_ = nullptr;       ///< The panel followed; only compared until isHere() says it lives.
	TextArea* area_ = nullptr;     ///< It, if it is a line of text.
	TextEditor* editor_ = nullptr; ///< It, if it is an editor.
	std::u32string held_;          ///< What the page's field holds, as far as is known.
	TextPosition start_{};         ///< Where that starts in an editor's text.
};

} // namespace platform
} // namespace affresco
