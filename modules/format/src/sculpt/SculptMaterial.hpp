#pragma once

/// @file
/// The edits a person's Pigments gestures make (Screen::sculpt()): parts given a material, tuned or taken off (the
/// node key `material`), and the window's one light turned (the token `kit.lightAngle`). Each is planned as Sculpt's
/// gestures are (SculptEdits.hpp): compact operations on a JSON document, or a program's definition text re-read and
/// checked; a part neither notation writes literally is a request for the assistant. Pure: nothing here changes a
/// document.

#include "SculptEdits.hpp"

#include <cstddef>
#include <span>
#include <string>

namespace affresco::format {

/// The longest name a material gesture may give, or key it may tune, in bytes.
constexpr std::size_t maxMaterialName = 64;
/// The most values a material gesture's `{use, ...}` may tune, `use` included.
constexpr std::size_t maxMaterialValues = 16;

/// Plans setting parts' material, or taking it off.
/// @param documents The document.
/// @param addresses The parts, at most maxSculptParts; a part named twice counts once. A repeat's node is a part: its
/// material reaches every item.
/// @param material A name (`"glass"`), `{use, ...}` that tunes one with numbers (`{"use": "paper", "mass": 2}`), or
/// null for none.
/// @return The plan: `material` set or removed on each part that changes, a request, or a refusal.
[[nodiscard]] SculptPlan planMaterial(const SculptDocuments& documents, std::span<const std::string> addresses,
                                      const json& material);

/// Plans turning the window's one light: the document's token `kit.lightAngle` set, in its `tokens` or, in a
/// program, the `deftokens` that gives it (a new one when none does).
/// @param documents The document.
/// @param angle Where the light comes from, in degrees clockwise from the top; taken into [0, 360).
/// @return The plan, a request when the token isn't a plain number written once, or a refusal.
[[nodiscard]] SculptPlan planLight(const SculptDocuments& documents, double angle);

} // namespace affresco::format
