/// @file
/// format::resolveMaterial(), elevationShadow() and contrastRatio(): a node's material as it is applied, the shadow
/// its elevation casts from the document's light, and the contrast of text on its tint.

#include "Materials.hpp"

#include "DocumentContext.hpp"

#include <algorithm>
#include <format>
#include <cmath>
#include <numbers>

namespace affresco::format {

namespace {

/// Sets the values a material or a tuning gives, over those it is laid on: numbers as written (clamped later),
/// the tint resolved. "base", "use" and "about" set nothing here.
/// @param document The document context, for the tint.
/// @param values The material or the tuning.
/// @param applied The material so far.
/// @param at Their place, for errors.
/// @throws DocumentError If a number isn't one, the tint isn't a colour, or a key is unknown.
void layValues(const DocumentContext& document, const json& values, AppliedMaterial& applied, const std::string& at) {
	for(const auto& [key, value] : values.items()) {
		const std::string place = std::format("{}.{}", at, key);
		if(const MaterialNumber* number = materialNumber(key)) {
			const float given = expect::number(value, place);
			if(number->look) applied.look.*number->look = given;
			else applied.weight.*number->weight = given;
		} else if(key == "tint") {
			applied.look.tint = document.color(value, place);
		} else if(key != "base" && key != "use" && key != "about") {
			expect::fail(place, R"(unknown key: a material has "use", "tint" and the numbers of the reference)");
		}
	}
}

/// The relative luminance of an opaque colour (WCAG 2).
/// @param color The colour; its alpha is ignored.
/// @return 0 (black) to 1 (white).
float luminance(Color color) {
	const auto linear = [](float channel) {
		const float c = std::clamp(channel, 0.0f, 1.0f);
		return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
	};
	return 0.2126f * linear(color.r) + 0.7152f * linear(color.g) + 0.0722f * linear(color.b);
}

/// A colour laid over an opaque one by its alpha.
/// @param top The colour on top.
/// @param bottom The opaque colour under it.
/// @return The opaque result.
Color over(Color top, Color bottom) {
	const float a = std::clamp(top.a, 0.0f, 1.0f);
	return {top.r * a + bottom.r * (1.0f - a), top.g * a + bottom.g * (1.0f - a), top.b * a + bottom.b * (1.0f - a),
	        1.0f};
}

} // namespace

std::optional<AppliedMaterial> resolveMaterial(const DocumentContext& document, const json& value,
                                               const std::string& at) {
	if(value.is_null()) return std::nullopt;
	if(!value.is_string() && !(value.is_object() && value.contains("use") && value["use"].is_string()))
		expect::fail(at, R"(expected a material's name, {"use": name, ...} or null)");
	const std::string& name =
	    value.is_string() ? value.get_ref<const std::string&>() : value["use"].get_ref<const std::string&>();
	const json* definition = document.material(name);
	if(!definition) expect::fail(value.is_string() ? at : at + ".use", "no material named '" + name + "'");
	const auto base = definition->find("base");
	const MaterialKind kind = base != definition->end() && base->is_string()
	                              ? materialKind(base->get_ref<const std::string&>()).value_or(MaterialKind::Matte)
	                              : MaterialKind::Matte;
	AppliedMaterial applied = baseMaterial(kind);
	applied.look.tint = document.knownColor(baseTintToken(kind)).value_or(applied.look.tint);
	layValues(document, *definition, applied, "materials." + name);
	if(value.is_object()) layValues(document, value, applied, at);
	applied.look = applied.look.clamped();
	applied.weight = applied.weight.clamped();
	return applied;
}

Shadow elevationShadow(float elevation, const Light& light) {
	const float lifted = ::affresco::detail::clampedOrDefault(elevation, 0.0f, materialLimits::maxElevation, 0.0f);
	if(lifted <= 0.0f) return {};
	const Light lit = light.clamped();
	constexpr float degree = std::numbers::pi_v<float> / 180.0f;
	// Straight overhead, the shadow is right under the part (tan(90°) has no finite value)
	const float length = lit.height >= materialLimits::maxLightHeight ? 0.0f : lifted / std::tan(lit.height * degree);
	const float angle = lit.angle * degree; // the light's side; the shadow falls on the other
	return {.offset = {-std::sin(angle) * length, std::cos(angle) * length},
	        .blur = lifted,
	        .color = colors::black.withAlpha(0.25f)};
}

float contrastRatio(Color text, Color tint, Color backdrop) {
	const Color ground = over(tint, over(backdrop, colors::black));
	const float lighter = luminance(over(text, ground));
	const float darker = luminance(ground);
	return (std::max(lighter, darker) + 0.05f) / (std::min(lighter, darker) + 0.05f);
}

} // namespace affresco::format
