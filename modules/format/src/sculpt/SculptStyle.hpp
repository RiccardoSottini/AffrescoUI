#pragma once

/// @file
/// The edits a person's Style gestures make (Screen::sculpt()): parts made translucent (the node key `backdrop`, and
/// a see-through `color`), raised (`elevation`) or given momentum when dragged (the `drag` keys `momentum` and
/// `spring`), their corners, padding, gap, opacity, font and text colour changed (styleKeys), each set or taken off,
/// or all of these taken off at once. Planned as Sculpt's gestures are (SculptEdits.hpp): compact operations on a JSON
/// document, or a program's definition text re-read and checked; a part neither notation writes literally is a
/// request for the assistant. Pure: nothing here changes a document.

#include "SculptEdits.hpp"

#include <array>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::format {

/// The alpha a Style gesture gives a part's literal colour when it makes the part translucent: "#rrggbb" becomes
/// "#rrggbbcc", 80% opaque, so what is behind shows through its blur.
constexpr std::string_view translucentAlpha = "cc";

/// What a Style gesture changes; each value left unset stays as the parts have it.
struct StyleChange {
	std::optional<json> backdrop{};        ///< Their `backdrop` (`{"blur": 20}`), or null to take it off.
	std::optional<double> elevation{};     ///< Their `elevation`, 0 to maxElevation; 0 takes it off.
	std::optional<std::string> momentum{}; ///< Their drag's spring ("gentle") to give it momentum, or "" for none.
	/// Their other keys of style (styleKeys), each set to a value or taken off (null): `{"radius": 8}`,
	/// `{"textColor": "@accent"}`. A token is written as one (`@accent`) in a program.
	std::map<std::string, json> keys{};
	bool reset = false; ///< Takes off every key of style the parts have of their own; the rest is then ignored.
};

/// The keys of style a Style gesture sets besides `backdrop`, `elevation` and the drag's momentum: each is the
/// format's own key, its value a number, a list of numbers (`padding`), a name (`font`) or a token (`"@accent"`).
inline constexpr std::array<std::string_view, 6> styleKeys{"radius", "padding", "gap", "opacity", "font", "textColor"};

/// Plans styling parts.
/// @param documents The document.
/// @param addresses The parts, at most maxSculptParts; a part named twice counts once. A repeat's node is a part: its
/// style reaches every item.
/// @param change What changes.
/// @return The plan: the keys set or removed on each part that changes; a request when a part's colour is a theme's
/// or worked out (a translucent part needs a see-through colour of its own) or the program can't take it as written;
/// or a refusal (a value out of range, momentum on a part that can't be dragged, nothing to change).
[[nodiscard]] SculptPlan planStyle(const SculptDocuments& documents, std::span<const std::string> addresses,
                                   const StyleChange& change);

} // namespace affresco::format
