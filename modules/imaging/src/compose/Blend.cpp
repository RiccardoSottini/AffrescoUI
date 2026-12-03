/// @file
/// @brief Blend modes: the W3C formulas on the CPU (BlendFormulas.hpp), and the same in GLSL.

#include "affresco/imaging/Blend.hpp"

#include "BlendFormulas.hpp"

#include <algorithm>

namespace affresco::imaging {

const std::array<std::string_view, blendModeCount>& blendModeNames() noexcept {
	static constexpr std::array<std::string_view, blendModeCount> names{
	    "normal",  "multiply",   "screen", "overlay",    "soft-light", "darken",
	    "lighten", "difference", "hue",    "saturation", "color",      "luminosity"};
	return names;
}

std::string_view blendModeName(BlendMode mode) noexcept { return blendModeNames()[static_cast<std::size_t>(mode)]; }

std::optional<BlendMode> blendModeOf(std::string_view name) noexcept {
	const auto& names = blendModeNames();
	const auto found = std::ranges::find(names, name);
	if(found == names.end()) return std::nullopt;
	return static_cast<BlendMode>(found - names.begin());
}

Pixel blendColors(BlendMode mode, const Pixel& backdrop, const Pixel& source) noexcept {
	return detail::withBlendMode(mode, [&](auto in) { return detail::blendColorsIn<in()>(backdrop, source); });
}

Pixel blendPixels(const Pixel& backdrop, const Pixel& source, BlendMode mode, float opacity) noexcept {
	return detail::withBlendMode(mode, [&](auto in) { return detail::blendPixelsIn<in()>(backdrop, source, opacity); });
}

std::string_view blendShaderSource() noexcept {
	return R"(
float blendLum(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }
vec3 blendClip(vec3 c) {
	float l = blendLum(c);
	float n = min(min(c.r, c.g), c.b);
	float x = max(max(c.r, c.g), c.b);
	if(n < 0.0) c = l + (c - l) * l / max(l - n, 1e-6);
	if(x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 1e-6);
	return c;
}
vec3 blendSetLum(vec3 c, float l) { return blendClip(c + (l - blendLum(c))); }
float blendSat(vec3 c) { return max(max(c.r, c.g), c.b) - min(min(c.r, c.g), c.b); }
vec3 blendSetSat(vec3 c, float s) {
	float n = min(min(c.r, c.g), c.b);
	float x = max(max(c.r, c.g), c.b);
	if(x <= n) return vec3(0.0);
	return (c - n) * s / (x - n);
}
float blendSoft(float b, float s) {
	if(s <= 0.5) return b - (1.0 - 2.0 * s) * b * (1.0 - b);
	float d = b <= 0.25 ? ((16.0 * b - 12.0) * b + 4.0) * b : sqrt(b);
	return b + (2.0 * s - 1.0) * (d - b);
}
vec3 blendColors(int mode, vec3 b, vec3 s) {
	if(mode == 1) return b * s;
	if(mode == 2) return b + s - b * s;
	if(mode == 3) return mix(2.0 * b * s, 1.0 - 2.0 * (1.0 - b) * (1.0 - s), step(vec3(0.5), b));
	if(mode == 4) return vec3(blendSoft(b.r, s.r), blendSoft(b.g, s.g), blendSoft(b.b, s.b));
	if(mode == 5) return min(b, s);
	if(mode == 6) return max(b, s);
	if(mode == 7) return abs(b - s);
	if(mode == 8) return blendSetLum(blendSetSat(s, blendSat(b)), blendLum(b));
	if(mode == 9) return blendSetLum(blendSetSat(b, blendSat(s)), blendLum(b));
	if(mode == 10) return blendSetLum(s, blendLum(b));
	if(mode == 11) return blendSetLum(b, blendLum(s));
	return s;
}
vec4 blendPixels(vec4 backdrop, vec4 source, int mode, float opacity) {
	float sa = clamp(source.a * opacity, 0.0, 1.0);
	float ba = clamp(backdrop.a, 0.0, 1.0);
	float a = sa + ba * (1.0 - sa);
	if(a <= 0.0) return vec4(0.0);
	vec3 blended = blendColors(mode, backdrop.rgb, source.rgb);
	vec3 colour = (1.0 - ba) * source.rgb + ba * blended;
	return vec4((sa * colour + (1.0 - sa) * ba * backdrop.rgb) / a, a);
}
)";
}

} // namespace affresco::imaging
