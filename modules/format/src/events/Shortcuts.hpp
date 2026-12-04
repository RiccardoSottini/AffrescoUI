#pragma once

/// @file
/// @brief Key names and shortcuts, as documents write them ("cmd+shift+k") and as key events give them.

#include "affresco/render/Events.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace affresco::format {

/// @brief A key's name for shortcuts: "a", "7", "enter", "escape", "up", "f5", ...
/// @param key The key.
/// @return Its name, or "" for keys without one.
[[nodiscard]] std::string keyName(Key key);

/// @brief A key press as a shortcut, modifiers in a fixed order: "cmd+shift+k".
/// @param event The key event.
/// @return The shortcut, or "" for keys without a name (and lone modifiers).
[[nodiscard]] std::string shortcut(const KeyEvent& event);

/// @brief The key press a shortcut names, the opposite of shortcut(): "ctrl+shift+k" is K with Control and Shift.
/// @param text The shortcut as written, one press ("Mod+K" or "Return"); a name that is a modifier alone or no key is
/// none.
/// @return The press, or std::nullopt if it names no key.
[[nodiscard]] std::optional<KeyEvent> keyPress(std::string_view text);

/// @brief The character a press types on a US keyboard: a letter (capital with Shift), a digit, a space or a
/// punctuation mark (its shifted one with Shift). A press with Control, Alt or Cmd types nothing.
/// @param event The press.
/// @return The character, or 0 for none.
[[nodiscard]] char32_t typedBy(const KeyEvent& event) noexcept;

/// @brief Writes a shortcut from the document the way shortcut() does: "Shift+Cmd+K" is "cmd+shift+k". "mod" is cmd
/// on macOS and ctrl elsewhere.
/// @param text The shortcut as written.
/// @return The normalised shortcut.
[[nodiscard]] std::string normalizeShortcut(std::string_view text);

/// @brief Writes a chord, presses separated by spaces, each the way normalizeShortcut() does: "Mod+K  Mod + S" is
/// "cmd+k cmd+s" on macOS. A single press is a chord of one; "alt" (or "option") alone is Alt pressed and released
/// with no other key.
/// @param text The chord as written.
/// @return The normalised chord, its presses joined by one space.
[[nodiscard]] std::string normalizeChord(std::string_view text);

/// @brief The chords a document's "keys" and "keyBindings" write, normalised once: every press reads them all, and
/// normalizeChord() of a written chord never changes, so a revision's new keys are simply new entries.
/// Invariants: at most maxForms entries (all forgotten when it is full). Main thread only.
class ChordForms {
public:
	static constexpr std::size_t maxForms = 4096; ///< Chords kept, at most.

	/// @brief A chord's normalised form.
	/// @param written The chord as written.
	/// @return normalizeChord(written), valid until the next call.
	[[nodiscard]] const std::string& of(std::string_view written);
	/// @brief How many chords every ChordForms normalised so far, for tests: a press that finds them all kept adds
	/// none.
	/// @return The count.
	[[nodiscard]] static std::uint64_t normalised() noexcept;

private:
	/// @brief Hashes a text, so find() takes a std::string_view.
	struct TextHash {
		using is_transparent = void; ///< Lets find() take a std::string_view.
		/// @brief Hashes a text.
		/// @param text The text.
		/// @return Its hash.
		std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view>{}(text); }
	};
	std::unordered_map<std::string, std::string, TextHash, std::equal_to<>> forms_; ///< Normal forms, by chord.
};

/// @brief A normalised chord as people read it: "⌘K ⌘S" on macOS, "Ctrl+K Ctrl+S" elsewhere.
/// @param chord The chord, as written or as normalizeChord() writes it ("ctrl+backquote" shows as ⌃ and a backquote).
/// @return Its label.
[[nodiscard]] std::string keyLabel(std::string_view chord);

} // namespace affresco::format
