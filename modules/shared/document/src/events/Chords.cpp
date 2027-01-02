/// @file
/// format::normalizeChord() and ChordForms.

#include "Chords.hpp"
#include "KeyNotation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <optional>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The modifier keys, in the order a shortcut writes them.
enum Modifier { Command, Control, Alt, Shift }; // NOLINT(cppcoreguidelines-use-enum-class): it indexes held[]

/// "mod" is the platform's own: cmd on macOS, ctrl elsewhere.
#ifdef __APPLE__
constexpr Modifier platformModifier = Command;
#else
constexpr Modifier platformModifier = Control;
#endif

/// The names documents give the modifiers.
constexpr std::array<std::pair<std::string_view, Modifier>, 10> modifierNames = {{{"mod", platformModifier},
                                                                                  {"cmd", Command},
                                                                                  {"command", Command},
                                                                                  {"super", Command},
                                                                                  {"meta", Command},
                                                                                  {"ctrl", Control},
                                                                                  {"control", Control},
                                                                                  {"alt", Alt},
                                                                                  {"option", Alt},
                                                                                  {"shift", Shift}}};

/// Other names documents give keys.
constexpr std::array<std::pair<std::string_view, std::string_view>, 14> keyAliases = {{{"return", "enter"},
                                                                                       {"esc", "escape"},
                                                                                       {"backquote", "grave"},
                                                                                       {"`", "grave"},
                                                                                       {"-", "minus"},
                                                                                       {"=", "equal"},
                                                                                       {",", "comma"},
                                                                                       {".", "period"},
                                                                                       {"/", "slash"},
                                                                                       {"\\", "backslash"},
                                                                                       {";", "semicolon"},
                                                                                       {"'", "apostrophe"},
                                                                                       {"[", "leftbracket"},
                                                                                       {"]", "rightbracket"}}};

/// The parts of a shortcut as written, in lower case and without spaces: "Shift + K" is "shift", "k".
/// @param text The shortcut.
/// @return Its parts.
std::vector<std::string> shortcutParts(std::string_view text) {
	std::vector<std::string> parts(1);
	for(const char c : text) {
		if(c == '+') parts.emplace_back();
		else if(c != ' ') parts.back() += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return parts;
}

/// The modifier a document names.
/// @param name The name, in lower case.
/// @return The modifier, or std::nullopt if it isn't one.
std::optional<Modifier> modifierNamed(std::string_view name) {
	for(const auto& [named, modifier] : modifierNames)
		if(name == named) return modifier;
	return std::nullopt;
}

} // namespace

std::string normalizeShortcut(std::string_view text) {
	std::array<bool, 4> held{};
	std::string key;
	for(const std::string& part : shortcutParts(text)) {
		if(const std::optional<Modifier> modifier = modifierNamed(part)) {
			held[*modifier] = true;
			continue;
		}
		key = part;
		for(const auto& [alias, name] : keyAliases)
			if(part == alias) key = name;
	}
	return std::string(held[Command] ? "cmd+" : "") + (held[Control] ? "ctrl+" : "") + (held[Alt] ? "alt+" : "") +
	       (held[Shift] ? "shift+" : "") + key;
}

namespace {

/// Splits a chord at its spaces into presses, joining the words of one press: a word next to a '+', or after a
/// press with no key yet ("ctrl s" is "ctrl+s").
/// @param text The chord.
/// @return The presses, as written.
std::vector<std::string> chordPresses(std::string_view text) {
	std::vector<std::string> presses;
	bool join = false; // the next word belongs to the last press: one is next to a '+', or the press has no key yet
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
		join = word.back() == '+' || normalizeShortcut(presses.back()).ends_with('+'); // "ctrl s" is "ctrl+s"
		at = end;
	}
	return presses;
}

} // namespace

std::string normalizeChord(std::string_view text) {
	std::string chord;
	for(const std::string& press : chordPresses(text)) {
		std::string normal = normalizeShortcut(press);
		if(normal == "alt+") normal = "alt";                              // Alt pressed and released alone
		if(!normal.empty()) chord += (chord.empty() ? "" : " ") + normal; // "x+" names no key: nothing to press
	}
	return chord;
}

namespace {

/// The count ChordForms::normalised() reads.
/// @return It.
std::atomic<std::uint64_t>& chordsNormalised() {
	static std::atomic<std::uint64_t> count = 0;
	return count;
}

} // namespace

const std::string& ChordForms::of(std::string_view written) {
	if(const auto found = forms_.find(written); found != forms_.end()) return found->second;
	if(forms_.size() >= maxForms) forms_.clear();
	chordsNormalised().fetch_add(1, std::memory_order_relaxed);
	return forms_.emplace(std::string(written), normalizeChord(written)).first->second;
}

std::uint64_t ChordForms::normalised() noexcept { return chordsNormalised().load(std::memory_order_relaxed); }

std::string keyLabel(std::string_view chord) { return keyLabel(normalizeChord(chord), "platform"); }

} // namespace affresco::format
