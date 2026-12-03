#pragma once

/// @file
/// @brief detail::fitsTexture: whether an image of a size can be a texture or renderbuffer on the current driver.

namespace affresco::detail {

/// @brief The widest and tallest texture and renderbuffer every supported driver allows: OpenGL ES 3.0's minimum
/// (OpenGL 4.1 core asks for 16,384). The limit taken when a driver reports none.
inline constexpr int guaranteedTextureSide = 2048;

/// @brief The largest sides a driver allows, read once per renderer.
struct TextureLimits {
	int textureSide = guaranteedTextureSide;      ///< GL_MAX_TEXTURE_SIZE.
	int renderbufferSide = guaranteedTextureSide; ///< GL_MAX_RENDERBUFFER_SIZE.
};

/// @brief A side a driver reported, or the guaranteed one when it reported none (a query that failed leaves 0).
/// @param reported The value read from the driver.
/// @return The limit to use.
[[nodiscard]] constexpr int textureSideOrGuaranteed(int reported) noexcept {
	return reported > 0 ? reported : guaranteedTextureSide;
}

/// @brief Whether an image of a size can be stored: at least a pixel, and at most the limit, on each side. A size the
/// driver would refuse leaves the texture incomplete, so each caller takes its own way around it instead (draws
/// directly, or draws nothing).
/// @param width Its width, in pixels.
/// @param height Its height, in pixels.
/// @param limit The largest side the driver allows.
/// @return Whether it fits.
[[nodiscard]] constexpr bool fitsTexture(int width, int height, int limit) noexcept {
	return width >= 1 && height >= 1 && width <= limit && height <= limit;
}

} // namespace affresco::detail
