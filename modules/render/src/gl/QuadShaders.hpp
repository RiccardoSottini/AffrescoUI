#pragma once

/// @file
/// The GLSL of gl::QuadRenderer's programs: one vertex shader, and the parts its five fragment shaders are
/// joined from (with or without shapes, with or without colour glyphs, with materials). Each starts after
/// shaderPrelude().

#include <string_view>

namespace affresco::gl::quadShaders {

/// Vertex shader: window units to clip space.
inline constexpr std::string_view vertexSource = R"glsl(
	uniform vec2 uScale; // (2 / width, -2 / height): window units -> clip space, y pointing down

	layout(location = 0) in vec2 aPosition;
	layout(location = 1) in vec2 aTexCoord;
	layout(location = 2) in vec4 aColor;
	layout(location = 3) in vec2 aInside;
	layout(location = 4) in vec4 aShape; // radius, outline, blur (in sixteenths), and the kind of quad

	out vec2 vTexCoord;
	out vec4 vColor;
	out vec2 vInside;
	flat out vec4 vShape;

	void main() {
		vTexCoord = aTexCoord;
		vColor = aColor;
		vInside = aInside;
		vShape = vec4(aShape.xyz / 16.0, aShape.w);
		gl_Position = vec4(aPosition * uScale + vec2(-1.0, 1.0), 0.0, 1.0);
	}
)glsl";

/// The coverage curve of every fragment shader: a glyph's coverage (FreeType's, linear) raised by an enhanced
/// contrast that grows with the text's luminance. Blending in the framebuffer's sRGB values makes a half-covered pixel
/// of light text on a dark ground much dimmer than half its light, so such text looks thin and washed out; dark text
/// on a light ground already looks heavier, and is raised less. Coverage 0 and 1 stay as they are, so solid
/// rectangles (the white texel), shapes and every pixel fully inside a stem keep their exact colour.
inline constexpr std::string_view coverageFunctions = R"glsl(
	float textCoverage(float coverage, vec3 color) {
		float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
		float contrast = mix(0.35, 1.4, luminance); // DirectWrite's enhanced contrast: c (k + 1) / (c k + 1)
		return coverage * (contrast + 1.0) / (coverage * contrast + 1.0);
	}
)glsl";

/// Fragment shader for frames without shapes. The texture holds coverage: 1 for the white texel (solid
/// rectangles), the glyph's shape for text. It reads none of the shape's inputs: some drivers (Mesa's llvmpipe) round
/// text differently as soon as a fragment shader reads more of them, so frames without shapes keep their exact pixels.
inline constexpr std::string_view plainFragmentSource = R"glsl(
	uniform sampler2D uAtlas;

	in vec2 vTexCoord;
	in vec4 vColor;
	out vec4 fColor;

	void main() {
		fColor = vec4(vColor.rgb, vColor.a * textCoverage(texture(uAtlas, vTexCoord).r, vColor.rgb));
	}
)glsl";

/// The inputs of the fragment shaders with shapes or colour glyphs. Those with shapes are as
/// plainFragmentSource, and shapes multiply the coverage by the share of the pixel inside their edge.
inline constexpr std::string_view shapeInputs = R"glsl(
	uniform sampler2D uAtlas;

	in vec2 vTexCoord;
	in vec4 vColor;
	in vec2 vInside;      // distance inside the nearest vertical and horizontal edges
	flat in vec4 vShape;  // the corner's radius, the outline's width (0: filled), the blur (in window units), the kind
	out vec4 fColor;
)glsl";

/// The shape functions of the fragment shaders with shapes.
inline constexpr std::string_view shapeFunctions = R"glsl(

	// erf, approximated (Abramowitz and Stegun 7.1.27, error under 5e-4): the share of a Gaussian blur inside an edge
	float approximateErf(float x) {
		float a = abs(x);
		float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
		t *= t;
		return sign(x) * (1.0 - 1.0 / (t * t));
	}

	// The share of this pixel inside the shape
	float coverage() {
		float radius = vShape.x, outline = vShape.y, blur = vShape.z;

		// Signed distance to the rounded edge, negative inside: the nearest two edges and their corner decide it
		vec2 corner = radius - vInside;
		float distance = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - radius;
		distance = outline > 0.0 ? max(distance, -distance - outline) : distance; // an outline: a band inside the edge

		float pixel = max(length(vec2(dFdx(distance), dFdy(distance))), 1e-4); // window units per pixel, across the edge
		if(blur > 0.0) return 0.5 - 0.5 * approximateErf(distance * 1.41421356 / blur); // sigma = blur / 2, like CSS
		return clamp(0.5 - distance / pixel, 0.0, 1.0);
	}
)glsl";

/// The main of the fragment shader with shapes.
inline constexpr std::string_view shapeMain = R"glsl(
	void main() {
		float alpha = vColor.a * textCoverage(texture(uAtlas, vTexCoord).r, vColor.rgb);
		// The same for a whole quad, so rectangles and text skip the shape's work
		if(vShape.w > 0.0) alpha *= coverage();
		fColor = vec4(vColor.rgb, alpha);
	}
)glsl";

/// The colour page of the fragment shaders with colour glyphs, and what they do first: a colour glyph's pixel is
/// the page's colour, with the text's opacity.
inline constexpr std::string_view colorFunctions = R"glsl(
	uniform sampler2D uColorAtlas; // the batch's colour page: premultiplied RGBA

	bool colorGlyph() {
		if(vShape.w < 1.5) return false;
		vec4 texel = texture(uColorAtlas, vTexCoord);
		fColor = vec4(texel.rgb / max(texel.a, 1.0 / 255.0), texel.a * vColor.a);
		return true;
	}
)glsl";

/// The main of the fragment shader with colour glyphs and no shapes.
inline constexpr std::string_view colorMain = R"glsl(
	void main() {
		if(colorGlyph()) return;
		fColor = vec4(vColor.rgb, vColor.a * textCoverage(texture(uAtlas, vTexCoord).r, vColor.rgb));
	}
)glsl";

/// The main of the fragment shader with colour glyphs and shapes.
inline constexpr std::string_view shapeColorMain = R"glsl(
	void main() {
		if(colorGlyph()) return;
		float alpha = vColor.a * textCoverage(texture(uAtlas, vTexCoord).r, vColor.rgb);
		if(vShape.w > 0.0) alpha *= coverage();
		fColor = vec4(vColor.rgb, alpha);
	}
)glsl";

/// The materials of the fifth fragment shader (QuadKind::material), which draws what the fourth does too. Every value
/// it reads comes from a vertex or a uniform, clamped before: none from a document.
inline constexpr std::string_view materialFunctions = R"glsl(
	uniform sampler2D uBackdrop; // what is behind the batch's glass, blurred (gl::Backdrop)
	uniform vec4 uBackdropArea;  // the framebuffer pixel uBackdrop's first texel starts at; texture units per pixel
	uniform vec4 uBackdropLimit; // the first and last texel centres it holds, in texture units
	uniform vec4 uGlass;         // the glass's saturation, its refraction, framebuffer pixels per window unit
	uniform vec4 uLight;         // towards the light on screen (y down), scaled by how low it stands; its warmth
	uniform vec2 uPixelOrigin;   // the framebuffer pixel's place in the window's: a cached subtree's texture is moved

	// A hash of the pixel's place: the grain, fixed to the screen
	float grainAt(uvec2 place) {
		uint h = place.x * 0x27d4eb2du ^ (place.y + 0x9e3779b9u) * 0x165667b1u;
		h ^= h >> 15u;
		h *= 0x2c1b3c6du;
		h ^= h >> 12u;
		return float(h & 0xffffu) / 65535.0 - 0.5;
	}

	// The light's colour: white, warmer or cooler
	vec3 lightColor() {
		vec3 tone = uLight.w > 0.0 ? vec3(1.0, 0.85, 0.7) : vec3(0.75, 0.85, 1.0);
		return mix(vec3(1.0), tone, abs(uLight.w));
	}

	// A material's pixel: its colour and opacity, lit at its rim, times its coverage and the presentations' opacity
	void material() {
		float radius = vShape.x, rim = vShape.y / 256.0, grain = vShape.z / 256.0;
		int kind = int(vShape.w + 0.5) - 8; // 0 glass as its tint, 1 glass, 2 paper, 3 metal, 4 matte

		// Signed distance to the rounded edge, negative inside, and where it points on screen (y down): outwards
		vec2 corner = radius - vInside;
		float distance = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - radius;
		vec2 slope = vec2(dFdx(distance), dFdy(distance));
		float pixel = max(length(slope), 1e-4);
		float covered = clamp(0.5 - distance / pixel, 0.0, 1.0);
		vec2 outward = slope / pixel;
		vec2 normal = vec2(outward.x, -outward.y);

		vec3 color = vColor.rgb;
		float alpha = vColor.a;
		vec2 place = gl_FragCoord.xy + uPixelOrigin; // the grain stays where it is on screen, cached or not
		float noise = grainAt(uvec2(place));
		vec2 face = vTexCoord - 0.5;
		float facing = dot(normal, uLight.xy);
		if(kind <= 1) {
			alpha = vTexCoord.x * vColor.a;
			if(kind == 1) {
				// What is behind, bent inwards near the edge, at its saturation, under the tint
				float edge = 1.0 - clamp(-distance / 12.0, 0.0, 1.0);
				vec2 bent = gl_FragCoord.xy - outward * (uGlass.y * edge * edge * 10.0 * uGlass.z);
				vec2 at = clamp((bent - uBackdropArea.xy) * uBackdropArea.zw, uBackdropLimit.xy, uBackdropLimit.zw);
				vec3 behind = texture(uBackdrop, at).rgb;
				behind = clamp(mix(vec3(dot(behind, vec3(0.2126, 0.7152, 0.0722))), behind, uGlass.x), 0.0, 1.0);
				color = mix(behind, vColor.rgb, vTexCoord.x);
				alpha = vColor.a;
			}
			color = clamp(color + grain * noise, 0.0, 1.0);
		} else if(kind == 2) {
			color = clamp(color * (1.0 + 0.08 * dot(face, uLight.xy)) + grain * noise, 0.0, 1.0);
		} else if(kind == 3) {
			float along = dot(face, uLight.xy);
			float shine = 0.85 + 0.3 * along + 0.35 * exp(-36.0 * (along - 0.15) * (along - 0.15));
			uint across = uint(place.x) / 24u, row = uint(place.y);
			float brushed = mix(grainAt(uvec2(across, row)), grainAt(uvec2(across + 1u, row)), fract(place.x / 24.0));
			color = clamp(color * shine + (grain * 0.6 + 0.02) * brushed, 0.0, 1.0);
		}

		// The rim: light along the edges that face it, a band about a unit and a half wide inside the edge; glass's
		// fades with the presentations' opacity, its colour's alpha
		float band = 1.0 - clamp(-distance / 1.5, 0.0, 1.0);
		float strength = kind == 4 ? 0.35 : (kind == 3 ? 1.0 : 0.7);
		float lit = rim * strength * band * clamp(0.3 + facing, 0.0, 1.0) * (kind <= 1 ? vColor.a : 1.0);
		float over = lit + (1.0 - lit) * alpha;
		color = over > 0.0 ? (lit * lightColor() + (1.0 - lit) * alpha * color) / over : color;
		fColor = vec4(color, over * covered);
	}

	// As colorGlyph(), for the colour glyphs alone: materials are past them
	bool materialColorGlyph() {
		if(vShape.w < 1.5 || vShape.w > 2.5) return false;
		vec4 texel = texture(uColorAtlas, vTexCoord);
		fColor = vec4(texel.rgb / max(texel.a, 1.0 / 255.0), texel.a * vColor.a);
		return true;
	}
)glsl";

/// The main of the fragment shader with materials: as shapeColorMain, materials first.
inline constexpr std::string_view materialMain = R"glsl(
	void main() {
		if(vShape.w > 7.5) {
			material();
			return;
		}
		if(materialColorGlyph()) return;
		float alpha = vColor.a * textCoverage(texture(uAtlas, vTexCoord).r, vColor.rgb);
		if(vShape.w > 0.0) alpha *= coverage();
		fColor = vec4(vColor.rgb, alpha);
	}
)glsl";

} // namespace affresco::gl::quadShaders
