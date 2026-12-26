#pragma once

/// @file
/// What the files of the automation module share: errors that name the place, key names, state paths, node
/// properties, and the limits on what a scenarios file may ask for.

#include "affresco/core/Json.hpp"
#include "affresco/render/Input.hpp"

#include <cstddef>
#include <filesystem>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::automation::detail {

/* Limits: a scenarios file can come from an agent, so what it asks for is bounded */

inline constexpr std::size_t maxScenarios = 1000;        ///< Scenarios in one file.
inline constexpr std::size_t maxSteps = 10000;           ///< Steps in one scenario.
inline constexpr std::size_t maxTypedBytes = 100000;     ///< Bytes one `type` step types.
inline constexpr double maxWaitMs = 600000.0;            ///< Longest `wait`: ten minutes of the scenario's clock.
inline constexpr int maxDragMoves = 100;                 ///< Moves of the pointer in one `drag`.
inline constexpr double maxDragMs = 10000.0;             ///< Longest `drag` `ms` and `hold`, on the scenario's clock.
inline constexpr float maxPinchFactor = 10.0f;           ///< Largest `pinch` `factor`; its smallest is one over it.
inline constexpr std::size_t maxStrokePoints = 512;      ///< Points of one `stroke`, its press and release included.
inline constexpr int maxScale = 4;                       ///< Largest scale of a scenario's pictures.
inline constexpr int maxWindowSide = 16384;              ///< Largest side of a `resize`, in window units.
inline constexpr std::size_t maxCommandNameBytes = 1024; ///< The name a `command` step runs, as a peer may send it.
inline constexpr std::size_t maxAuthorBytes = 64;        ///< The author a `command` step runs as.
inline constexpr std::size_t maxTimerRunsPerWait = 1000000; ///< Timer runs one `wait` allows: one that keeps
                                                            ///< setting itself at no delay would never end.

/// Reads the rest of an open file, its size read in one go (then whatever is past it, should it have grown).
/// @param file The file, opened in binary mode.
/// @param path Its path, for its size.
/// @return Its bytes.
std::string readRest(std::istream& file, const std::filesystem::path& path);

/// Reports a problem in a scenarios file.
/// @param place Where: "scenarios[1].steps[3].click".
/// @param message What is wrong.
/// @throws DocumentError Always: "AffrescoUI scenarios: <place>: <message>" (load() adds the file's name).
[[noreturn]] void fail(const std::string& place, const std::string& message);

/// A key and the modifiers held with it.
struct KeyPress {
	Key key = Key::Unknown; ///< The key.
	Mods mods;              ///< The modifiers.
};

/// Reads a key as scenarios write it: "enter", "a", "f5", "cmd+z", "shift+alt+down".
/// @param text The key.
/// @return The key, or std::nullopt if it isn't one.
[[nodiscard]] std::optional<KeyPress> parseKey(std::string_view text);

/// Reads the modifier keys a pointer step holds: "shift", "alt+shift", "mod" (cmd on macOS, ctrl elsewhere).
/// @param text The modifiers, joined by '+'.
/// @return Their bits, or std::nullopt if one isn't a modifier.
[[nodiscard]] std::optional<Mods> parseModifiers(std::string_view text);

/// The key names parseKey() knows, for error messages.
/// @return "enter, escape, ..., a-z, 0-9, f1-f12".
[[nodiscard]] std::string keyNames();

/// Reads a path into the live state, as expressions write it without the `state` prefix: "cards[0].title",
/// "cards.length", "board['my-list']". A last segment `length` on a list or a text that has no such key gives its
/// length.
/// @param text The path.
/// @return Its segments (names, and indexes as their digits), or std::nullopt if it isn't a path.
[[nodiscard]] std::optional<std::vector<std::string>> parseStatePath(std::string_view text);

/// Tells whether `expect` can read a node property of that name.
/// @param name The property.
/// @return true for text, textColor, color, borderColor, borderWidth, shown, visible, focused, hovered, tooltip,
/// checked, value, x, y, width, height, scrollX, scrollY, role, name, description, scrollMarks, disabled, backdrop
/// and momentum.
[[nodiscard]] bool isReadableProperty(std::string_view name);

/// The property names isReadableProperty() accepts, for error messages.
/// @return Them, separated by commas.
[[nodiscard]] std::string readableProperties();

/// Tells whether a name can be part of a file's name: scenario and picture names become file names, so they
/// may only have letters, digits, '-', '_' and '.', and don't start with '.'.
/// @param name The name.
/// @return true if it can.
[[nodiscard]] bool isSafeFileName(std::string_view name);

/// Tells whether a value is an author a `command` step may run as: text of 1 to maxAuthorBytes printable ASCII
/// bytes, like "agent" or "agent/helper".
/// @param value The value.
/// @return true if it is.
[[nodiscard]] bool isAuthorName(const json& value);

} // namespace affresco::automation::detail
