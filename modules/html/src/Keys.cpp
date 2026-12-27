/// @file
/// html: the browser's names of keys.

#include "Keys.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::html {

Key keyOf(std::string_view code) noexcept {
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
	const auto from = [](Key first, int places) { return static_cast<Key>(static_cast<int>(first) + places); };
	const auto digit = [](char c) { return c >= '0' && c <= '9'; };
	if(code.size() == 4 && code.starts_with("Key") && code[3] >= 'A' && code[3] <= 'Z')
		return from(Key::A, code[3] - 'A');
	if(code.size() == 6 && code.starts_with("Digit") && digit(code[5])) return from(Key::Num0, code[5] - '0');
	if(code.size() == 7 && code.starts_with("Numpad") && digit(code[6])) return from(Key::Keypad0, code[6] - '0');
	if((code.size() == 2 || code.size() == 3) && code[0] == 'F' && std::ranges::all_of(code.substr(1), digit)) {
		const int number = code.size() == 2 ? code[1] - '0' : (code[1] - '0') * 10 + code[2] - '0';
		return number >= 1 && number <= 25 ? from(Key::F1, number - 1) : Key::Unknown;
	}
	const auto* found = std::ranges::find(names, code, &Named::first);
	return found != names.end() ? found->second : Key::Unknown;
}

} // namespace affresco::html
