/// @file
/// @brief Key labels and chords, characterised: the library's `keyLabel` and `normalizeChord` compared byte for byte
/// with reference copies of the functions as they were before they were split into named helpers, over every key name
/// the tables know, every set of modifiers and every notation.

#include "KeyNotation.hpp"
#include "Shortcuts.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace reference {

// The reference copies below behave as the library's functions did, so that a refactor of the library's can be
// compared with them. Don't change what they give: they are the specification.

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

/// @brief The letters notation's names of the keys whose names are words.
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

/// @brief The characters Shift makes of the keys that type one.
constexpr std::string_view plainKeys = "`1234567890-=[]\\;',./", shiftedKeys = "~!@#$%^&*()_+{}|:\"<>?";
/// @var shiftedKeys
/// @brief What Shift makes of each of plainKeys, in the same order.

/// @brief One normalised press taken apart.
struct Press {
	/// @brief Whether Command is held.
	bool cmd = false, ctrl = false, alt = false, shift = false; ///< Whether Shift is held.
	/// @var ctrl
	/// @brief Whether Control is held.
	/// @var alt
	/// @brief Whether Alt (Option) is held.

	std::string key;                                            ///< The key's name.
};

/// @brief Takes a normalised press apart (the reference copy).
/// @param press "cmd+shift+k".
/// @return Its modifiers and key.
Press parse(std::string_view press) {
	const std::size_t last = press.rfind('+');
	const std::string_view mods = last == std::string_view::npos ? "" : press.substr(0, last + 1);
	return {mods.contains("cmd+"), mods.contains("ctrl+"), mods.contains("alt+"), mods.contains("shift+"),
	        std::string(last == std::string_view::npos ? press : press.substr(last + 1))};
}

/// @brief A press in the mac or pc notation (the reference copy).
/// @param press The press.
/// @param mac Whether in the mac notation.
/// @return Its label.
std::string platformLabel(const Press& press, bool mac) {
	std::string key = press.key;
	for(const auto& [name, label] : wordLabels)
		if(key == name) key = label;
	if(key.size() == 7 && key.starts_with("numpad")) key = "Numpad " + key.substr(6);
	if(!key.empty()) key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
	if(mac)
		return std::string(press.ctrl ? "⌃" : "") + (press.alt ? "⌥" : "") + (press.shift ? "⇧" : "") +
		       (press.cmd ? "⌘" : "") + key;
	return std::string(press.ctrl ? "Ctrl+" : "") + (press.alt ? "Alt+" : "") + (press.shift ? "Shift+" : "") +
	       (press.cmd ? "Super+" : "") + key;
}

/// @brief A key named by a word, in the letters notation (the reference copy).
/// @param key The key's name, of more than one character.
/// @return Its label: the table's, else the name in angle brackets.
std::string letterName(const std::string& key) {
	for(const auto& [name, label] : letterLabels)
		if(key == name) return std::string(label);
	return "<" + key + ">";
}

/// @brief The modifiers before a key in the letters notation (the reference copy).
/// @param press The press.
/// @param shift Whether Shift is still written.
/// @return Them, as "C-M-S-s-" or a part of it.
std::string letterModifiers(const Press& press, bool shift) {
	return std::string(press.ctrl ? "C-" : "") + (press.alt ? "M-" : "") + (shift ? "S-" : "") +
	       (press.cmd ? "s-" : "");
}

/// @brief A press in the letters notation (the reference copy).
/// @param press The press.
/// @return Its label.
std::string lettersLabel(const Press& press) {
	std::string key = press.key;
	bool shift = press.shift;
	const std::size_t typed = key.size() == 1 ? plainKeys.find(key[0]) : std::string_view::npos;
	if(key.size() == 1 && std::isalpha(static_cast<unsigned char>(key[0])) && shift && !press.ctrl && !press.alt &&
	   !press.cmd) {
		key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
		shift = false;
	} else if(typed != std::string_view::npos && shift) {
		key = std::string(1, shiftedKeys[typed]);
		shift = false;
	} else if(key.size() > 1) {
		key = letterName(key);
	}
	if(key.size() == 1)
		if(const std::size_t at = plainKeys.find(key[0]); at != std::string_view::npos && shift) {
			key = std::string(1, shiftedKeys[at]);
			shift = false;
		}
	return letterModifiers(press, shift) + key;
}

/// @brief A chord's label in a notation (the reference copy).
/// @param chord The normalised chord.
/// @param notation The notation.
/// @return Its label.
std::string keyLabel(std::string_view chord, std::string_view notation) {
#ifdef __APPLE__
	const bool mac = notation != "pc";
#else
	const bool mac = notation == "mac";
#endif
	const bool letters = notation == "letters" || notation == "emacs";
	std::string label;
	for(std::size_t at = 0; at <= chord.size();) {
		const std::size_t end = std::min(chord.find(' ', at), chord.size());
		const Press press = parse(chord.substr(at, end - at));
		label += (label.empty() ? "" : " ") + (letters ? lettersLabel(press) : platformLabel(press, mac));
		at = end + 1;
	}
	return label;
}

/// @brief A chord's normal form (the reference copy).
/// @param text The chord as written.
/// @return Its normal form.
std::string normalizeChord(std::string_view text) {
	using affresco::format::normalizeShortcut;
	std::vector<std::string> presses;
	bool join = false;
	for(std::size_t at = 0; at < text.size();) {
		if(text[at] == ' ') {
			++at;
			continue;
		}
		const std::size_t end = std::min(text.find(' ', at), text.size());
		const std::string_view word = text.substr(at, end - at);
		if(join || (word.front() == '+' && !presses.empty())) {
			if(!presses.back().ends_with('+') && word.front() != '+') presses.back() += '+';
			presses.back() += word;
		} else {
			presses.emplace_back(word);
		}
		join = word.back() == '+' || normalizeShortcut(presses.back()).ends_with('+');
		at = end;
	}
	std::string chord;
	for(const std::string& press : presses) {
		std::string normal = normalizeShortcut(press);
		if(normal == "alt+") normal = "alt";
		if(!normal.empty()) chord += (chord.empty() ? "" : " ") + normal;
	}
	return chord;
}

} // namespace reference

/// @brief Every key name the label tables, the key codes and a few unknown names give.
/// @return The names, some repeated.
std::vector<std::string> keyNames() {
	std::vector<std::string> names;
	names.reserve(256);
	for(const auto& [name, label] : reference::wordLabels) names.emplace_back(name);
	for(const auto& [name, label] : reference::letterLabels) names.emplace_back(name);
	for(const char c : reference::plainKeys) names.emplace_back(1, c);
	for(const char c : reference::shiftedKeys) names.emplace_back(1, c);
	for(char c = 'a'; c <= 'z'; ++c) names.emplace_back(1, c);
	for(char c = '0'; c <= '9'; ++c) names.emplace_back(1, c);
	for(int f = 1; f <= 25; ++f) names.push_back("f" + std::to_string(f));
	for(int n = 0; n <= 9; ++n) names.push_back("numpad" + std::to_string(n));
	using affresco::Key;
	for(int code = 0; code <= static_cast<int>(Key::Menu); ++code)
		if(std::string name = affresco::format::keyName(static_cast<Key>(code)); !name.empty())
			names.push_back(std::move(name));
	for(const char* unknown :
	    {"",    "x1", "numpad", "numpad10", "numpadx", "home",  "end",  "insert", "delete",         "up", "contextmenu",
	     "f26", "f0", "Q",      "É",        "alt",     "shift", "ctrl", "cmd",    "verylongkeyname"})
		names.emplace_back(unknown);
	return names;
}

/// @brief The 16 sets of ctrl, alt, shift and cmd, written in normal order before a key.
/// @return The prefixes, from "" to "cmd+ctrl+alt+shift+".
std::vector<std::string> modifierPrefixes() {
	std::vector<std::string> prefixes;
	prefixes.reserve(16);
	for(int set = 0; set < 16; ++set)
		prefixes.push_back(std::string(set & 8 ? "cmd+" : "") + (set & 1 ? "ctrl+" : "") + (set & 2 ? "alt+" : "") +
		                   (set & 4 ? "shift+" : ""));
	return prefixes;
}

/// @brief A text in mixed case: every other letter capitalised.
/// @param text The text.
/// @return It in mixed case.
std::string mixedCase(std::string text) {
	for(std::size_t at = 0; at < text.size(); at += 2)
		text[at] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[at])));
	return text;
}

/// @brief A text with "+" written as " + ", or as spaces alone.
/// @param text The text.
/// @param plus Whether the "+" stays.
/// @return It spaced.
std::string spaced(std::string_view text, bool plus) {
	std::string result;
	for(const char c : text) result += c == '+' ? (plus ? " + " : " ") : std::string(1, c);
	return result;
}

} // namespace

TEST_CASE("Key labels: every key, every set of modifiers and every notation, as before the split") {
	const std::vector<std::string> names = keyNames();
	const std::vector<std::string> prefixes = modifierPrefixes();
	std::size_t compared = 0;
	for(const std::string_view notation : {"platform", "mac", "pc", "letters", "emacs", "unknown"})
		for(const std::string& name : names)
			for(const std::string& prefix : prefixes) {
				const std::string chord = prefix + name;
				INFO(notation, " ", chord);
				CHECK(affresco::format::keyLabel(chord, notation) == reference::keyLabel(chord, notation));
				const std::string twoPresses = "ctrl+x " + chord;
				CHECK(affresco::format::keyLabel(twoPresses, notation) == reference::keyLabel(twoPresses, notation));
				compared += 2;
			}
	CHECK(compared > 30000);
	// A few labels written out, so the reference copies themselves are pinned too.
	CHECK(affresco::format::keyLabel("alt+shift+comma", "letters") == "M-<");
	CHECK(affresco::format::keyLabel("shift+a", "letters") == "A");
	CHECK(affresco::format::keyLabel("ctrl+shift+a", "letters") == "C-S-a");
	CHECK(affresco::format::keyLabel("ctrl+alt+shift+f3", "letters") == "C-M-S-<f3>");
	CHECK(affresco::format::keyLabel("cmd+s", "letters") == "s-s");
	CHECK(affresco::format::keyLabel("shift+minus", "letters") == "_");
	CHECK(affresco::format::keyLabel("shift+enter", "letters") == "S-RET");
	CHECK(affresco::format::keyLabel("ctrl+alt+shift+cmd+k", "mac") == "⌃⌥⇧⌘K");
	CHECK(affresco::format::keyLabel("ctrl+alt+shift+cmd+k", "pc") == "Ctrl+Alt+Shift+Super+K");
	CHECK(affresco::format::keyLabel("numpad7", "pc") == "Numpad 7");
	CHECK(affresco::format::keyLabel("numpadperiod", "pc") == "Numpad .");
	CHECK(affresco::format::keyLabel("", "pc").empty());
}

TEST_CASE("Chords: every press written with '+', spaces and mixed case normalises as before the split") {
	const std::vector<std::string> names = keyNames();
	const std::vector<std::string> prefixes = modifierPrefixes();
	std::size_t compared = 0;
	for(const std::string& name : names)
		for(const std::string& prefix : prefixes) {
			const std::string press = prefix + name;
			const std::vector<std::string> writings = {press,
			                                           mixedCase(press),
			                                           spaced(press, true),
			                                           spaced(press, false),
			                                           std::format("  {}  ", press),
			                                           std::format("{} {}", press, press),
			                                           std::format("ctrl+k {}", mixedCase(spaced(press, false))),
			                                           std::format("{} {} +", prefix, name),
			                                           "+" + press,
			                                           press + "+"};
			for(const std::string& written : writings) {
				INFO(written);
				CHECK(affresco::format::normalizeChord(written) == reference::normalizeChord(written));
				++compared;
			}
		}
	for(const char* written : {"", " ", "+", "++", "alt", "Alt", "alt+", "alt +", "ctrl +", "+ +", "ctrl+ +s",
	                           "ctrl k ctrl s", "shift+ctrl+K", "CTRL + SHIFT + p  ctrl+alt", "x+ y"})
		CHECK(affresco::format::normalizeChord(written) == reference::normalizeChord(written));
	CHECK(compared > 20000);
	CHECK(affresco::format::normalizeChord("Ctrl K  Ctrl+S") == "ctrl+k ctrl+s");
	CHECK(affresco::format::normalizeChord("alt") == "alt");
}
