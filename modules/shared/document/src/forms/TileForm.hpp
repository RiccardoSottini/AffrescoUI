#pragma once
/// @file
/// The `tile` form: what a launcher shows of an open app. An app writes its own (`forms.tile`), else one is derived
/// from its shapes: a small card with its icon and name, the current item's title and its progress.

#include "affresco/core/Json.hpp"
#include "affresco/document/Shapes.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::format {

/// What a derived tile is made of: the app's name and icon, and its collections and state as they are now.
struct TileSource {
	std::string title{}; ///< The app's name ("" for none).
	std::string icon{};  ///< Its icon, an image file as an image node's `file` takes it; "" for none.
	std::span<const Collection> collections{}; ///< Its collections now (Runtime::collections()).
	const json* state = nullptr;               ///< Its state now, an object; nullptr for none.
};

/// The current item of an app, as a tile shows it.
struct TileItem {
	std::string title{};            ///< Its title role's value, bounded (maxTileItem); "" for none.
	std::optional<double> progress; ///< Its progress role's value, from 0 to 1; none if it has none.
};

/// The most code points the derived tile shows of the app's name; more are cut with an ellipsis.
inline constexpr std::size_t maxTileTitle = 48;
/// The most code points the derived tile shows of the current item's title.
inline constexpr std::size_t maxTileItem = 96;

/// The `tile` form a document writes (`forms.tile.node`).
/// @param document The document.
/// @return Its node, or nullptr if it writes none.
[[nodiscard]] const json* writtenTile(const json& document);

/// The current item of an app: the first state key, by word (playing, current, selected, selection, active, focused)
/// then in the order the state writes them, whose value names an item of a collection with a title role: by the
/// item's identity (`id`, `ref`, the repeat's key) or as the item itself (an object with its title field); only if no
/// key does, a whole number as an index. Generic and deterministic: it reads the shapes and the state only.
/// @param collections The collections.
/// @param state The state, an object (anything else has no current item).
/// @return The item, or std::nullopt if no state key names one.
[[nodiscard]] std::optional<TileItem> currentTileItem(std::span<const Collection> collections, const json& state);

/// The tile derived from an app's shapes: a panel with its icon and name, and, if it has a current item
/// (currentTileItem()), that item's title and a bar of its progress. Every text is literal and bounded (maxTileTitle,
/// maxTileItem), with `{{` broken up so that nothing from the data becomes an expression; colours are the kit's
/// tokens, so the tile follows the app's theme.
/// @param source The app's name, icon, collections and state.
/// @return The tile's root node.
[[nodiscard]] json derivedTile(const TileSource& source);

/// Text as a tile shows it: on one line, `{{` broken up, at most @p most code points (cut with an ellipsis).
/// @param text The text.
/// @param most The most code points.
/// @return The text.
[[nodiscard]] std::string tileText(std::string_view text, std::size_t most);

} // namespace affresco::format
