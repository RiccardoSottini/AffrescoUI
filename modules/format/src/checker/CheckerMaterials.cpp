/// @file
/// The checker's look at "material" (Materials.hpp): the name the document's "materials" or the kit's defines, a
/// tuning's values in their ranges, and text that stays readable on the material's tint, laid over a black and over
/// a white backdrop.

#include "CheckerImpl.hpp"

#include "Library.hpp"
#include "Materials.hpp"

#include "affresco/core/ComponentLibrary.hpp"
#include "affresco/render/Color.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <vector>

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

void Checker::walkMaterial(const Prepared& node, const json& value, const Scope& scope, const std::string& place) {
	read(value, scope, place); // the bindings it holds
	if(!checkMaterial(value, place)) return;
	const json* definition = nullptr; // what it is on: the definition, and the tint written last
	const json* tint = nullptr;
	if(value.is_string()) {
		definition = findMaterial(document_, value.get_ref<const std::string&>());
	} else if(value.is_object()) {
		const auto use = value.find("use");
		if(use != value.end() && use->is_string())
			definition = findMaterial(document_, use->get_ref<const std::string&>());
		if(const auto own = value.find("tint"); own != value.end()) tint = &*own;
	}
	if(definition == nullptr || !definition->is_object()) return;
	if(tint == nullptr)
		if(const auto own = definition->find("tint"); own != definition->end()) tint = &*own;
	const MaterialKind kind = materialKind(definition->value("base", std::string())).value_or(MaterialKind::Matte);
	const json baseTint = "@" + std::string(baseTintToken(kind)); // the base's tint, when neither writes one
	checkMaterialContrast(node, tint != nullptr ? *tint : baseTint);
}

bool Checker::checkMaterial(const json& value, const std::string& place) {
	if(value.is_null() || isDynamic(value)) return false; // none, or chosen while the app runs
	if(!value.is_string() && !value.is_object()) {
		report(place, R"(a material is a name, {"use": name, ...} or null)");
		return false;
	}
	if(value.is_object())
		if(const auto problem = materialProblem(value, MaterialForm::Tuning)) {
			report(place + problem->first, problem->second);
			return false;
		}
	const json& name = value.is_string() ? value : value["use"];
	const std::string at = value.is_string() ? place : place + ".use";
	if(!name.is_string() || isDynamic(name)) return false;
	const std::string& written = name.get_ref<const std::string&>();
	if(findMaterial(document_, written) != nullptr) return true;
	report(at, "no material named '" + written + "'", hint([&] {
		       std::vector<std::string> names = definedNames("materials");
		       if(const ComponentLibrary* library = componentLibrary())
			       for(const auto& [kitName, kitMaterial] : library->materials().items()) names.push_back(kitName);
		       return hintFor(written, names, "", "defined:");
	       }));
	return false;
}

void Checker::checkMaterialContrast(const Prepared& node, const json& tint) {
	const bool followsKit = followsLibraryThemes(document_);
	const auto checkText = [&](const json& color, const std::string& at) {
		for(const char* theme : themes) {
			const std::optional<Color> text = staticColor(color, theme, followsKit);
			const std::optional<Color> under = staticColor(tint, theme, followsKit);
			if(!text || !under) continue;
			const float worst =
			    std::min(contrastRatio(*text, *under, colors::black), contrastRatio(*text, *under, colors::white));
			if(worst >= leastMaterialContrast) continue;
			report(at,
			       std::format("text has {:.1f}:1 contrast on its material in the {} theme, under {:.1f}:1", worst,
			                   theme, leastMaterialContrast),
			       "a stronger text colour, or a more opaque tint");
			return;
		}
	};
	if(const auto [color, layer] = node.find("color"); color != nullptr && node.find("text").first != nullptr)
		checkText(*color, layer->place + ".color");
	if(node.children == nullptr || !node.children->is_array()) return;
	for(std::size_t index = 0u; index < node.children->size(); ++index) { // the text laid on it
		const json& child = (*node.children)[index];
		if(!child.is_object() || !child.contains("text") || !child.contains("color")) continue;
		checkText(child["color"], std::format("{}.children[{}].color", node.childrenPlace, index));
	}
}

} // namespace affresco::format::checker
