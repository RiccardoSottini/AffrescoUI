#pragma once

/// @file
/// platform::WebAccessibility: a window's accessibility tree as elements of the page over its canvas (Access.js), which
/// screen readers, browser tools and password managers read and act on, and its text fields as real ones there. Only
/// the browser build compiles it.

#include "affresco/render/AccessibilityReader.hpp"
#include "platform/Accessibility.hpp"
#include "platform/web/PageField.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace affresco::platform {

/// Keeps the page's elements the same as a window's tree: only those that changed are touched, and no more often than
/// leaves the browser nine tenths of its time. Main thread only.
class WebAccessibility final : public AccessibilityAdapter {
public:
	/// Keeps the layer the page has over the window's canvas; createAccessibilityAdapter() puts it there.
	/// @param window The window; it outlives this object.
	explicit WebAccessibility(Window& window);
	/// Takes the layer off the page.
	~WebAccessibility() override;
	WebAccessibility(const WebAccessibility&) = delete;
	WebAccessibility& operator=(const WebAccessibility&) = delete;
	WebAccessibility(WebAccessibility&&) = delete;
	WebAccessibility& operator=(WebAccessibility&&) = delete;

	/// The one of a window.
	/// @param window The window.
	/// @return It, or nullptr when the window has none.
	[[nodiscard]] static WebAccessibility* of(const Window& window) noexcept;

	/// Changes the page's elements, if a frame was drawn and it is time.
	void poll() override;
	/// Changes the page's elements if it is time, and what the field being typed in holds at once.
	void frameDrawn() override;
	/// Has the next poll() read the tree, whatever the time.
	void focusChanged() override;

	/// Gives the page's focus to the field of the panel that has the window's, which shows an on-screen keyboard.
	/// @return false when that panel has no field of its own on the page: the keyboard needs another one (WebTouch).
	bool showField();
	/// Takes the page's focus from the field, which hides an on-screen keyboard.
	void hideField();

	/// Does what someone asks of an element on the page.
	/// @param id The element.
	/// @param action The action. A press of what has none does what is nearest to one: opening it, or giving it the
	/// focus.
	/// @return Whether it was done.
	bool act(std::uint64_t id, AccessibleAction action);
	/// Gives an element a value set on the page.
	/// @param id The element.
	/// @param utf8 The value.
	void setValue(std::uint64_t id, std::string_view utf8);
	/// The page's field was edited.
	/// @param utf8 What it holds.
	/// @param caret Where its selection ends, in UTF-16 units.
	/// @param composing Whether an input method is still at it: the field is left as it is.
	void edited(std::string_view utf8, std::size_t caret, bool composing);
	/// The page's field selects something else.
	/// @param from Where the selection starts, in UTF-16 units.
	/// @param to Where it ends.
	void selected(std::size_t from, std::size_t to);
	/// The page asks to undo or redo.
	/// @param redo Whether to redo.
	void undo(bool redo) { field_.undo(redo); }

private:
	/// Reads the tree and changes the page's elements, if it is time.
	void syncWhenDue();
	/// Reads the tree and changes the page's elements now.
	void sync();
	/// Makes the page's field hold what the focused panel does.
	void syncField();
	/// Taps an element, as a finger does.
	/// @param panel The element's panel.
	void tap(Panel& panel);

	Window* window_;             ///< The window.
	AccessibilityReader reader_; ///< Its tree.
	PageField field_;            ///< Its focused field.
	PageField::View known_;      ///< What the page's field holds, as far as is known.
	std::uint64_t shown_ = 0;    ///< The element whose field that is; 0 for none.
	bool composing_ = false;     ///< An input method is at the page's field.
	bool pending_ = true;        ///< A frame was drawn since the last sync().
	double next_ = 0.0;          ///< When the next sync() may be, by the page's clock, in milliseconds.
};

} // namespace affresco::platform
