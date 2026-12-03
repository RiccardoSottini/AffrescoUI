#pragma once

/// @file
/// @brief format::editing: how the "image" step samples an image anew (ImageSampling.cpp): the mapping from a new
/// image's points to an old one's, and the image it makes, pixel for pixel the same whichever way it reads.

#include "affresco/imaging/Image.hpp"

#include <memory>
#include <optional>
#include <utility>

namespace affresco::format::editing {

/// @brief Any offset past this many pixels is the same as this one, so a sum can't overflow.
inline constexpr double farthest = 1e7;
/// @brief The most samples a pixel of a shrunk image averages along each axis.
inline constexpr int mostSamples = 4;

/// @brief Where a pixel of a new image comes from in an old one, between continuous coordinates (a pixel's centre is
/// at +0.5): x' = a x + b y + c, y' = d x + e y + f.
struct Mapping {
	double a = 1.0; ///< x' per x.
	double b = 0.0; ///< x' per y.
	double c = 0.0; ///< x' at the origin.
	double d = 0.0; ///< y' per x.
	double e = 1.0; ///< y' per y.
	double f = 0.0; ///< y' at the origin.

	/// @brief The point of the old image a point of the new one shows.
	/// @param x Across, in the new image.
	/// @param y Down, in the new image.
	/// @return The point in the old one.
	[[nodiscard]] std::pair<double, double> operator()(double x, double y) const noexcept {
		return {a * x + b * y + c, d * x + e * y + f};
	}
};

/// @brief How a new image samples an old one.
struct Sampling {
	Mapping mapping;     ///< Where each pixel comes from.
	int samples = 1;     ///< Samples per axis each pixel averages (more when shrinking).
	bool smooth = false; ///< Between pixels (scaling, turning), or the nearest (moving, flipping, quarter turns).
};

/// @brief An image made from another through a sampling: tiles that would hold only the absent pixel stay absent.
/// @param source The old image.
/// @param width The new one's width.
/// @param height Its height.
/// @param format Its format.
/// @param sampling How it samples the old one.
/// @param limits Its limits.
/// @param absentPixel Both images' absent pixel, when not their formats' (the selection's is unselected).
/// @return It.
[[nodiscard]] std::shared_ptr<imaging::Image> remapped(const imaging::Image& source, int width, int height,
                                                       imaging::PixelFormat format, const Sampling& sampling,
                                                       const imaging::Limits& limits,
                                                       std::optional<imaging::Pixel> absentPixel = std::nullopt);

} // namespace affresco::format::editing
