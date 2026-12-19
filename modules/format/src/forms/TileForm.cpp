/// @file
/// The `tile` form (TileForm.hpp): the one a document writes, else one derived from its shapes and state.

#include "TileForm.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The words that make a state key a current item's, the strongest first.
constexpr std::array<std::string_view, 6> currentWords{"playing",   "current", "selected",
                                                       "selection", "active",  "focused"};

/// Tells whether a name holds a word, whole: at its start or after a capital or a non-letter, and not followed by a
/// lower-case letter ("playingTrack" and "track_selected" hold theirs, "unselected" doesn't).
/// @param name The name ("playingTrack").
/// @param word The word, in lower case.
/// @return Whether it does.
bool holdsWord(std::string_view name, std::string_view word) {
	const auto lower = [](char letter) {
		return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
	};
	const auto isLower = [](char letter) { return letter >= 'a' && letter <= 'z'; };
	for(std::size_t at = 0; at + word.size() <= name.size(); ++at) {
		const bool starts = at == 0 || !isLower(name[at - 1]) || (name[at] >= 'A' && name[at] <= 'Z');
		const std::size_t end = at + word.size();
		if(!starts || (end < name.size() && isLower(name[end]))) continue;
		if(std::ranges::equal(name.substr(at, word.size()), word, {}, lower)) return true;
	}
	return false;
}

/// How strongly a state key names the current item: the index of its word in currentWords.
/// @param name The key.
/// @return The index, or std::nullopt if it holds none of the words.
std::optional<std::size_t> currentRank(std::string_view name) {
	for(std::size_t rank = 0; rank < currentWords.size(); ++rank)
		if(holdsWord(name, currentWords[rank])) return rank;
	return std::nullopt;
}

/// The field that identifies a collection's items: its identity when it is a field's name, else `id`.
/// @param shape The collection's shape.
/// @return The field.
std::string identityField(const Shape& shape) {
	if(shape.identity.empty() || shape.identity.contains("{{")) return "id";
	const std::string_view identity = shape.identity;
	const std::size_t dot = identity.rfind('.');
	return std::string(dot == std::string_view::npos ? identity : identity.substr(dot + 1));
}

/// The item at an index a state value gives.
/// @param items The items, an array.
/// @param value The state value.
/// @return The item, or nullptr if the value isn't an index of one.
const json* indexedItem(const json& items, const json& value) {
	if(!value.is_number_integer() || value.get<std::int64_t>() < 0) return nullptr;
	const auto index = value.get<std::uint64_t>();
	return std::cmp_less(index, items.size()) ? &items[static_cast<std::size_t>(index)] : nullptr;
}

/// The item of a collection a state value names: matched by identity or as the item itself, else (@p byIndex) as
/// an index.
/// @param collection The collection; its shape has a title role.
/// @param value The state value.
/// @param byIndex true to take a whole number as an index too: the weaker match, tried after every other.
/// @return The item, or nullptr if the value names none.
const json* namedItem(const Collection& collection, const json& value, bool byIndex) {
	if(!collection.items.is_array() || value.is_null() || value.is_boolean()) return nullptr;
	const std::string identity = identityField(collection.shape);
	const json* wanted = &value;
	if(value.is_object()) {
		const auto own = value.find(identity);
		if(own == value.end()) return collection.shape.roles.contains("title") ? &value : nullptr;
		wanted = &*own;
	}
	for(const json& item : collection.items)
		if(item.is_object() && item.contains(identity) && item[identity] == *wanted) return &item;
	if(value.is_object()) return &value;
	return byIndex ? indexedItem(collection.items, value) : nullptr;
}

/// A role's field in an item, as text: a field name or an expression (which a tile can't evaluate: none).
/// @param shape The collection's shape.
/// @param item The item.
/// @param role The role.
/// @return The value, or nullptr if the item has none.
const json* roleValue(const Shape& shape, const json& item, std::string_view role) {
	const auto field = shape.roles.find(role);
	if(field == shape.roles.end() || !item.is_object() || field->second.contains("{{")) return nullptr;
	const auto value = item.find(field->second);
	return value == item.end() ? nullptr : &*value;
}

/// An item as a tile shows it: its title and its progress, from 0 to 1 (a value above 1 is read as a percentage).
/// @param shape Its collection's shape.
/// @param item The item.
/// @return The tile's item.
TileItem tileItemOf(const Shape& shape, const json& item) {
	TileItem shown;
	if(const json* title = roleValue(shape, item, "title"); title && title->is_string())
		shown.title = tileText(title->get_ref<const std::string&>(), maxTileItem);
	if(const json* progress = roleValue(shape, item, "progress"); progress && progress->is_number()) {
		const double value = progress->get<double>();
		if(std::isfinite(value)) shown.progress = std::clamp(value > 1.0 ? value / 100.0 : value, 0.0, 1.0);
	}
	return shown;
}

/// A label of the derived tile.
/// @param id Its id.
/// @param text Its text.
/// @param color Its text colour, a kit token.
/// @param anchors Its anchors.
/// @param height Its height.
/// @return The node.
json tileLabel(std::string_view id, const std::string& text, std::string_view color, json anchors, int height) {
	json label = {{"type", "label"}, {"id", id}, {"text", text}, {"textColor", color}, {"anchors", std::move(anchors)},
	              {"height", height}};
	if(height > 24) label["wrap"] = true; // room for two lines
	return label;
}

/// The bar of the derived tile that shows a progress.
/// @param progress From 0 to 1.
/// @return The node.
json progressBar(double progress) {
	const long percent = std::lround(progress * 100.0);
	json done = {{"id", "tileProgressDone"},
	             {"color", "@kit.primary"},
	             {"radius", 2},
	             {"anchors", {{"left", 0}, {"top", 0}, {"bottom", 0}}},
	             {"width", std::to_string(percent) + "%"}};
	return {{"id", "tileProgress"}, {"color", "@kit.border"},
	        {"radius", 2},          {"anchors", {{"left", 16}, {"right", 16}, {"bottom", 16}}},
	        {"height", 4},          {"children", json::array({std::move(done)})}};
}

} // namespace

const json* writtenTile(const json& document) {
	if(!document.is_object()) return nullptr;
	const auto forms = document.find("forms");
	if(forms == document.end() || !forms->is_object()) return nullptr;
	const auto tile = forms->find("tile");
	if(tile == forms->end() || !tile->is_object()) return nullptr;
	const auto node = tile->find("node");
	return node != tile->end() && node->is_object() ? &*node : nullptr;
}

std::optional<TileItem> currentTileItem(std::span<const Collection> collections, const json& state) {
	if(!state.is_object()) return std::nullopt;
	std::vector<std::pair<std::size_t, const json*>> keys; // rank, value; in the state's order within a rank
	for(const auto& [key, value] : state.items())
		if(const auto rank = currentRank(key)) keys.emplace_back(*rank, &value);
	std::ranges::stable_sort(keys, {}, &std::pair<std::size_t, const json*>::first);
	for(const bool byIndex : {false, true}) // a key naming an item by identity wins over one that may be an index
		for(const auto& [rank, value] : keys)
			for(const Collection& collection : collections) {
				if(!collection.shape.roles.contains("title")) continue;
				if(const json* item = namedItem(collection, *value, byIndex)) {
					TileItem shown = tileItemOf(collection.shape, *item);
					if(!shown.title.empty()) return shown;
				}
			}
	return std::nullopt;
}

json derivedTile(const TileSource& source) {
	const bool icon = !source.icon.empty();
	const int textLeft = icon ? 68 : 16;
	json children = json::array();
	if(icon)
		children.push_back({{"type", "image"},
		                    {"id", "tileIcon"},
		                    {"file", source.icon},
		                    {"fit", "contain"},
		                    {"anchors", {{"left", 16}, {"top", 16}}},
		                    {"width", 40},
		                    {"height", 40}});
	children.push_back(tileLabel("tileTitle", tileText(source.title, maxTileTitle), "@kit.text",
	                             {{"left", textLeft}, {"right", 16}, {"top", 24}}, 24));
	const std::optional<TileItem> item =
	    source.state ? currentTileItem(source.collections, *source.state) : std::nullopt;
	if(item) {
		children.push_back(
		    tileLabel("tileItem", item->title, "@kit.body", {{"left", 16}, {"right", 16}, {"top", 68}}, 44));
		if(item->progress) children.push_back(progressBar(*item->progress));
	}
	return {{"id", "tile"}, {"color", "@kit.surface"}, {"children", std::move(children)}};
}

std::string tileText(std::string_view text, std::size_t most) {
	std::string shown;
	shown.reserve(std::min(text.size(), most * 4U));
	std::size_t points = 0;
	for(const char letter : text) {
		const auto byte = static_cast<unsigned char>(letter);
		const bool starts = (byte & 0xC0U) != 0x80U; // not a UTF-8 continuation byte
		if(starts && ++points > most) {
			while(!shown.empty() && shown.back() == ' ') shown.pop_back();
			return shown + "\xE2\x80\xA6"; // …
		}
		if(byte < 0x20U) shown.push_back(' '); // a line break or a control: one line
		else if(byte == '{' && !shown.empty() && shown.back() == '{') shown += " {";
		else shown.push_back(letter);
	}
	return shown;
}

} // namespace affresco::format
