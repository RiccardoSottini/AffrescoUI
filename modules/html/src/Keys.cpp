/// @file
/// html: the browser's names of keys.

#include "Keys.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace affresco::html {

namespace {

/// The key of a code such as "F12".
/// @param code The code.
/// @return It, or nothing for another code.
std::optional<Key> functionKey(std::string_view code) {
	if(code.size() < 2 || code.size() > 3 || code.front() != 'F') return std::nullopt;
	int number = 0;
	for(const char c : code.substr(1)) {
		if(c < '0' || c > '9') return std::nullopt;
		number = number * 10 + (c - '0');
	}
	if(number < 1 || number > 25) return std::nullopt;
	return static_cast<Key>(static_cast<int>(Key::F1) + number - 1);
}

/// The key of a code that ends with a letter or a number: "KeyA", "Digit4", "Numpad0", "F12".
/// @param code The code.
/// @return It, or nothing for another code.
std::optional<Key> numbered(std::string_view code) {
	const auto from = [](Key first, int places) { return static_cast<Key>(static_cast<int>(first) + places); };
	const char last = code.empty() ? ' ' : code.back();
	if(code.size() == 4 && code.starts_with("Key") && last >= 'A' && last <= 'Z') return from(Key::A, last - 'A');
	if(last < '0' || last > '9') return std::nullopt;
	if(code.size() == 6 && code.starts_with("Digit")) return from(Key::Num0, last - '0');
	if(code.size() == 7 && code.starts_with("Numpad")) return from(Key::Keypad0, last - '0');
	return functionKey(code);
}

} // namespace

Key keyOf(std::string_view code) {
	using Named = std::pair<std::string_view, Key>;
	static constexpr std::array<Named, 47> names{{
	    {"Space", Key::Space},
	    {"Quote", Key::Apostrophe},
	    {"Comma", Key::Comma},
	    {"Minus", Key::Minus},
	    {"Period", Key::Period},
	    {"Slash", Key::Slash},
	    {"Semicolon", Key::Semicolon},
	    {"Equal", Key::Equal},
	    {"BracketLeft", Key::LeftBracket},
	    {"Backslash", Key::Backslash},
	    {"BracketRight", Key::RightBracket},
	    {"Backquote", Key::GraveAccent},
	    {"Escape", Key::Escape},
	    {"Enter", Key::Enter},
	    {"Tab", Key::Tab},
	    {"Backspace", Key::Backspace},
	    {"Insert", Key::Insert},
	    {"Delete", Key::Delete},
	    {"ArrowRight", Key::Right},
	    {"ArrowLeft", Key::Left},
	    {"ArrowDown", Key::Down},
	    {"ArrowUp", Key::Up},
	    {"PageUp", Key::PageUp},
	    {"PageDown", Key::PageDown},
	    {"Home", Key::Home},
	    {"End", Key::End},
	    {"CapsLock", Key::CapsLock},
	    {"ScrollLock", Key::ScrollLock},
	    {"NumLock", Key::NumLock},
	    {"PrintScreen", Key::PrintScreen},
	    {"Pause", Key::Pause},
	    {"NumpadDecimal", Key::KeypadDecimal},
	    {"NumpadDivide", Key::KeypadDivide},
	    {"NumpadMultiply", Key::KeypadMultiply},
	    {"NumpadSubtract", Key::KeypadSubtract},
	    {"NumpadAdd", Key::KeypadAdd},
	    {"NumpadEnter", Key::KeypadEnter},
	    {"NumpadEqual", Key::KeypadEqual},
	    {"ShiftLeft", Key::LeftShift},
	    {"ControlLeft", Key::LeftControl},
	    {"AltLeft", Key::LeftAlt},
	    {"MetaLeft", Key::LeftSuper},
	    {"ShiftRight", Key::RightShift},
	    {"ControlRight", Key::RightControl},
	    {"AltRight", Key::RightAlt},
	    {"MetaRight", Key::RightSuper},
	    {"ContextMenu", Key::Menu},
	}};
	if(const std::optional<Key> key = numbered(code)) return *key;
	for(const auto& [name, key] : names)
		if(name == code) return key;
	return Key::Unknown;
}

} // namespace affresco::html
