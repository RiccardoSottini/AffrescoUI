#pragma once

/// @file
/// html::View: a window shown as a page that stays up to date, and what the person does in the page given back to the
/// window. The same for a page of this process (the browser build) and one on the other end of a connection.

#include "affresco/html/Page.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Window;
} // namespace affresco

namespace affresco::html {

/// One thing the person did in the page.
struct Input {
	/// What it is.
	enum class Kind : std::uint8_t {
		Press,     ///< A button of the pointer went down on the element, at @ref x and @ref y.
		Release,   ///< It went up.
		Move,      ///< The pointer moved; with a button down, @ref id stays the element it went down on.
		Activate,  ///< The element was pressed without a place: with the keyboard, a finger or a screen reader.
		Text,      ///< A field's text is now @ref text; in any other part, @ref text was pasted.
		Check,     ///< A checkbox is now on (@ref number is 1) or off (0).
		Slide,     ///< A slider is now at @ref number.
		Scroll,    ///< The element is now scrolled to @ref x and @ref y.
		Wheel,     ///< The wheel turned by @ref x and @ref y over an element that doesn't scroll by itself, in pixels.
		Focus,     ///< The element got the keyboard focus.
		Key,       ///< The key @ref key was pressed: a KeyboardEvent's `code`.
		Character, ///< A character was typed in a part that isn't a field (@ref text).
		Menu,      ///< The element's context menu was asked for, at @ref x and @ref y.
		Resize,    ///< The page is now @ref x by @ref y.
	};

	Kind kind = Kind::Move; ///< What it is.
	std::uint64_t id = 0;   ///< The element.
	float x = 0.0f;         ///< See Kind; a place is from the element's top left corner.
	float y = 0.0f;         ///< See Kind.
	int button = 0;         ///< The pointer's button: 0 the main one, 1 the second one, 2 the middle one.
	int mods = 0;           ///< The modifier keys held (Mods::bits).
	bool repeated = false;  ///< The key is held down.
	double number = 0.0;    ///< See Kind.
	int start = -1;         ///< For a key in a field of several lines, the characters before its selection; -1: unsaid.
	int end = -1;           ///< The characters before its selection's end.
	std::string key{};      ///< See Kind::Key.
	std::string text{};     ///< See Kind.
};

/// Reads an input written as JSON, as web/view.js writes it:
/// `{"kind": "press", "id": 12, "x": 3.5, "y": 8, "button": 0, "mods": 0}`; the kinds are those of Input::Kind, in
/// lower case, and the members those of Input. In `mods`, the bit 16 is the command key of the person's machine, Cmd on
/// a Mac and Control elsewhere: it becomes the one of the machine the app runs on, which "mod" is in a shortcut. It may
/// come from anyone: nothing in it is trusted.
/// @param json The text, at most inputBytesAtMost bytes.
/// @return It; std::nullopt when it isn't one: broken, too long, of an unknown kind or with a member of a wrong type.
[[nodiscard]] std::optional<Input> decodeInput(std::string_view json);

/// The longest input decodeInput() reads: a field's whole text, and what is around it.
inline constexpr std::size_t inputBytesAtMost = std::size_t{4} << 20;

/// Shows a window as a page. Input goes through the window as a person's own does (Window::routeMouseButton(),
/// routeKey(), ...), so what the app hears, its rules and its questions are the same as in a window that is drawn.
/// Main thread only; the window must outlive it.
class View {
public:
	/// A view of a window.
	/// @param window The window.
	explicit View(Window& window);
	/// Frees what it knows.
	~View();
	View(const View&) = delete;            ///< One view, one page.
	View& operator=(const View&) = delete; ///< One view, one page.

	/// The page as the other side has it once it applied the last changes().
	/// @return It; before the first, one with nothing but its root.
	[[nodiscard]] const Page& page() const noexcept;
	/// Reads the window again.
	/// @return What to change in the page; empty when nothing changed.
	[[nodiscard]] std::vector<Patch> changes();
	/// Gives the window what the person did in the page.
	/// @param input What it is.
	/// @return Whether it reached something: false for an element that is gone, or a key that changed nothing the page
	/// should keep the browser from (Kind::Key: Tab that moved no focus).
	bool input(const Input& input);

private:
	struct State;                  ///< The reader and the page; defined in View.cpp.
	std::unique_ptr<State> state_; ///< Never null.
};

} // namespace affresco::html
