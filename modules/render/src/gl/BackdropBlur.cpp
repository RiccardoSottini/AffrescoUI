/// @file
/// gl::BackdropBlur: what is drawn behind a part with a backdrop, copied, made smaller and blurred.

#include "gl/BackdropBlur.hpp"

#include "gl/Shader.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace affresco::gl {

namespace {

/// The passes' vertex shader: one triangle that covers the viewport, made from gl_VertexID alone.
constexpr std::string_view passVertex = R"glsl(
	void main() {
		vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
		gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
	}
)glsl";

/// Makes the copy 2 or 4 times smaller: each texel the mean of the square of the copy's pixels it covers, the
/// square's samples clamped to the copy (one sample of four pixels each).
constexpr std::string_view downsampleFragment = R"glsl(
	uniform sampler2D uSource;
	uniform vec4 uSize;   // the source's texture units per pixel; the factor
	uniform vec4 uLimit;  // its first and last pixel centres, in texture units
	out vec4 fColor;

	vec3 at(vec2 place) { return texture(uSource, clamp(place * uSize.xy, uLimit.xy, uLimit.zw)).rgb; }

	void main() {
		vec2 centre = gl_FragCoord.xy * uSize.z;
		float d = uSize.z > 3.0 ? 1.0 : 0.0;
		vec3 sum = at(centre + vec2(-d, -d)) + at(centre + vec2(d, -d)) + at(centre + vec2(-d, d)) + at(centre + vec2(d, d));
		fColor = vec4(sum * 0.25, 1.0);
	}
)glsl";

/// One pass of the Gaussian: 33 taps of fixed weights (a standard deviation of 5.5 taps), as far apart as the blur
/// asks, their samples clamped to the copy.
constexpr std::string_view blurFragment = R"glsl(
	uniform sampler2D uSource;
	uniform vec4 uStep;  // texture units per pixel; texture units between taps, along the pass
	uniform vec4 uLimit; // the first and last texel centres it holds, in texture units
	out vec4 fColor;

	void main() {
		vec2 here = gl_FragCoord.xy * uStep.xy;
		vec3 sum = vec3(0.0);
		float total = 0.0;
		for(int k = -16; k <= 16; ++k) {
			float weight = exp(-float(k * k) / 60.5);
			sum += weight * texture(uSource, clamp(here + float(k) * uStep.zw, uLimit.xy, uLimit.zw)).rgb;
			total += weight;
		}
		fColor = vec4(sum / total, 1.0);
	}
)glsl";

/// Joins a shader's prelude and body.
/// @param stage Its stage.
/// @param body Its body.
/// @return Its source.
std::string sourceOf(ShaderStage stage, std::string_view body) {
	std::string source(shaderPrelude(stage));
	source += body;
	return source;
}

/// The taps' standard deviation, in taps: blurFragment's.
constexpr float tapsSigma = 5.5f;

} // namespace

void BackdropBlur::prepare() {
	if(downsample_.id()) return;
	const std::string vertex = sourceOf(ShaderStage::vertex, passVertex);
	downsample_ = linkProgram(vertex, sourceOf(ShaderStage::fragment, downsampleFragment));
	blur_ = linkProgram(vertex, sourceOf(ShaderStage::fragment, blurFragment));
	for(const GLuint program : {downsample_.id(), blur_.id()}) {
		glUseProgram(program);
		glUniform1i(glGetUniformLocation(program, "uSource"), 0);
	}
	empty_ = VertexArray::create();
}

void BackdropBlur::grow(Target& target, int width, int height) {
	if(target.texture.id() && target.width >= width && target.height >= height) return;
	target.width = std::max(target.width, width);
	target.height = std::max(target.height, height);
	target.texture = Texture::create();
	glBindTexture(GL_TEXTURE_2D, target.texture.id());
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, target.width, target.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	if(!target.framebuffer.id()) target.framebuffer = Framebuffer::create();
	glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer.id());
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.texture.id(), 0);
}

// The copy is exact (nearest, pixel for pixel), so a frame drawn in a region, whose area is all drawn afresh, gets
// the copy a whole frame gets. The texture units keep the textures bound here: the batches bind theirs again
BackdropBlur::Blurred BackdropBlur::blur(const PixelRect& area, float sigma, int factor) {
	GLint framebuffer = 0, program = 0, vertexArray = 0, activeTexture = 0;
	std::array<GLint, 4> viewport{};
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
	glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
	glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
	glGetIntegerv(GL_VIEWPORT, viewport.data());
	const bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
	const bool blend = glIsEnabled(GL_BLEND) == GL_TRUE;
	const bool stencil = glIsEnabled(GL_STENCIL_TEST) == GL_TRUE;
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_STENCIL_TEST);
	prepare();

	// The area as it is
	const auto source = static_cast<GLuint>(framebuffer);
	grow(copy_, area.width, area.height);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy_.framebuffer.id());
	glBlitFramebuffer(area.x, area.y, area.x + area.width, area.y + area.height, 0, 0, area.width, area.height,
	                  GL_COLOR_BUFFER_BIT, GL_NEAREST);

	// Smaller
	const int width = (area.width + factor - 1) / factor, height = (area.height + factor - 1) / factor;
	for(Target& target : passes_) grow(target, width, height);
	const auto units = [](const Target& target) {
		return std::array<float, 2>{1.0f / static_cast<float>(target.width), 1.0f / static_cast<float>(target.height)};
	};
	const auto limits = [](const Target& target, int w, int h) {
		const float x = 1.0f / static_cast<float>(target.width), y = 1.0f / static_cast<float>(target.height);
		return std::array<float, 4>{0.5f * x, 0.5f * y, (static_cast<float>(w) - 0.5f) * x,
		                            (static_cast<float>(h) - 0.5f) * y};
	};
	glBindVertexArray(empty_.id());
	glActiveTexture(GL_TEXTURE0);
	glViewport(0, 0, width, height);
	const auto pass = [](const Target& from, const Target& into) {
		glBindFramebuffer(GL_FRAMEBUFFER, into.framebuffer.id());
		glBindTexture(GL_TEXTURE_2D, from.texture.id());
		glDrawArrays(GL_TRIANGLES, 0, 3);
	};
	glUseProgram(downsample_.id());
	const std::array<float, 2> copyUnits = units(copy_);
	const std::array<float, 4> copyLimit = limits(copy_, area.width, area.height);
	glUniform4f(glGetUniformLocation(downsample_.id(), "uSize"), copyUnits[0], copyUnits[1], static_cast<float>(factor),
	            0.0f);
	glUniform4fv(glGetUniformLocation(downsample_.id(), "uLimit"), 1, copyLimit.data());
	pass(copy_, passes_[0]);

	// Across, then down: taps as far apart as make the taps' deviation the blur's, in the smaller copy's texels
	const std::array<float, 2> passUnits = units(passes_[0]);
	const std::array<float, 4> passLimit = limits(passes_[0], width, height);
	const float spacing = sigma / static_cast<float>(factor) / tapsSigma;
	glUseProgram(blur_.id());
	const GLint step = glGetUniformLocation(blur_.id(), "uStep");
	glUniform4fv(glGetUniformLocation(blur_.id(), "uLimit"), 1, passLimit.data());
	glUniform4f(step, passUnits[0], passUnits[1], spacing * passUnits[0], 0.0f);
	pass(passes_[0], passes_[1]);
	glUniform4f(step, passUnits[0], passUnits[1], 0.0f, spacing * passUnits[1]);
	pass(passes_[1], passes_[0]);

	// The result on unit 2, and the frame's state back
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, passes_[0].texture.id());
	glActiveTexture(static_cast<GLenum>(activeTexture));
	glBindFramebuffer(GL_FRAMEBUFFER, source);
	glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	glBindVertexArray(static_cast<GLuint>(vertexArray));
	glUseProgram(static_cast<GLuint>(program));
	if(scissor) glEnable(GL_SCISSOR_TEST);
	if(blend) glEnable(GL_BLEND);
	if(stencil) glEnable(GL_STENCIL_TEST);
	const float perPixel = 1.0f / static_cast<float>(factor);
	return {{static_cast<float>(area.x), static_cast<float>(area.y), perPixel * passUnits[0], perPixel * passUnits[1]},
	        passLimit};
}

} // namespace affresco::gl
