/// @file
/// Key names and shortcuts.

#include "Shortcuts.hpp"

#include <array>
#include <cctype>
#include <optional>
#include <utility>

namespace affresco::format {

namespace {

/// The names of the keys that aren't letters, digits or function keys.
constexpr std::array<std::pair<Key, std::string_view>, 40> namedKeys = {{{Key::Enter, "enter"},
                                                                         {Key::KeypadEnter, "enter"},
                                                                         {Key::Escape, "escape"},
                                                                         {Key::Tab, "tab"},
                                                                         {Key::Backspace, "backspace"},
                                                                         {Key::Delete, "delete"},
                                                                         {Key::Space, "space"},
                                                                         {Key::Up, "up"},
                                                                         {Key::Down, "down"},
                                                                         {Key::Left, "left"},
                                                                         {Key::Right, "right"},
                                                                         {Key::Home, "home"},
                                                                         {Key::End, "end"},
                                                                         {Key::PageUp, "pageup"},
                                                                         {Key::PageDown, "pagedown"},
                                                                         {Key::Minus, "minus"},
                                                                         {Key::Equal, "equal"},
                                                                         {Key::Comma, "comma"},
                                                                         {Key::Period, "period"},
                                                                         {Key::Slash, "slash"},
                                                                         {Key::Backslash, "backslash"},
                                                                         {Key::Semicolon, "semicolon"},
                                                                         {Key::Apostrophe, "apostrophe"},
                                                                         {Key::LeftBracket, "leftbracket"},
                                                                         {Key::RightBracket, "rightbracket"},
                                                                         {Key::GraveAccent, "grave"},
                                                                         {Key::Keypad0, "numpad0"},
                                                                         {Key::Keypad1, "numpad1"},
                                                                         {Key::Keypad2, "numpad2"},
                                                                         {Key::Keypad3, "numpad3"},
                                                                         {Key::Keypad4, "numpad4"},
                                                                         {Key::Keypad5, "numpad5"},
                                                                         {Key::Keypad6, "numpad6"},
                                                                         {Key::Keypad7, "numpad7"},
                                                                         {Key::Keypad8, "numpad8"},
                                                                         {Key::Keypad9, "numpad9"},
                                                                         {Key::KeypadDecimal, "numpadperiod"},
                                                                         {Key::KeypadAdd, "numpadplus"},
                                                                         {Key::KeypadSubtract, "numpadminus"},
                                                                         {Key::KeypadMultiply, "numpadmultiply"}}};

} // namespace

std::string keyName(Key key) {
	const int code = static_cast<int>(key);
	if(key >= Key::A && key <= Key::Z) return std::string(1, static_cast<char>('a' + code - static_cast<int>(Key::A)));
	if(key >= Key::Num0 && key <= Key::Num9)
		return std::string(1, static_cast<char>('0' + code - static_cast<int>(Key::Num0)));
	if(key >= Key::F1 && key <= Key::F25) return "f" + std::to_string(code - static_cast<int>(Key::F1) + 1);
	for(const auto& [named, name] : namedKeys)
		if(named == key) return std::string(name);
	return "";
}

std::string shortcut(const KeyEvent& event) {
	const std::string name = keyName(event.key);
	if(name.empty()) return "";
	std::string result;
	if(event.mods.super()) result += "cmd+";
	if(event.mods.control()) result += "ctrl+";
	if(event.mods.alt()) result += "alt+";
	if(event.mods.shift()) result += "shift+";
	return result + name;
}

std::optional<KeyEvent> keyPress(std::string_view text) {
	const std::string press = normalizeShortcut(text);
	const std::size_t last = press.rfind('+');
	const std::string_view name =
	    last == std::string::npos ? std::string_view(press) : std::string_view(press).substr(last + 1);
	if(name.empty()) return std::nullopt;
	const std::string_view mods = std::string_view(press).substr(0, press.size() - name.size());
	for(int code = static_cast<int>(Key::Space); code <= static_cast<int>(Key::Menu); ++code) {
		if(keyName(static_cast<Key>(code)) != name) continue;
		KeyEvent event;
		event.key = static_cast<Key>(code);
		event.mods.bits = (mods.contains("shift+") ? 0x1 : 0) | (mods.contains("ctrl+") ? 0x2 : 0) |
		                  (mods.contains("alt+") ? 0x4 : 0) | (mods.contains("cmd+") ? 0x8 : 0);
		return event;
	}
	return std::nullopt;
}

char32_t typedBy(const KeyEvent& event) noexcept {
	if(event.mods.control() || event.mods.alt() || event.mods.super()) return 0;
	const int code = static_cast<int>(event.key);
	if(code < static_cast<int>(Key::Space) || code > static_cast<int>(Key::GraveAccent)) return 0; // not printable
	const bool shift = event.mods.shift();
	if(event.key >= Key::A && event.key <= Key::Z) return static_cast<char32_t>(shift ? code : code - 'A' + 'a');
	constexpr std::string_view plain = "`1234567890-=[]\\;',./", shifted = "~!@#$%^&*()_+{}|:\"<>?";
	const std::size_t at = plain.find(static_cast<char>(code));
	if(at == std::string_view::npos) return code == ' ' ? U' ' : 0;
	return static_cast<char32_t>(shift ? shifted[at] : plain[at]);
}

} // namespace affresco::format
