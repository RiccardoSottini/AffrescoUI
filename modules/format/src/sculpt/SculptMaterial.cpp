/// @file
/// Pigments' edits (SculptMaterial.hpp): a material on parts, in a JSON document as `add` or `remove` of their
/// `material`, in a program as the forms' `:material`; and the light's angle token, in `tokens` or a `deftokens`.

#include "SculptMaterial.hpp"

#include "SculptProgram.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::string_view lightToken = "kit.lightAngle";    ///< The token the light's angle is.
constexpr std::string_view lightKeyword = ":kit.lightAngle"; ///< How a program's `deftokens` writes it.
constexpr std::string_view tokensEntry = "tokens.";          ///< How a `deftokens` entry's name starts.
constexpr double fullTurn = 360.0;                           ///< Degrees in a turn.

/// A plan that does nothing, and says why.
/// @param why The reason, a sentence for the person.
/// @return The plan.
SculptPlan refusal(std::string why) { return {.step = SculptStep::Refuse, .text = std::move(why)}; }

/// Whether a text may be a material's name or a key it tunes: letters, digits, '-', '_' and '.', at most
/// maxMaterialName bytes.
/// @param text The text.
/// @return true if so.
bool nameLike(std::string_view text) {
	return !text.empty() && text.size() <= maxMaterialName && std::ranges::all_of(text, [](char c) {
		return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_' || c == '.';
	});
}

/// Why a material's `{use, ...}` can't be set, if it can't: it names a material and tunes it with numbers.
/// @param material The object.
/// @return std::nullopt if it can be; else why not, for the person.
std::optional<std::string> notTuning(const json& material) {
	const auto use = material.find("use");
	if(use == material.end() || !use->is_string() || !nameLike(use->get_ref<const std::string&>()))
		return "A material's values say which material they tune, by its name.";
	for(const auto& [key, value] : material.items()) {
		if(key == "use") continue;
		if(!nameLike(key) || !value.is_number() || !std::isfinite(value.get<double>()))
			return "A material's values are numbers.";
	}
	return std::nullopt;
}

/// Why a gesture's material can't be set, if it can't.
/// @param material The gesture's value.
/// @return std::nullopt for a name, `{use, ...}` with numbers, or null; else why not, for the person.
std::optional<std::string> notAMaterial(const json& material) {
	if(material.is_null()) return std::nullopt;
	if(material.is_string()) {
		if(nameLike(material.get_ref<const std::string&>())) return std::nullopt;
		return "A material's name is a word of letters and digits.";
	}
	if(!material.is_object() || material.size() > maxMaterialValues)
		return "A material is a name, a name with values, or none.";
	return notTuning(material);
}

/// A number as a person reads it, and as a program writes it: "2", "0.5".
/// @param value The number.
/// @return Its text.
std::string numberText(double value) {
	if(std::nearbyint(value) == value && std::abs(value) < 1e15) // NOLINT(*-magic-numbers): exact as an integer
		return std::to_string(static_cast<long long>(value));
	return json(value).dump();
}

/// A number as the document keeps it: an integer when it is one, so that `2` is written, not `2.0`.
/// @param value The number.
/// @return It.
json numberJson(double value) {
	if(std::nearbyint(value) == value && std::abs(value) < 1e15) // NOLINT(*-magic-numbers): exact as an integer
		return static_cast<long long>(value);
	return value;
}

/// What a tuned value of a material is called in a sentence: a weight's or a frost's name, or the key and number.
/// @param key The key.
/// @param value Its number.
/// @return The phrase ("heavy", "frosted", "rim 2").
std::string tunedWords(const std::string& key, const json& value) {
	const double number = value.get<double>();
	struct Named {
		double value;          ///< The value.
		std::string_view name; ///< What it is called.
	};
	constexpr auto weights = std::to_array<Named>(
	    {{0.5, "light"}, {1.0, "of normal weight"}, {2.0, "heavy"}, {4.0, "very heavy"}}); // the Pigments chips
	constexpr auto frosts = std::to_array<Named>({{8.0, "clear"}, {20.0, "frosted"}, {36.0, "heavily frosted"}});
	const auto named = [&](std::span<const Named> names) -> std::optional<std::string> {
		const auto found = std::ranges::find(names, number, &Named::value);
		if(found == names.end()) return std::nullopt;
		return std::string(found->name);
	};
	if(key == "mass") return named(weights).value_or("of weight " + numberText(number));
	if(key == "blur") return named(frosts).value_or("frosted " + numberText(number));
	return key + " " + numberText(number);
}

/// Joins phrases as a sentence lists them: "a", "a and b", "a, b and c".
/// @param phrases The phrases.
/// @return The list.
std::string listed(const std::vector<std::string>& phrases) {
	std::string text;
	for(std::size_t i = 0; i < phrases.size(); ++i) {
		if(i > 0) text += i + 1 == phrases.size() ? " and " : ", ";
		text += phrases[i];
	}
	return text;
}

/// What a material makes a part, in words: "glass", "paper and heavy", "plain" for none.
/// @param material A valid gesture's value (notAMaterial()).
/// @return The words.
std::string materialWords(const json& material) {
	if(material.is_null()) return "plain";
	if(material.is_string()) return material.get<std::string>();
	std::vector<std::string> phrases{material.at("use").get<std::string>()};
	for(const auto& [key, value] : material.items())
		if(key != "use") phrases.push_back(tunedWords(key, value));
	return listed(phrases);
}

/// What a part is called in a message: "the " and its id in words ("filterMenu" is "the filter menu"), else its type.
/// @param node The part's node.
/// @return The name.
std::string spokenName(const json& node) {
	const std::string id = node.value("id", std::string());
	if(id.empty()) return "the " + node.value("type", std::string("part"));
	std::string words = "the ";
	for(std::size_t i = 0; i < id.size(); ++i) {
		const char c = id[i];
		const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
		if(c == '-' || c == '_') {
			words += ' ';
		} else if(upper && i > 0 && std::islower(static_cast<unsigned char>(id[i - 1])) != 0) {
			words += ' ';
			words += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		} else {
			words += c;
		}
	}
	return words;
}

/// The JSON operation that gives a part a material, if it changes.
/// @param part The part.
/// @param material The value, null to take it off.
/// @return The operation, or null if the part is already so.
json materialOperation(const Part& part, const json& material) {
	const auto written = part.node->find("material");
	if(material.is_null())
		return written == part.node->end() ? json() : json{{"op", "remove"}, {"path", part.pointer + "/material"}};
	if(written != part.node->end() && *written == material) return {};
	return {{"op", "add"}, {"path", part.pointer + "/material"}, {"value", material}};
}

/// A material as a program's `:material` writes it: a name as a string, `{use, ...}` as a map that names its
/// material first (the notation's own writer would make it a `(node :use ...)` form, which reads as a part).
/// @param material The value, checked by notAMaterial(), not null.
/// @return The text, as a `{"$form": text}` for lisp::keywordValueText().
json materialForm(const json& material) {
	if(!material.is_object()) return material;
	std::string text = "{:use " + lisp::keywordValueText(material.at("use"));
	for(const auto& [key, value] : material.items())
		if(key != "use") text += " :" + key + " " + numberText(value.get<double>());
	return json{{"$form", text + "}"}};
}

/// Where the light comes from, in words.
/// @param angle Degrees clockwise from the top, in [0, 360).
/// @return "the top left", or the angle in degrees.
std::string lightWords(double angle) {
	struct Named {
		double angle;          ///< The angle.
		std::string_view name; ///< Where that is.
	};
	constexpr auto places = std::to_array<Named>({{0.0, "the top"},
	                                              {45.0, "the top right"},
	                                              {90.0, "the right"},
	                                              {135.0, "the bottom right"},
	                                              {180.0, "the bottom"},
	                                              {225.0, "the bottom left"},
	                                              {270.0, "the left"},
	                                              {315.0, "the top left"}});
	for(const Named& place : places)
		if(place.angle == angle) return std::string(place.name);
	return numberText(angle) + " degrees";
}

/// A program's `deftokens` entries that name the light's token, by file and entry.
/// @param program The program section.
/// @return The entries, with their texts.
std::vector<std::pair<std::pair<std::string, std::string>, const std::string*>> lightEntries(const json& program) {
	std::vector<std::pair<std::pair<std::string, std::string>, const std::string*>> found;
	for(const auto& [file, entries] : program.items()) {
		if(!entries.is_object()) continue;
		for(const auto& [name, text] : entries.items())
			if(name.starts_with(tokensEntry) && text.is_string() &&
			   text.get_ref<const std::string&>().contains(lightKeyword))
				found.push_back({{file, name}, &text.get_ref<const std::string&>()});
	}
	return found;
}

/// Where a plain number written at a place of a text ends: digits, a point, and a sign first.
/// @param text The text.
/// @param start Where the number starts.
/// @return The place after it; `start` when no number is written there.
std::size_t numberEnd(std::string_view text, std::size_t start) {
	std::size_t end = start;
	while(end < text.size() && (std::isdigit(static_cast<unsigned char>(text[end])) != 0 || text[end] == '.' ||
	                            (end == start && text[end] == '-')))
		++end;
	return end;
}

/// A `deftokens` text with the light's number replaced, where it writes it once as a plain number.
/// @param text The text.
/// @param angle The new number's text.
/// @return The new text, or std::nullopt if the token isn't written once as a number.
std::optional<std::string> withLightAngle(const std::string& text, const std::string& angle) {
	const std::size_t at = text.find(lightKeyword);
	if(at == std::string::npos || text.find(lightKeyword, at + 1) != std::string::npos) return std::nullopt;
	std::size_t start = at + lightKeyword.size();
	if(start >= text.size() || std::isspace(static_cast<unsigned char>(text[start])) == 0) return std::nullopt;
	while(start < text.size() && std::isspace(static_cast<unsigned char>(text[start])) != 0) ++start;
	const std::size_t end = numberEnd(text, start);
	if(end == start || (end < text.size() && !std::string_view("})] \t\r\n,").contains(text[end]))) return std::nullopt;
	return text.substr(0, start) + angle + text.substr(end);
}

/// Plans the light in a program: its `deftokens` edited, or a new one added.
/// @param documents The document.
/// @param written Whether the document gives the token already.
/// @param angle The angle.
/// @param asJson The gesture's JSON plan.
/// @return The plan, or a request.
SculptPlan programLight(const SculptDocuments& documents, bool written, double angle, SculptPlan asJson) {
	const json& program = documents.source->at("program");
	std::map<std::pair<std::string, std::string>, std::string> texts;
	std::map<std::pair<std::string, std::string>, std::string> added;
	if(written) {
		const auto entries = lightEntries(program);
		if(entries.size() != 1) return askInstead(asJson, {}, "its light isn't written in one deftokens");
		std::optional<std::string> text = withLightAngle(*entries.front().second, numberText(angle));
		if(!text) return askInstead(asJson, {}, "its light isn't written as a plain number");
		texts[entries.front().first] = std::move(*text);
		return landed(documents, texts, added, std::move(asJson), {});
	}
	std::string file;
	for(const auto& [name, entries] : program.items()) { // beside its other tokens, else in its first file
		if(!entries.is_object()) continue;
		if(file.empty()) file = name;
		bool tokens = false;
		for(const auto& [entry, text] : entries.items()) tokens = tokens || entry.starts_with(tokensEntry);
		if(tokens) {
			file = name;
			break;
		}
	}
	if(file.empty()) return askInstead(asJson, {}, "it has no file to write it in");
	std::string name = "light";
	for(int n = 2; program.at(file).contains(std::string(tokensEntry) + name); ++n) name = "light" + std::to_string(n);
	added[{file, std::string(tokensEntry) + name}] = "(deftokens " + name +
	                                                 " \"Where the window's one light comes from.\"\n  {" +
	                                                 std::string(lightKeyword) + " " + numberText(angle) + "})";
	return landed(documents, texts, added, std::move(asJson), {});
}

/// The parts a material gesture names, each once, in the order named.
/// @param documents The document.
/// @param addresses The parts' addresses.
/// @param gesture The gesture in words, for a request.
/// @return The parts, or the plan that ends the gesture (a refusal, or a request for the assistant).
std::variant<std::vector<Part>, SculptPlan>
materialParts(const SculptDocuments& documents, std::span<const std::string> addresses, const std::string& gesture) {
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

/// Plans a material in a program: `:material` on each part's form, as tucking writes `:tucked`.
/// @param documents The document, a program.
/// @param changing The parts whose material changes.
/// @param material The value, null to take it off.
/// @param asJson The gesture's JSON plan.
/// @return The plan, or a request.
SculptPlan programMaterial(const SculptDocuments& documents, const std::vector<const Part*>& changing,
                           const json& material, SculptPlan asJson) {
	std::vector<KeywordValue> values;
	values.reserve(changing.size());
	const std::string text = material.is_null() ? std::string() : lisp::keywordValueText(materialForm(material));
	for(const Part* part : changing) values.push_back({.part = part, .value = text});
	return programKeyword(documents, values, "material", std::move(asJson));
}

} // namespace

SculptPlan planMaterial(const SculptDocuments& documents, std::span<const std::string> addresses,
                        const json& material) {
	if(addresses.empty() || addresses.size() > maxSculptParts)
		return refusal("A gesture sets the material of 1 to " + std::to_string(maxSculptParts) + " parts.");
	if(std::optional<std::string> why = notAMaterial(material)) return refusal(std::move(*why));
	const std::string words = materialWords(material);
	const std::string gesture = (addresses.size() == 1 ? "Make this part " : "Make these parts ") + words;
	std::variant<std::vector<Part>, SculptPlan> found = materialParts(documents, addresses, gesture);
	if(SculptPlan* ended = std::get_if<SculptPlan>(&found)) return std::move(*ended);
	const std::vector<Part>& parts = std::get<std::vector<Part>>(found);
	std::vector<const Part*> changing;
	changing.reserve(parts.size());
	json patch = json::array();
	for(const Part& part : parts) {
		json operation = materialOperation(part, material);
		if(operation.is_null()) continue;
		changing.push_back(&part);
		patch.push_back(std::move(operation));
	}
	if(changing.empty())
		return refusal(material.is_null() ? "It has no material of its own." : "It is made of that already.");
	std::vector<std::string> names;
	names.reserve(changing.size());
	for(const Part* part : changing) names.push_back(spokenName(*part->node));
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = "made " + listed(names) + " " + words};
	if(!documents.source->contains("program")) return plan;
	return programMaterial(documents, changing, material, std::move(plan));
}

SculptPlan planLight(const SculptDocuments& documents, double angle) {
	if(!std::isfinite(angle)) return refusal("The light comes from an angle.");
	angle = std::fmod(angle, fullTurn);
	if(angle < 0.0) angle += fullTurn;
	if(angle >= fullTurn) angle = 0.0;
	const json value = numberJson(angle);
	const json tokens = documents.built->value("tokens", json());
	const json current = tokens.is_object() ? tokens.value(std::string(lightToken), json()) : json();
	if(current == value) return refusal("The light comes from there already.");
	const std::string text = "lit the window from " + lightWords(angle);
	if(!current.is_null() && !current.is_number())
		return {.step = SculptStep::Ask,
		        .text = "Light the window from " + lightWords(angle) + " (its " + std::string(lightToken) +
		                " token isn't a plain number)"};
	json patch = json::array();
	if(!tokens.is_object()) patch.push_back({{"op", "add"}, {"path", "/tokens"}, {"value", json::object()}});
	patch.push_back({{"op", "add"}, {"path", "/tokens/" + std::string(lightToken)}, {"value", value}});
	SculptPlan plan{.step = SculptStep::Edit, .patch = std::move(patch), .text = text};
	if(!documents.source->contains("program")) return plan;
	return programLight(documents, !current.is_null(), angle, std::move(plan));
}

} // namespace affresco::format
