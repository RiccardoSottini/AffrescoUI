/// @file
/// @brief Key notations: the platform's, macOS's, a PC's and Emacs's.

#include "KeyNotation.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace affresco::format {

namespace {

/// @brief The labels of the keys whose names are words, for the mac and pc notations.
constexpr std::array<std::pair<std::string_view, std::string_view>, 15> wordLabels = {{{"minus", "-"},
                                                                                       {"equal", "="},
                                                                                       {"comma", ","},
                                                                                       {"period", "."},
                                                                                       {"slash", "/"},
                                                                                       {"backslash", "\\"},
                                                                                       {"semicolon", ";"},
                                                                                       {"apostrophe", "'"},
                                                                                       {"leftbracket", "["},
                                                                                       {"rightbracket", "]"},
                                                                                       {"grave", "`"},
                                                                                       {"numpadperiod", "Numpad ."},
                                                                                       {"numpadplus", "Numpad +"},
                                                                                       {"numpadminus", "Numpad -"},
                                                                                       {"numpadmultiply", "Numpad *"}}};

/// @brief The letters notation's names of the keys whose names are words; other words are written "<name>".
constexpr std::array<std::pair<std::string_view, std::string_view>, 18> letterLabels = {{{"enter", "RET"},
                                                                                         {"tab", "TAB"},
                                                                                         {"escape", "ESC"},
                                                                                         {"backspace", "DEL"},
                                                                                         {"space", "SPC"},
                                                                                         {"pageup", "<prior>"},
                                                                                         {"pagedown", "<next>"},
                                                                                         {"minus", "-"},
                                                                                         {"equal", "="},
                                                                                         {"comma", ","},
                                                                                         {"period", "."},
                                                                                         {"slash", "/"},
                                                                                         {"grave", "`"},
                                                                                         {"leftbracket", "["},
                                                                                         {"rightbracket", "]"},
                                                                                         {"semicolon", ";"},
                                                                                         {"apostrophe", "'"},
                                                                                         {"backslash", "\\"}}};

/// @var shiftedKeys
/// @brief The characters Shift makes of plainKeys, at the same places.

/// @brief The keys that type a character, whose shifted characters the Emacs notation names: "M-<" is Alt+Shift+Comma.
constexpr std::string_view plainKeys = "`1234567890-=[]\\;',./", shiftedKeys = "~!@#$%^&*()_+{}|:\"<>?";

/// @brief One normalised press taken apart: "cmd+ctrl+alt+shift+" and the key's name.
struct Press {
	/// @var cmd
	/// @brief Whether Command is held.
	/// @var ctrl
	/// @brief Whether Control is held.
	/// @var alt
	/// @brief Whether Alt is held (Shift is below).
	bool cmd = false, ctrl = false, alt = false, shift = false; ///< The modifiers held.
	std::string key;                                            ///< The key's name: "k", "enter", "f3".
};

/// @brief Takes a normalised press apart.
/// @param press "cmd+shift+k".
/// @return Its modifiers and key.
Press parse(std::string_view press) {
	const std::size_t last = press.rfind('+');
	const std::string_view mods = last == std::string_view::npos ? "" : press.substr(0, last + 1);
	return {mods.contains("cmd+"), mods.contains("ctrl+"), mods.contains("alt+"), mods.contains("shift+"),
	        std::string(last == std::string_view::npos ? press : press.substr(last + 1))};
}

/// @brief A key's own label in the mac and pc notations: "-" for "minus", "Numpad 7", "K", "F3".
/// @param name The key's name.
/// @return Its label.
std::string platformKeyLabel(const std::string& name) {
	std::string key = name;
	for(const auto& [word, label] : wordLabels)
		if(key == word) key = label;
	if(key.size() == 7 && key.starts_with("numpad")) key = "Numpad " + key.substr(6); // "numpad7" is "Numpad 7"
	if(!key.empty()) key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
	return key;
}

/// @brief A press in the mac or pc notation: "⌃⌥⇧⌘K" or "Ctrl+Alt+Shift+Super+K".
/// @param press The press.
/// @param mac Whether in the mac notation.
/// @return Its label.
std::string platformLabel(const Press& press, bool mac) {
	const std::string key = platformKeyLabel(press.key);
	if(mac)
		return std::string(press.ctrl ? "⌃" : "") + (press.alt ? "⌥" : "") + (press.shift ? "⇧" : "") +
		       (press.cmd ? "⌘" : "") + key;
	return std::string(press.ctrl ? "Ctrl+" : "") + (press.alt ? "Alt+" : "") + (press.shift ? "Shift+" : "") +
	       (press.cmd ? "Super+" : "") + key;
}

/// @brief A key's name in the letters notation, before Shift is applied: one character as it is, a word as its label
/// ("RET", "-") or between angle brackets ("<f3>").
/// @param name The key's name.
/// @return Its label.
std::string letterKeyLabel(const std::string& name) {
	if(name.size() <= 1) return name;
	for(const auto& [word, label] : letterLabels)
		if(name == word) return std::string(label);
	return "<" + name + ">";
}

/// @brief Applies Shift to a key of one character in the letters notation, the way it types: a letter is its
/// capital when no other modifier is held ("A"), and a key that types a character is that character ("%", "<").
/// @param press The press.
/// @param key Its label so far, changed when Shift applies.
/// @return Whether Shift was applied, so "S-" isn't written.
bool shiftKeyLabel(const Press& press, std::string& key) {
	if(!press.shift || key.size() != 1) return false;
	const auto c = static_cast<unsigned char>(key[0]);
	if(std::isalpha(c) && !press.ctrl && !press.alt && !press.cmd) {
		key[0] = static_cast<char>(std::toupper(c));
		return true;
	}
	const std::size_t typed = plainKeys.find(key[0]);
	if(typed == std::string_view::npos) return false;
	key = std::string(1, shiftedKeys[typed]);
	return true;
}

/// @brief A press in the letters notation: "C-x", "M-<", "C-M-S-<f3>", "s-s"; Shift on a key that types a character is
/// that character ("A", "%"), and "S-" otherwise.
/// @param press The press.
/// @return Its label.
std::string lettersLabel(const Press& press) {
	std::string key = letterKeyLabel(press.key);
	const bool shift = press.shift && !shiftKeyLabel(press, key);
	return std::string(press.ctrl ? "C-" : "") + (press.alt ? "M-" : "") + (shift ? "S-" : "") +
	       (press.cmd ? "s-" : "") + key;
}

/// @brief Tells whether a notation writes modifiers as letters ("C-x").
/// @param notation The notation: "letters", or "emacs", its older name kept for the documents that use it.
/// @return true if it does.
bool lettersNotation(std::string_view notation) noexcept { return notation == "letters" || notation == "emacs"; }

} // namespace

bool knownKeyNotation(std::string_view notation) noexcept {
	return notation == "platform" || notation == "mac" || notation == "pc" || notation == "letters" ||
	       notation == "emacs";
}

std::string keyLabel(std::string_view chord, std::string_view notation) {
#ifdef __APPLE__
	const bool mac = notation != "pc";
#else
	const bool mac = notation == "mac";
#endif
	std::string label;
	for(std::size_t at = 0; at <= chord.size();) {
		const std::size_t end = std::min(chord.find(' ', at), chord.size());
		const Press press = parse(chord.substr(at, end - at));
		label +=
		    (label.empty() ? "" : " ") + (lettersNotation(notation) ? lettersLabel(press) : platformLabel(press, mac));
		at = end + 1;
	}
	return label;
}

} // namespace affresco::format
