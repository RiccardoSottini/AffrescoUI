/// @file
/// format::checkMaterialsSection(), materialProblem(), findMaterial(), kitMaterialTable() and the base kinds: the
/// "materials" section and what a material may hold.

#include "Materials.hpp"

#include "Expression.hpp"

#include "affresco/core/ComponentLibrary.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace affresco::format {

namespace {

namespace limits = materialLimits;

/// Every number of a material.
constexpr std::array<MaterialNumber, 9> numbers{{
    {"blur", 0.0f, limits::maxGlassBlur, &MaterialLook::blur, nullptr},
    {"saturation", 0.0f, limits::maxSaturation, &MaterialLook::saturation, nullptr},
    {"refraction", 0.0f, limits::maxRefraction, &MaterialLook::refraction, nullptr},
    {"rim", 0.0f, limits::maxRim, &MaterialLook::rim, nullptr},
    {"grain", 0.0f, limits::maxGrain, &MaterialLook::grain, nullptr},
    {"elevation", 0.0f, limits::maxElevation, &MaterialLook::elevation, nullptr},
    {"mass", limits::minMass, limits::maxMass, nullptr, &Weight::mass},
    {"bounce", 0.0f, limits::maxBounce, nullptr, &Weight::bounce},
    {"friction", 0.0f, limits::maxFriction, nullptr, &Weight::friction},
}};

/// The base kinds by name.
constexpr std::array<std::pair<std::string_view, MaterialKind>, 4> kinds{{{"glass", MaterialKind::Glass},
                                                                          {"paper", MaterialKind::Paper},
                                                                          {"metal", MaterialKind::Metal},
                                                                          {"matte", MaterialKind::Matte}}};

/// Whether a character may start a name.
/// @param c The character.
/// @return true for an ASCII letter or '_'.
bool nameStart(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/// A problem at a key of a material.
/// @param key The key.
/// @param problem What is wrong.
/// @return {".key", problem}.
std::pair<std::string, std::string> at(std::string_view key, std::string problem) {
	return {std::string(".").append(key), std::move(problem)};
}

/// The problem of one number of a material.
/// @param number The number.
/// @param value Its value.
/// @param form The material's form: only a node's tuning is evaluated, so only it may hold an expression.
/// @return What is wrong, or "".
std::string numberProblem(const MaterialNumber& number, const json& value, MaterialForm form) {
	if(form == MaterialForm::Tuning && isDynamic(value)) return {};
	const auto range = std::format("{} to {}", number.low, number.high);
	if(!value.is_number()) return "expected a number, " + range;
	const double given = value.get<double>();
	if(!std::isfinite(given) || given < number.low || given > number.high) return "expected " + range;
	return {};
}

/// The problem of a key that isn't a number.
/// @param key The key.
/// @param value Its value.
/// @param form The material's form.
/// @return What is wrong, or "" (an unknown key is reported by the caller).
std::string_view otherKeyProblem(std::string_view key, const json& value, MaterialForm form) {
	const bool definition = form == MaterialForm::Definition;
	if(key == "tint") return value.is_string() ? "" : R"(expected a color: "#rrggbbaa", "@name" or "transparent")";
	if(key == "about" && definition) return value.is_string() ? "" : "expected a text";
	if(key == "base" && definition)
		return value.is_string() && materialKind(value.get_ref<const std::string&>())
		           ? ""
				   : R"(unknown base: expected "glass", "paper", "metal" or "matte")";
	if(key == "use" && !definition) return value.is_string() || isDynamic(value) ? "" : "expected a material's name";
	return definition ? R"(unknown key: a material has "base", "tint", the numbers of the reference and "about")"
	                  : R"(unknown key: a tuning has "use", "tint" and the numbers of the reference)";
}

} // namespace

std::span<const MaterialNumber> materialNumbers() noexcept { return numbers; }

const MaterialNumber* materialNumber(std::string_view key) noexcept {
	for(const MaterialNumber& number : numbers)
		if(number.key == key) return &number;
	return nullptr;
}

bool validMaterialName(std::string_view name) {
	if(name.empty() || name.size() > mostMaterialNameBytes || !nameStart(name.front())) return false;
	return std::ranges::all_of(name.substr(1),
	                           [](char c) { return nameStart(c) || (c >= '0' && c <= '9') || c == '-'; });
}

std::optional<MaterialKind> materialKind(std::string_view base) {
	for(const auto& [name, kind] : kinds)
		if(name == base) return kind;
	return std::nullopt;
}

AppliedMaterial baseMaterial(MaterialKind kind) {
	switch(kind) {
	case MaterialKind::Glass:
		return {
		    .look =
		        {.kind = kind, .blur = 16.0f, .saturation = 1.2f, .refraction = 0.1f, .rim = 0.3f, .elevation = 6.0f},
		    .weight = {.mass = 0.8f, .bounce = 0.2f, .friction = 0.3f}};
	case MaterialKind::Paper:
		return {.look = {.kind = kind, .grain = 0.04f, .elevation = 2.0f},
		        .weight = {.mass = 0.5f, .bounce = 0.05f, .friction = 0.7f}};
	case MaterialKind::Metal:
		return {.look = {.kind = kind, .rim = 0.6f, .grain = 0.03f, .elevation = 3.0f},
		        .weight = {.mass = 3.0f, .bounce = 0.35f, .friction = 0.2f}};
	case MaterialKind::Matte:
		return {.look = {.kind = kind}, .weight = {.mass = 1.0f, .bounce = 0.05f, .friction = 0.9f}};
	case MaterialKind::None:
		break;
	}
	return {};
}

std::string_view baseTintToken(MaterialKind kind) noexcept {
	return kind == MaterialKind::Glass ? "kit.glassTint" : "kit.surface";
}

std::optional<std::pair<std::string, std::string>> materialProblem(const json& material, MaterialForm form) {
	if(!material.is_object()) return std::pair<std::string, std::string>{"", "expected an object"};
	if(material.size() > mostMaterialKeys)
		return std::pair<std::string, std::string>{"", std::format("too many keys: at most {}", mostMaterialKeys)};
	const char* required = form == MaterialForm::Definition ? "base" : "use";
	if(!material.contains(required))
		return std::pair<std::string, std::string>{"", std::format("missing \"{}\"", required)};
	for(const auto& [key, value] : material.items()) {
		const MaterialNumber* number = materialNumber(key);
		std::string problem =
		    number ? numberProblem(*number, value, form) : std::string(otherKeyProblem(key, value, form));
		if(!problem.empty()) return at(key, std::move(problem));
	}
	return std::nullopt;
}

void checkMaterialsSection(const json& value, const std::string& name) {
	expect::object(value, name);
	if(value.size() > mostMaterials)
		expect::fail(name,
		             std::format("too many materials: at most {}, and there are {}", mostMaterials, value.size()));
	for(const auto& [key, material] : value.items()) {
		std::string place = std::string(name).append(".").append(key.substr(0, mostMaterialNameBytes));
		if(!validMaterialName(key))
			expect::fail(place, std::format(R"(a material's name is a letter or "_", then letters, digits, "_" and )"
			                                R"("-", at most {} bytes)",
			                                mostMaterialNameBytes));
		if(auto problem = materialProblem(material, MaterialForm::Definition))
			expect::fail(place.append(problem->first), problem->second);
	}
}

const json* findMaterial(const json& document, std::string_view name) {
	if(document.is_object())
		if(const auto section = document.find("materials"); section != document.end() && section->is_object())
			if(const auto found = section->find(name); found != section->end() && found->is_object()) return &*found;
	const ComponentLibrary* library = componentLibrary();
	return library ? library->material(name) : nullptr;
}

std::string kitMaterialTable() {
	std::string text = "| Material | Base | Values | For |\n|---|---|---|---|\n";
	const ComponentLibrary* library = componentLibrary();
	if(library == nullptr) return text;
	for(const auto& [name, material] : library->materials().items()) {
		std::string values;
		for(const auto& [key, value] : material.items())
			if(key != "base" && key != "about")
				values += std::format("{}`{}` {}", values.empty() ? "" : ", ", key,
				                      value.is_string() ? "`" + value.get<std::string>() + "`" : value.dump());
		text += std::format("| `{}` | `{}` | {} | {} |\n", name, material.value("base", std::string()), values,
		                    material.value("about", std::string()));
	}
	return text;
}

} // namespace affresco::format
