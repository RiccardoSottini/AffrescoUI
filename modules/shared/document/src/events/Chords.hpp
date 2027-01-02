#pragma once

/// @file
/// format::normalizeChord() and ChordForms: a shortcut as a document writes it, in the one form shortcuts are compared
/// in. Text only: the keys a person presses are Shortcuts.hpp's.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace affresco::format {

/// Writes a shortcut from the document the way shortcut() does: "Shift+Cmd+K" is "cmd+shift+k". "mod" is cmd
/// on macOS and ctrl elsewhere.
/// @param text The shortcut as written.
/// @return The normalised shortcut.
[[nodiscard]] std::string normalizeShortcut(std::string_view text);

/// Writes a chord, presses separated by spaces, each the way normalizeShortcut() does: "Mod+K  Mod + S" is
/// "cmd+k cmd+s" on macOS. A single press is a chord of one; "alt" (or "option") alone is Alt pressed and released
/// with no other key.
/// @param text The chord as written.
/// @return The normalised chord, its presses joined by one space.
[[nodiscard]] std::string normalizeChord(std::string_view text);

/// The chords a document's "keys" and "keyBindings" write, normalised once: every press reads them all, and
/// normalizeChord() of a written chord never changes, so a revision's new keys are simply new entries.
/// Invariants: at most maxForms entries (all forgotten when it is full). Main thread only.
class ChordForms {
public:
	static constexpr std::size_t maxForms = 4096; ///< Chords kept, at most.

	/// A chord's normalised form.
	/// @param written The chord as written.
	/// @return normalizeChord(written), valid until the next call.
	[[nodiscard]] const std::string& of(std::string_view written);
	/// How many chords every ChordForms normalised so far, for tests: a press that finds them all kept adds
	/// none.
	/// @return The count.
	[[nodiscard]] static std::uint64_t normalised() noexcept;

private:
	/// Hashes a text, so find() takes a std::string_view.
	struct TextHash {
		using is_transparent = void; ///< Lets find() take a std::string_view.
		/// Hashes a text.
		/// @param text The text.
		/// @return Its hash.
		std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view>{}(text); }
	};
	std::unordered_map<std::string, std::string, TextHash, std::equal_to<>> forms_; ///< Normal forms, by chord.
};

/// A normalised chord as people read it: "⌘K ⌘S" on macOS, "Ctrl+K Ctrl+S" elsewhere.
/// @param chord The chord, as written or as normalizeChord() writes it ("ctrl+backquote" shows as ⌃ and a backquote).
/// @return Its label.
[[nodiscard]] std::string keyLabel(std::string_view chord);

} // namespace affresco::format
