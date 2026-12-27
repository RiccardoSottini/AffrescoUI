/// @file
/// platform::sdl::keyOf(), modsOf() and buttonOf(): SDL's input identifiers as the library's.

#include "platform/sdl/SdlKeys.hpp"

#include <SDL3/SDL_mouse.h>

#include <array>
#include <utility>

namespace affresco::platform::sdl {

namespace {

/// The keys whose codes don't follow SDL's one by one.
constexpr std::array<std::pair<SDL_Scancode, Key>, 59> keys{{
    {SDL_SCANCODE_0, Key::Num0},
    {SDL_SCANCODE_RETURN, Key::Enter},
    {SDL_SCANCODE_ESCAPE, Key::Escape},
    {SDL_SCANCODE_BACKSPACE, Key::Backspace},
    {SDL_SCANCODE_TAB, Key::Tab},
    {SDL_SCANCODE_SPACE, Key::Space},
    {SDL_SCANCODE_MINUS, Key::Minus},
    {SDL_SCANCODE_EQUALS, Key::Equal},
    {SDL_SCANCODE_LEFTBRACKET, Key::LeftBracket},
    {SDL_SCANCODE_RIGHTBRACKET, Key::RightBracket},
    {SDL_SCANCODE_BACKSLASH, Key::Backslash},
    {SDL_SCANCODE_NONUSHASH, Key::World1},
    {SDL_SCANCODE_NONUSBACKSLASH, Key::World2},
    {SDL_SCANCODE_SEMICOLON, Key::Semicolon},
    {SDL_SCANCODE_APOSTROPHE, Key::Apostrophe},
    {SDL_SCANCODE_GRAVE, Key::GraveAccent},
    {SDL_SCANCODE_COMMA, Key::Comma},
    {SDL_SCANCODE_PERIOD, Key::Period},
    {SDL_SCANCODE_SLASH, Key::Slash},
    {SDL_SCANCODE_CAPSLOCK, Key::CapsLock},
    {SDL_SCANCODE_PRINTSCREEN, Key::PrintScreen},
    {SDL_SCANCODE_SCROLLLOCK, Key::ScrollLock},
    {SDL_SCANCODE_PAUSE, Key::Pause},
    {SDL_SCANCODE_INSERT, Key::Insert},
    {SDL_SCANCODE_HOME, Key::Home},
    {SDL_SCANCODE_PAGEUP, Key::PageUp},
    {SDL_SCANCODE_DELETE, Key::Delete},
    {SDL_SCANCODE_END, Key::End},
    {SDL_SCANCODE_PAGEDOWN, Key::PageDown},
    {SDL_SCANCODE_RIGHT, Key::Right},
    {SDL_SCANCODE_LEFT, Key::Left},
    {SDL_SCANCODE_DOWN, Key::Down},
    {SDL_SCANCODE_UP, Key::Up},
    {SDL_SCANCODE_NUMLOCKCLEAR, Key::NumLock},
    {SDL_SCANCODE_KP_DIVIDE, Key::KeypadDivide},
    {SDL_SCANCODE_KP_MULTIPLY, Key::KeypadMultiply},
    {SDL_SCANCODE_KP_MINUS, Key::KeypadSubtract},
    {SDL_SCANCODE_KP_PLUS, Key::KeypadAdd},
    {SDL_SCANCODE_KP_ENTER, Key::KeypadEnter},
    {SDL_SCANCODE_KP_0, Key::Keypad0},
    {SDL_SCANCODE_KP_PERIOD, Key::KeypadDecimal},
    {SDL_SCANCODE_KP_EQUALS, Key::KeypadEqual},
    {SDL_SCANCODE_APPLICATION, Key::Menu},
    {SDL_SCANCODE_MENU, Key::Menu},
    {SDL_SCANCODE_LSHIFT, Key::LeftShift},
    {SDL_SCANCODE_LCTRL, Key::LeftControl},
    {SDL_SCANCODE_LALT, Key::LeftAlt},
    {SDL_SCANCODE_LGUI, Key::LeftSuper},
    {SDL_SCANCODE_RSHIFT, Key::RightShift},
    {SDL_SCANCODE_RCTRL, Key::RightControl},
    {SDL_SCANCODE_RALT, Key::RightAlt},
    {SDL_SCANCODE_RGUI, Key::RightSuper},
    {SDL_SCANCODE_RETURN2, Key::Enter},
    {SDL_SCANCODE_KP_BACKSPACE, Key::Backspace},
    {SDL_SCANCODE_KP_TAB, Key::Tab},
    {SDL_SCANCODE_KP_SPACE, Key::Space},
    {SDL_SCANCODE_KP_EQUALSAS400, Key::KeypadEqual},
    {SDL_SCANCODE_KP_COMMA, Key::KeypadDecimal},
    {SDL_SCANCODE_ALTERASE, Key::Backspace},
}};

/// A key whose code follows SDL's from the first of a run of both.
/// @param scancode SDL's code.
/// @param from SDL's code of the first.
/// @param first The first.
/// @return It.
constexpr Key along(SDL_Scancode scancode, SDL_Scancode from, Key first) noexcept {
	return static_cast<Key>(static_cast<int>(first) + (static_cast<int>(scancode) - static_cast<int>(from)));
}

/// Whether a code is in a run of SDL's.
/// @param scancode The code.
/// @param from The run's first.
/// @param to The run's last.
/// @return Whether it is.
constexpr bool within(SDL_Scancode scancode, SDL_Scancode from, SDL_Scancode to) noexcept {
	return scancode >= from && scancode <= to;
}

} // namespace

Key keyOf(SDL_Scancode scancode) noexcept {
	if(within(scancode, SDL_SCANCODE_A, SDL_SCANCODE_Z)) return along(scancode, SDL_SCANCODE_A, Key::A);
	if(within(scancode, SDL_SCANCODE_1, SDL_SCANCODE_9)) return along(scancode, SDL_SCANCODE_1, Key::Num1);
	if(within(scancode, SDL_SCANCODE_F1, SDL_SCANCODE_F12)) return along(scancode, SDL_SCANCODE_F1, Key::F1);
	if(within(scancode, SDL_SCANCODE_F13, SDL_SCANCODE_F24)) return along(scancode, SDL_SCANCODE_F13, Key::F13);
	if(within(scancode, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_9)) return along(scancode, SDL_SCANCODE_KP_1, Key::Keypad1);
	for(const auto& [code, key] : keys)
		if(code == scancode) return key;
	return Key::Unknown;
}

Mods modsOf(SDL_Keymod mods) noexcept {
	int bits = 0;
	if((mods & SDL_KMOD_SHIFT) != 0) bits |= 0x0001;
	if((mods & SDL_KMOD_CTRL) != 0) bits |= 0x0002;
	if((mods & SDL_KMOD_ALT) != 0) bits |= 0x0004;
	if((mods & SDL_KMOD_GUI) != 0) bits |= 0x0008;
	if((mods & SDL_KMOD_CAPS) != 0) bits |= 0x0010;
	if((mods & SDL_KMOD_NUM) != 0) bits |= 0x0020;
	return Mods{bits};
}

std::optional<MouseButton> buttonOf(std::uint8_t button) noexcept {
	switch(button) {
	case SDL_BUTTON_LEFT:
		return MouseButton::Left;
	case SDL_BUTTON_RIGHT:
		return MouseButton::Right;
	case SDL_BUTTON_MIDDLE:
		return MouseButton::Middle;
	default: // SDL counts the others from 4, the library from Button4, 3
		if(button < SDL_BUTTON_X1 || button > 8) return std::nullopt;
		return static_cast<MouseButton>(button - 1);
	}
}

} // namespace affresco::platform::sdl
