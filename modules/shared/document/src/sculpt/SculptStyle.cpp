/// @file
/// Style's edits (SculptStyle.hpp): a part's `backdrop`, `color`, `elevation`, its drag's `momentum` and `spring`
/// and its other keys of style (styleKeys), in a JSON document as `add`, `replace` or `remove` operations, in a
/// program as the form's keywords (the drag's map edited in place, every other byte kept).

#include "SculptStyle.hpp"

#include "SculptProgram.hpp"
#include "StylingRules.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

namespace {

/// The length of a literal opaque colour, "#rrggbb".
constexpr std::size_t opaqueHexLength = 7;

/// A plan that does nothing, and says why.
/// @param why The reason, a sentence for the person.
/// @return The plan.
SculptPlan refusal(std::string why) { return {.step = SculptStep::Refuse, .text = std::move(why)}; }

/// What a part is called in a message: its id, else its type.
/// @param node The part's node.
/// @return The name.
std::string nameOf(const json& node) {
	const std::string id = node.value("id", std::string());
	return id.empty() ? node.value("type", std::string("part")) : id;
}

/// Whether a text is a literal colour of hex digits after '#', of a length.
/// @param text The text.
/// @param length Its length, '#' included.
/// @return true if so.
bool hexOf(std::string_view text, std::size_t length) {
	return text.size() == length && text.front() == '#' && std::ranges::all_of(text.substr(1), [](char c) {
		       return std::isxdigit(static_cast<unsigned char>(c)) != 0;
	       });
}

/// A number as the document keeps it: an integer when it is one, so that `8` is written, not `8.0`.
/// @param value The number.
/// @return It.
json numberJson(double value) {
	if(std::nearbyint(value) == value && std::abs(value) < 1e9) // NOLINT(*-magic-numbers): exact as an integer
		return static_cast<long long>(value);
	return value;
}

/// Whether a backdrop asked for is one: null (none), or an object of numbers in their ranges.
/// @param backdrop The backdrop.
/// @return true if so.
bool backdropAllowed(const json& backdrop) {
	if(backdrop.is_null()) return true;
	return backdrop.is_object() && !backdropProblem(backdrop) &&
	       std::ranges::all_of(backdrop.items(), [](const auto& item) { return item.value().is_number(); });
}

/// Whether an elevation asked for is in its range, 0 to maxElevation.
/// @param elevation The elevation.
/// @return true if so.
bool elevationAllowed(double elevation) {
	return std::isfinite(elevation) && elevation >= 0.0 && elevation <= static_cast<double>(maxElevation);
}

/// Whether a value is a number from 0 to a most, or a token (`"@space.m"`).
/// @param value The value.
/// @param most The largest number.
/// @return true if so.
bool sizeOrToken(const json& value, double most) {
	if(value.is_string()) return value.get<std::string>().starts_with('@');
	return value.is_number() && value.get<double>() >= 0.0 && value.get<double>() <= most;
}

/// Why a key of style can't take a value, if it can't: a key of styleKeys, and a value of its kind (null takes it off).
/// @param key The key.
/// @param value The value.
/// @return std::nullopt if it can; else why not, for the person.
std::optional<std::string> notAKey(const std::string& key, const json& value) {
	if(std::ranges::find(styleKeys, key) == styleKeys.end()) return "Style doesn't set " + key + ".";
	if(value.is_null()) return std::nullopt;
	constexpr double mostPixels = 999.0; // a pill's radius, as the format clamps it
	bool fits = false;
	if(key == "opacity") fits = sizeOrToken(value, 1.0);
	else if(key == "font" || key == "textColor") fits = value.is_string() && !value.get<std::string>().empty();
	else if(key == "padding" && value.is_array())
		fits = (value.size() == 2 || value.size() == 4) &&
		       std::ranges::all_of(value, [&](const json& side) { return sizeOrToken(side, mostPixels); });
	else fits = sizeOrToken(value, mostPixels);
	if(fits) return std::nullopt;
	return key == "opacity" ? "An opacity is from 0 to 1." : "That isn't a value " + key + " takes.";
}

/// Why a change can't be made, if it can't: its values in their ranges, a spring that exists.
/// @param change The change.
/// @return std::nullopt if it can be; else why not, for the person.
std::optional<std::string> notAStyle(const StyleChange& change) {
	if(change.reset) return std::nullopt;
	if(!change.backdrop && !change.elevation && !change.momentum && change.keys.empty()) return "Nothing to change.";
	for(const auto& [key, value] : change.keys)
		if(std::optional<std::string> why = notAKey(key, value)) return why;
	if(change.backdrop && !backdropAllowed(*change.backdrop))
		return "A backdrop is a blur from 0 to 48 and a saturation from 0 to 2.";
	if(change.elevation && !elevationAllowed(*change.elevation)) return "An elevation is from 0 to 24.";
	if(change.momentum && !change.momentum->empty() &&
	   std::ranges::find(springNames, *change.momentum) == springNames.end())
		return "A drag's spring is smooth, gentle, snappy or bouncy.";
	return std::nullopt;
}

/// The operations, keyword values and words of one part's change.
struct PartStyle {
	std::vector<json> operations{};      ///< On the JSON document.
	std::vector<KeywordValue> values{};  ///< On the program's form; "drag" holds its whole new map.
	std::optional<std::string> ask{};    ///< Why a request is made instead, if one is.
	std::optional<std::string> refuse{}; ///< Why it is refused, if it is.
};

/// An operation on a key of a part: `add` (also a replace, as RFC 6902's add does), or `remove`.
/// @param part The part.
/// @param key The key's path under the part ("/backdrop", "/drag/spring").
/// @param value The value, or null to remove it.
/// @return The operation.
json operation(const Part& part, const std::string& key, const json& value) {
	if(value.is_null()) return {{"op", "remove"}, {"path", part.pointer + key}};
	return {{"op", "add"}, {"path", part.pointer + key}, {"value", value}};
}

/// A backdrop as a program writes it: `{:blur 20}`, `{:blur 20 :saturation 1.2}`.
/// @param backdrop The backdrop, an object of numbers.
/// @return The text.
std::string backdropText(const json& backdrop) {
	std::string text = "{";
	for(const auto& [key, value] : backdrop.items())
		text.append(text.size() > 1 ? " :" : ":")
		    .append(key)
		    .append(" ")
		    .append(numberJson(value.get<double>()).dump());
	return text + "}";
}

/// Plans a part's backdrop, and the see-through colour it needs: a literal "#rrggbb" gets translucentAlpha; a
/// colour of a theme or a binding asks instead. Taking it off makes a colour so made opaque again.
/// @param part The part.
/// @param backdrop The backdrop, or null to take it off.
/// @param style Gets the operations and values.
void planBackdrop(const Part& part, const json& backdrop, PartStyle& style) {
	const json current = part.node->value("backdrop", json());
	const json color = part.node->value("color", json());
	const std::string colorText = color.is_string() ? color.get<std::string>() : std::string();
	if(backdrop.is_null()) {
		if(current.is_null()) return;
		style.operations.push_back(operation(part, "/backdrop", json()));
		style.values.push_back({.part = &part, .value = "", .key = "backdrop"});
		if(hexOf(colorText, opaqueHexLength + translucentAlpha.size()) && colorText.ends_with(translucentAlpha)) {
			const std::string opaque = colorText.substr(0, opaqueHexLength);
			style.operations.push_back(operation(part, "/color", opaque));
			style.values.push_back({.part = &part, .value = lisp::keywordValueText(opaque), .key = "color"});
		}
		return;
	}
	if(current == backdrop) return;
	if(!color.is_null() && !hexOf(colorText, opaqueHexLength) &&
	   !hexOf(colorText, opaqueHexLength + translucentAlpha.size())) {
		style.ask = "its colour comes from a theme or a binding, so it needs a see-through colour of its own";
		return;
	}
	style.operations.push_back(operation(part, "/backdrop", backdrop));
	style.values.push_back({.part = &part, .value = backdropText(backdrop), .key = "backdrop"});
	if(hexOf(colorText, opaqueHexLength)) { // opaque: nothing behind would show
		const std::string seeThrough = colorText + std::string(translucentAlpha);
		style.operations.push_back(operation(part, "/color", seeThrough));
		style.values.push_back({.part = &part, .value = lisp::keywordValueText(seeThrough), .key = "color"});
	}
}

/// Plans a part's elevation.
/// @param part The part.
/// @param elevation The elevation; 0 takes it off.
/// @param style Gets the operations and values.
void planElevation(const Part& part, double elevation, PartStyle& style) {
	const json current = part.node->value("elevation", json());
	const json value = elevation > 0.0 ? numberJson(elevation) : json();
	if(current == value) return;
	style.operations.push_back(operation(part, "/elevation", value));
	style.values.push_back({.part = &part, .value = value.is_null() ? "" : value.dump(), .key = "elevation"});
}

/// A key's value as a program writes it: a token bare (`@accent`), anything else as the notation does.
/// @param value The value.
/// @return The text.
std::string keyText(const json& value) {
	if(value.is_string() && value.get<std::string>().starts_with('@')) return value.get<std::string>();
	return lisp::keywordValueText(value);
}

/// Plans one key of style on a part.
/// @param part The part.
/// @param key The key.
/// @param value Its value, or null to take it off.
/// @param style Gets the operations and values.
void planKey(const Part& part, const std::string& key, const json& value, PartStyle& style) {
	if(part.node->value(key, json()) == value) return;
	style.operations.push_back(operation(part, "/" + key, value));
	style.values.push_back({.part = &part, .value = value.is_null() ? "" : keyText(value), .key = key});
}

/// Past the spaces and commas from a place in a text.
/// @param text The text.
/// @param at The place.
/// @return The first place after it that is neither.
std::size_t pastSpaces(std::string_view text, std::size_t at) {
	while(at < text.size() && (std::isspace(static_cast<unsigned char>(text[at])) != 0 || text[at] == ',')) ++at;
	return at;
}

/// A drag map's entries but its momentum and spring, each a key and a value as written, joined by spaces.
/// @param map The map's text, `{...}`.
/// @return The entries, or std::nullopt if they aren't written as keys and values.
std::optional<std::string> entriesButMomentum(std::string_view map) {
	std::string kept;
	for(std::size_t at = pastSpaces(map, 1); at < map.size() - 1;) {
		const std::optional<std::size_t> keyEnd = formEnd(map, at);
		const std::size_t valueStart = keyEnd ? pastSpaces(map, *keyEnd) : map.size();
		const std::optional<std::size_t> valueEnd =
		    valueStart < map.size() - 1 ? formEnd(map, valueStart) : std::nullopt;
		if(!keyEnd || !valueEnd || *valueEnd > map.size() - 1) return std::nullopt;
		const std::string_view key = map.substr(at, *keyEnd - at);
		if(key != ":momentum" && key != ":spring")
			kept.append(kept.empty() ? "" : " ").append(map.substr(at, *valueEnd - at));
		at = pastSpaces(map, *valueEnd);
	}
	return kept;
}

/// A program's drag map with its momentum and spring as asked, every other entry as written.
/// @param map The map's text, `{...}`.
/// @param spring The spring's name, or "" for no momentum.
/// @return The new text, or std::nullopt if the map isn't written as one.
std::optional<std::string> withMomentum(std::string_view map, const std::string& spring) {
	if(map.size() < 2 || map.front() != '{' || map.back() != '}') return std::nullopt;
	const std::optional<std::string> kept = entriesButMomentum(map);
	if(!kept) return std::nullopt;
	std::string text = "{" + *kept;
	if(!spring.empty()) {
		text.append(kept->empty() ? "" : " ").append(":momentum true");
		if(spring != springNames.front()) text.append(" :spring ").append(spring);
	}
	return text + "}";
}

/// Plans a part's momentum: its drag's `momentum` and `spring`.
/// @param documents The document.
/// @param part The part.
/// @param spring The spring's name, or "" for none.
/// @param style Gets the operations and values, or why it is refused or asked.
void planMomentum(const SculptDocuments& documents, const Part& part, const std::string& spring, PartStyle& style) {
	const json drag = part.node->value("drag", json());
	if(!drag.is_object()) {
		style.refuse = "Only a part that can be dragged has momentum.";
		return;
	}
	const json momentum = spring.empty() ? json() : json(true);
	const json named = spring.empty() || spring == springNames.front() ? json() : json(spring);
	// A key that is missing reads as null, so a null asked for where none is written changes nothing
	const bool momentumChanges = drag.value("momentum", json()) != momentum;
	const bool springChanges = drag.value("spring", json()) != named;
	if(!momentumChanges && !springChanges) return;
	if(momentumChanges) style.operations.push_back(operation(part, "/drag/momentum", momentum));
	if(springChanges) style.operations.push_back(operation(part, "/drag/spring", named));
	if(!documents.source->contains("program")) return;
	const WrittenValue written = keywordText(*documents.source, part, "drag");
	if(written.why || !written.text) {
		style.ask = written.why.value_or("its drag isn't written on its form");
		return;
	}
	std::optional<std::string> map = withMomentum(*written.text, spring);
	if(!map) {
		style.ask = "its drag isn't written as a map";
		return;
	}
	style.values.push_back({.part = &part, .value = std::move(*map), .key = "drag"});
}

/// An elevation's change in words: "raised filterMenu to 8", "lower this part flat".
/// @param elevation The elevation; 0 is flat.
/// @param names The parts, by name.
/// @param asked Whether the words ask for it, rather than tell what was done.
/// @return The words.
std::string elevationWords(double elevation, const std::string& names, bool asked) {
	if(elevation <= 0.0) return (asked ? "lower " : "lowered ") + names + " flat";
	return (asked ? "raise " : "raised ") + names + " to " + numberJson(elevation).dump();
}

/// A momentum's change in words: "gave card gentle momentum", "take the momentum off this part".
/// @param spring The spring's name, or "" for none.
/// @param names The parts, by name.
/// @param asked Whether the words ask for it, rather than tell what was done.
/// @return The words.
std::string momentumWords(const std::string& spring, const std::string& names, bool asked) {
	if(spring.empty()) return (asked ? "take the momentum off " : "took the momentum off ") + names;
	return (asked ? "give " : "gave ") + names + " " + spring + " momentum";
}

/// A key's change in words: "set card's radius to 8", "take the text colour off this part".
/// @param key The key.
/// @param value Its value, or null for none.
/// @param names The parts, by name.
/// @param asked Whether the words ask for it, rather than tell what was done.
/// @return The words.
std::string keyWords(const std::string& key, const json& value, const std::string& names, bool asked) {
	const std::string spoken = key == "textColor" ? "text colour" : key;
	if(value.is_null()) return (asked ? "take the " : "took the ") + spoken + " off " + names;
	const std::string shown = value.is_string() ? value.get<std::string>() : value.dump();
	return "set " + names + "'s " + spoken + " to " + shown;
}

/// What a change does, in words: "made filterMenu translucent and raised it to 8" for the revision's message, or
/// "make this part translucent" for a request.
/// @param change The change.
/// @param names The parts, by name.
/// @param asked Whether the words ask for it, rather than tell what was done.
/// @return The words.
std::string changeWords(const StyleChange& change, const std::string& names, bool asked) {
	if(change.reset) return "reset " + names + "'s style";
	std::vector<std::string> phrases;
	if(change.backdrop)
		phrases.push_back((asked ? "make " : "made ") + names +
		                  (change.backdrop->is_null() ? " opaque" : " translucent"));
	if(change.elevation) phrases.push_back(elevationWords(*change.elevation, names, asked));
	if(change.momentum) phrases.push_back(momentumWords(*change.momentum, names, asked));
	for(const auto& [key, value] : change.keys) phrases.push_back(keyWords(key, value, names, asked));
	std::string text;
	for(std::size_t i = 0; i < phrases.size(); ++i)
		text.append(i == 0 ? "" : i + 1 == phrases.size() ? " and " : ", ").append(phrases[i]);
	return text;
}

/// A request for the assistant: the change asked in a sentence, and why the gesture can't make it.
/// @param change The change.
/// @param addresses The parts it is about.
/// @param why Why not.
/// @return The plan.
SculptPlan request(const StyleChange& change, std::span<const std::string> addresses, const std::string& why) {
	std::string text = changeWords(change, addresses.size() == 1 ? "this part" : "these parts", true);
	text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
	return {.step = SculptStep::Ask,
	        .text = text + " (" + why + ")",
	        .parts = std::vector<std::string>(addresses.begin(), addresses.end())};
}

/// The parts a gesture names, each once, in the order named.
/// @param documents The document.
/// @param addresses The parts' addresses.
/// @param gesture The gesture in words, for a request.
/// @return The parts, or the plan that ends the gesture (a refusal, or a request for the assistant).
std::variant<std::vector<Part>, SculptPlan>
styleParts(const SculptDocuments& documents, std::span<const std::string> addresses, const std::string& gesture) {
	std::vector<Part> parts;
	parts.reserve(addresses.size());
	for(const std::string& address : addresses) {
		std::variant<Part, SculptPlan> found = keyPart(documents, address, gesture);
		if(SculptPlan* ended = std::get_if<SculptPlan>(&found)) return std::move(*ended);
		Part& part = std::get<Part>(found);
		if(std::ranges::none_of(parts, [&](const Part& seen) { return seen.pointer == part.pointer; }))
			parts.push_back(std::move(part));
	}
	return parts;
}

/// Every part's change, together.
struct PartsStyle {
	json patch = json::array();          ///< The operations on the JSON document.
	std::vector<KeywordValue> values{};  ///< The keyword values on the program's forms.
	std::string names{};                 ///< The parts changed, by name, for the message.
	std::optional<std::string> ask{};    ///< Why a request is made instead, if one is.
	std::optional<std::string> refuse{}; ///< Why it is refused, if it is.
};

/// What a reset takes off a part: each key of style it has of its own, its backdrop, elevation and momentum.
/// @param node The part's node.
/// @return The change.
StyleChange resetOf(const json& node) {
	StyleChange change;
	if(node.contains("backdrop")) change.backdrop = json();
	if(node.contains("elevation")) change.elevation = 0.0;
	const json drag = node.value("drag", json());
	if(drag.is_object() && (drag.contains("momentum") || drag.contains("spring"))) change.momentum = "";
	for(const std::string_view key : styleKeys)
		if(node.contains(key)) change.keys.emplace(key, json());
	return change;
}

/// Plans a change on each part, and gathers the plans.
/// @param documents The document.
/// @param parts The parts.
/// @param change The change.
/// @return The parts' operations, values and names, or why it is refused or asked.
PartsStyle planParts(const SculptDocuments& documents, const std::vector<Part>& parts, const StyleChange& change) {
	PartsStyle all;
	for(const Part& part : parts) {
		PartStyle style;
		const StyleChange own = change.reset ? resetOf(*part.node) : change;
		if(own.backdrop) planBackdrop(part, *own.backdrop, style);
		if(own.elevation) planElevation(part, *own.elevation, style);
		if(own.momentum) planMomentum(documents, part, *own.momentum, style);
		for(const auto& [key, value] : own.keys) planKey(part, key, value, style);
		if(style.refuse) return {.refuse = std::move(style.refuse)};
		if(style.ask && !all.ask) all.ask = std::move(style.ask);
		if(style.operations.empty()) continue;
		all.names.append(all.names.empty() ? "" : ", ").append(nameOf(*part.node));
		for(json& op : style.operations) all.patch.push_back(std::move(op));
		for(KeywordValue& value : style.values) all.values.push_back(std::move(value));
	}
	return all;
}

} // namespace

SculptPlan planStyle(const SculptDocuments& documents, std::span<const std::string> addresses,
                     const StyleChange& change) {
	if(addresses.empty() || addresses.size() > maxSculptParts)
		return refusal("A gesture styles 1 to " + std::to_string(maxSculptParts) + " parts.");
	if(std::optional<std::string> why = notAStyle(change)) return refusal(std::move(*why));
	std::string gesture = changeWords(change, addresses.size() == 1 ? "this part" : "these parts", true);
	gesture[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(gesture[0])));
	std::variant<std::vector<Part>, SculptPlan> found = styleParts(documents, addresses, gesture);
	if(SculptPlan* ended = std::get_if<SculptPlan>(&found)) return std::move(*ended);
	PartsStyle all = planParts(documents, std::get<std::vector<Part>>(found), change);
	if(all.refuse) return refusal(std::move(*all.refuse));
	if(all.ask) return request(change, addresses, *all.ask);
	if(all.patch.empty()) return refusal(change.reset ? "It has no style of its own." : "It is styled so already.");
	SculptPlan plan{
	    .step = SculptStep::Edit, .patch = std::move(all.patch), .text = changeWords(change, all.names, false)};
	if(!documents.source->contains("program")) return plan;
	return programKeyword(documents, all.values, {}, std::move(plan)); // the drag's whole map is one of them
}

} // namespace affresco::format
