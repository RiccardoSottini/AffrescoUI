/// @file
/// What a place and a mark read as for the person while they draw (placeCaption(), previewOf()): a container's name,
/// where in it, and what a mark says of the parts it starts from, covers or strikes. Never what a panel shows.

#include "Sketches.hpp"

#include "ViewEngine.hpp"
#include "Places.hpp"
#include "pick/Picks.hpp"

#include "affresco/render/Window.hpp"
#include "affresco/core/Utf8.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

namespace {

constexpr std::size_t maxNameBytes = 80; ///< A name in a caption is cut to this many bytes.

/// An id in words for a caption: "doneColumn" and "done-column" read "Done column".
/// @param id The id.
/// @return The words.
std::string idInWords(std::string_view id) {
	std::string words;
	for(std::size_t i = 0; i < id.size(); ++i) {
		const auto c = static_cast<unsigned char>(id[i]);
		const bool upper = std::isupper(c) != 0, afterLower = i > 0 && std::islower(id[i - 1]) != 0;
		if(c == '-' || c == '_') words += ' ';
		else if(upper && afterLower) words += ' ' + std::string(1, static_cast<char>(std::tolower(c)));
		else words += static_cast<char>(c);
	}
	if(!words.empty()) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
	return cutToCharacter(std::move(words), maxNameBytes);
}

/// A node's name for a caption: its id in words, or else its type.
/// @param node "#id" or anything else.
/// @param type The node's type, or empty.
/// @return The name.
std::string nameOf(const json& node, std::string_view type) {
	if(node.is_string() && node.get_ref<const std::string&>().starts_with('#'))
		return idInWords(std::string_view(node.get_ref<const std::string&>()).substr(1));
	if(type.empty()) return "the screen";
	return idInWords(type);
}

/// A number of a place, read as a count from 1.
/// @param place The place.
/// @param key The key ("index", "of", "row", "column").
/// @return The count, or std::nullopt if the place has no such number.
std::optional<long long> counted(const json& place, const char* key) {
	const auto found = place.find(key);
	if(found == place.end() || !found->is_number_integer()) return std::nullopt;
	return found->get<long long>() + 1;
}

/// A place's relation to the parts beside it, in words: "after X", "at the start", "between two items" and so on.
/// @param place The place.
/// @param relation Its relation ("start", "end", "between", "beside"); any other gives none.
/// @return The words; empty for none.
std::string besideWords(const json& place, std::string_view relation) {
	const json after = place.value("after", json()), before = place.value("before", json());
	if(relation == "end") return after.is_string() ? "after " + nameOf(after, {}) : "at the end";
	if(relation == "start") return before.is_string() ? "before " + nameOf(before, {}) : "at the start";
	if(relation == "between")
		return after.is_string() && before.is_string() ? "after " + nameOf(after, {}) + ", before " + nameOf(before, {})
		                                               : "between two items"; // a new item of a list names no node
	if(relation == "beside") return "beside " + nameOf(place.value("beside", after), {});
	return {};
}

/// Where in its container a place is, in words: next to which parts, which of how many, or which corner.
/// @param place The place.
/// @return The words; empty for none.
std::string whereIn(const json& place) {
	const std::string relation = place.value("relation", std::string());
	if(relation == "anchor") return place.value("edges", std::string());
	std::string where = besideWords(place, relation);
	if(const auto row = counted(place, "row"), column = counted(place, "column"); row && column)
		return (where.empty() ? "" : where + ", ") + "row " + std::to_string(*row) + ", column " +
		       std::to_string(*column);
	if(const auto index = counted(place, "index"), of = counted(place, "of"); !where.empty() && index && of)
		where += " (" + std::to_string(*index) + " of " + std::to_string(*of) + ")"; // with the one to come
	return where;
}

/// The shown panel with this id whose frame holds a point, depth first: a repeat builds one panel per item, all with
/// the node's id, and the one the person drew in is the one under the drawing.
/// @param panel Where to look (it and its descendants).
/// @param id The id.
/// @param at The point, in window units.
/// @return The panel, or nullptr.
const Panel* panelWithIdAt(const Panel& panel, std::string_view id, Vec2 at) {
	if(!panel.isVisible() || !panel.frame().contains(at)) return nullptr;
	if(panel.id() == id) return &panel;
	for(const auto& child : panel.children())
		if(const Panel* found = panelWithIdAt(*child, id, at)) return found;
	return nullptr;
}

/// A place's container's frame: the bounds its record gives, or else its panel's (the one under the drawing when
/// several have its id).
/// @param engine The runtime.
/// @param container The container's record.
/// @param at A point of the region the place was read from, in window units.
/// @return The frame; empty for none.
Rect outlineOf(const ViewEngine& engine, const json& container, Vec2 at) {
	const json bounds = container.value("bounds", json());
	if(bounds.is_array() && bounds.size() == 4 && std::ranges::all_of(bounds, &json::is_number)) {
		const auto corner = [&bounds](std::size_t i) { return bounds[i].get<float>(); };
		return {corner(0), corner(1), corner(0) + corner(2), corner(1) + corner(3)};
	}
	const std::string node = container.value("node", std::string());
	const Panel* panel = engine.window && node.starts_with('#') && node.size() > 1
	                         ? panelWithIdAt(engine.window->root(), std::string_view(node).substr(1), at)
	                         : nullptr;
	if(!panel) panel = panelOfNode(engine, node);
	return panel ? panel->frame() : Rect{};
}

/// The line a place lands on between two parts of a row or a column: across the container, between the part it
/// comes after and the one it comes before.
/// @param engine The runtime.
/// @param place The place.
/// @param outline The container's frame.
/// @return The line, 2 units thick; empty for a place of another kind.
Rect insertionLine(const ViewEngine& engine, const json& place, Rect outline) {
	const std::string axis = place.value("axis", std::string());
	if(axis != "column" && axis != "row") return {};
	const Panel* after = panelOfNode(engine, place.value("after", std::string()));
	const Panel* before = panelOfNode(engine, place.value("before", std::string()));
	if(!after && !before) return {};
	const bool column = axis == "column";
	const auto end = [column](const Rect& frame) { return column ? frame.bottom : frame.right; };
	const auto start = [column](const Rect& frame) { return column ? frame.top : frame.left; };
	const float at = after && before ? (end(after->frame()) + start(before->frame())) / 2.0f
	                 : after         ? end(after->frame())
	                                 : start(before->frame());
	if(column) return {outline.left, at - 1.0f, outline.right, at + 1.0f};
	return {at - 1.0f, outline.top, at + 1.0f, outline.bottom};
}

/* What a mark under way shows */

/// Parts in words for a caption: the first one's name, with the list item it is when its record names one, and how
/// many more.
/// @param parts Pick records.
/// @return "Archive", "Card (item FLO-3)", "Archive and 2 more"; empty for none.
std::string partsWords(const json& parts) {
	if(!parts.is_array() || parts.empty() || !parts[0].is_object()) return {};
	std::string words = nameOf(parts[0].value("node", json()), parts[0].value("type", std::string()));
	if(const json item = parts[0].value("item", json()); item.is_string() || item.is_number_integer())
		words +=
		    " (item " + cutToCharacter(item.is_string() ? item.get<std::string>() : item.dump(), maxNameBytes) + ")";
	if(parts.size() > 1) words += " and " + std::to_string(parts.size() - 1) + " more";
	return words;
}

/// What a cross or a tick shows while it is drawn: the part it strikes outlined, and what it says of it ("Not this:
/// Archive", "Keep this: Archive").
/// @param engine The runtime, its window laid out.
/// @param mark The cross or the tick.
/// @return The preview, or std::nullopt when it strikes no part.
std::optional<PlacePreview> struckPreview(ViewEngine& engine, const Mark& mark) {
	json parts = partsUnder(engine, mark.bounds);
	if(parts.empty())
		if(json part = partAt(engine, struckPoint(mark)); part.is_object()) parts.push_back(std::move(part));
	if(parts.empty() || !parts[0].is_object()) return std::nullopt;
	PlacePreview preview;
	preview.caption = (mark.shape == MarkShape::Tick ? "Keep this: " : "Not this: ") + partsWords(parts);
	preview.outline = outlineOf(engine, parts[0], struckPoint(mark));
	return preview;
}

/// What a region or an arrow says before where it lands: the part an arrow starts from ("From Archive"), or the parts
/// a box, an ellipse or a line covers ("Around Archive").
/// @param engine The runtime.
/// @param mark The mark.
/// @return The words; empty for none.
std::string markedBefore(ViewEngine& engine, const Mark& mark) {
	if(mark.shape == MarkShape::Arrow) {
		const json from = partAt(engine, mark.from);
		return from.is_object() ? "From " + partsWords(json::array({from})) : std::string();
	}
	if(mark.shape == MarkShape::Place) return {};
	const std::string covered = partsWords(partsUnder(engine, mark.bounds));
	return covered.empty() ? covered : "Around " + covered;
}

} // namespace

json partAt(ViewEngine& engine, Vec2 point) {
	const Panel* const part = engine.window ? pickCandidate(engine, engine.window->panelAt(point)) : nullptr;
	return part ? describePick(engine, *part) : json();
}

std::string placeCaption(const json& place) {
	if(!place.is_object() || !place.value("container", json()).is_object()) return {};
	const json& container = place["container"];
	std::string caption = "In " + nameOf(container.value("node", json()), container.value("type", std::string()));
	if(const std::string where = whereIn(place); !where.empty()) caption += " · " + where;
	return caption;
}

std::optional<PlacePreview> previewOf(ViewEngine& engine, const Mark& mark) {
	if(mark.shape == MarkShape::Ink) return std::nullopt;
	if(mark.shape == MarkShape::Cross || mark.shape == MarkShape::Tick) return struckPreview(engine, mark);
	const Rect region = mark.shape == MarkShape::Arrow ? Rect{mark.to.x, mark.to.y, mark.to.x, mark.to.y} : mark.bounds;
	const json places = placesFor(engine, region);
	if(!places.is_array() || places.empty() || !places[0].is_object()) return std::nullopt;
	const json& place = places[0];
	PlacePreview preview;
	const std::string before = markedBefore(engine, mark);
	preview.caption = (before.empty() ? before : before + " · ") + placeCaption(place);
	preview.outline = outlineOf(engine, place.value("container", json::object()),
	                            {(region.left + region.right) / 2.0f, (region.top + region.bottom) / 2.0f});
	preview.line = insertionLine(engine, place, preview.outline);
	return preview;
}

Panel* placeContainer(ViewEngine& engine, Panel* panel) {
	for(; panel; panel = panel->parent()) {
		if(!engine.reconciler.recordOf(panel)) continue;
		const auto children = panel->children();
		if(std::ranges::any_of(children,
		                       [&engine](const auto& child) { return engine.reconciler.recordOf(child.get()); }))
			return panel;
	}
	return nullptr;
}

} // namespace affresco::format
