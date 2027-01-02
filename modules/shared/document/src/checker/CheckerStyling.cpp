/// @file
/// The checker's look at a node's "backdrop" and "elevation" and its drag's "momentum" and "spring" (Styling.hpp):
/// their shapes and ranges, and text that stays readable on a translucent part's colour, laid over a black and over a
/// white backdrop.

#include "CheckerImpl.hpp"

#include "Library.hpp"
#include "StylingRules.hpp"

#include "affresco/core/ComponentLibrary.hpp"
#include "affresco/core/Color.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <utility>

namespace affresco::format::checker {

namespace {

/// The themes a colour may differ in, as "colors" and "tokens" name them.
constexpr std::array<const char*, 2> themes = {"dark", "light"};

/// A colour as written in a section, in one theme: "#rrggbb", "#rrggbbaa", or one per theme (`{"dark": ...}`).
/// @param value The value.
/// @param theme "dark" or "light": an object without it gives its first theme's.
/// @return The colour, or std::nullopt if it is none.
std::optional<Color> themedHex(const json& value, const char* theme) {
	const json* written = &value;
	if(value.is_object()) {
		const auto found = value.find(theme);
		written = found != value.end() ? &*found : value.empty() ? nullptr : &value.begin().value();
	}
	if(written == nullptr || !written->is_string()) return std::nullopt;
	return Color::parseHex(written->get_ref<const std::string&>());
}

} // namespace

std::optional<Color> Checker::staticColor(const json& value, const char* theme, bool followsKit) const {
	if(!value.is_string() || isDynamic(value)) return std::nullopt; // bound: known only when the app runs
	const std::string& text = value.get_ref<const std::string&>();
	if(!text.starts_with('@')) return Color::parseHex(text);
	const std::string name = text.substr(1);
	for(const char* sectionName : {"colors", "tokens"})
		if(const json* defined = definition(sectionName, name)) return themedHex(*defined, theme);
	const ComponentLibrary* library = componentLibrary();
	if(library == nullptr || !library->tokens().contains(name)) return std::nullopt;
	return themedHex(library->tokens()[name], followsKit ? theme : "dark"); // the kit's light values, if chosen
}

bool Checker::checkStyling(const std::string& key, const json& value, const std::string& place) {
	std::optional<std::pair<std::string, std::string>> problem;
	if(key == "backdrop") {
		problem = backdropProblem(value);
	} else if(key == "elevation") {
		if(!isDynamic(value) && !(value.is_string() && value.get_ref<const std::string&>().starts_with('@')) &&
		   (!value.is_number() || value.get<double>() < 0.0 || value.get<double>() > maxElevation))
			problem = std::pair<std::string, std::string>{"", std::format("expected a number, 0 to {}", maxElevation)};
	} else if(key == "drag") {
		problem = momentumProblem(value);
	} else {
		return false;
	}
	if(problem) report(place + problem->first, problem->second);
	return true;
}

void Checker::checkBackdropContrast(const Prepared& node) {
	const json* fill = node.value("color");
	if(fill == nullptr) return; // the default colour: transparent, nothing to read the text on but what is behind
	const bool followsKit = followsLibraryThemes(document_);
	const auto checkText = [&](const json& color, const std::string& at) {
		const auto colorsIn = [&](const char* theme) {
			return std::pair{staticColor(color, theme, followsKit), staticColor(*fill, theme, followsKit)};
		};
		for(const char* theme : themes) {
			const auto [text, under] = colorsIn(theme);
			if(!text || !under) continue;
			const float worst =
			    std::min(contrastRatio(*text, *under, colors::black), contrastRatio(*text, *under, colors::white));
			if(worst >= leastBackdropContrast) continue;
			const bool themed =
			    std::ranges::any_of(themes, [&](const char* other) { return colorsIn(other) != colorsIn(theme); });
			report(at,
			       std::format("text has {:.1f}:1 contrast on its translucent part{}, under {:.1f}:1", worst,
			                   themed ? std::format(" in the {} theme", theme) : std::string(), leastBackdropContrast),
			       "a stronger text colour, or a more opaque \"color\" on the part");
			return;
		}
	};
	if(const auto [color, layer] = node.find("textColor"); color != nullptr && node.find("text").first != nullptr)
		checkText(*color, layer->place + ".textColor");
	if(node.children == nullptr || !node.children->is_array()) return;
	for(std::size_t index = 0u; index < node.children->size(); ++index) { // the text laid on it
		const json& child = (*node.children)[index];
		if(!child.is_object() || !child.contains("text") || !child.contains("textColor")) continue;
		checkText(child["textColor"], std::format("{}.children[{}].textColor", node.childrenPlace, index));
	}
}

} // namespace affresco::format::checker
