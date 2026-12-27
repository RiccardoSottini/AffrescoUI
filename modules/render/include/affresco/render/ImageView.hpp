#pragma once

/// @file
/// ImageView: a panel that shows an image, fitted to it.

#include "affresco/render/Bitmap.hpp"
#include "affresco/render/ImageCache.hpp"
#include "affresco/render/Panel.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace affresco {

/// How an image fills its panel, like CSS object-fit.
enum class ImageFit : std::uint8_t {
	contain, ///< All of it, as large as fits, centred: the rest of the panel shows its colour.
	cover,   ///< The whole panel, as small as covers it, centred: the image's edges are cut off.
	fill,    ///< The whole panel, stretched.
};

/// A panel that shows an image: one given to it, a file's (decoded on an ImageCache's worker thread, shown
/// when it arrives), one given inline as a `data:` URI, or one the host names (shown again each time the host changes
/// it). A region of the image can be outlined, e.g. what changed between two pictures.
///
/// Transparent by default. Until a file's image arrives, the image shown before stays; a file that can't be decoded
/// shows nothing. Main thread only, like every panel; what it asked of a cache is cancelled when it is destroyed.
class ImageView : public Panel {
public:
	/// An empty view.
	ImageView();

	/// Shows an image, and forgets the file or name asked for before.
	/// @param bitmap The image, or nullptr for none.
	void setBitmap(const std::shared_ptr<const Bitmap>& bitmap);
	/// The image shown, or nullptr.
	[[nodiscard]] const std::shared_ptr<const Bitmap>& bitmap() const noexcept { return bitmap_; }
	/// Its role when none was given.
	/// @return "img".
	[[nodiscard]] std::string_view impliedRole() const noexcept override { return "img"; }
	/// Shows a file's image, once the cache has it. Asking for the file shown already does nothing.
	/// @param cache The cache; it may be destroyed before the view.
	/// @param file The file.
	void showFile(ImageCache& cache, const std::filesystem::path& file);
	/// Shows an image the host names, and follows it as the host changes it.
	/// @param cache The cache; it may be destroyed before the view.
	/// @param name The name.
	void showNamed(ImageCache& cache, const std::string& name);
	/// Shows a PNG or JPEG image given inline (Bitmap::fromDataUri), decoded at once: one that can't be is
	/// logged and shows nothing. Asking for the image shown already does nothing.
	/// @param uri The `data:` URI.
	/// @param limits What the image may be.
	void showData(std::string_view uri, const Bitmap::Limits& limits);

	/// Outlines a region of the image, 3 units wide, outside it (default: none).
	/// @param region `[x, y, width, height]` in the image's pixels, or nullopt for none; any finite numbers.
	void setHighlight(const std::optional<std::array<double, 4>>& region);
	/// Sets the outline's colour.
	/// @param color The colour.
	void setHighlightColor(Color color);
	/// Where a region of an image is drawn in a frame.
	/// @param fit The fit.
	/// @param frame The panel's frame.
	/// @param width The image's width, in pixels.
	/// @param height The image's height, in pixels.
	/// @param region `[x, y, width, height]` in the image's pixels; numbers beyond the image are clamped near it.
	/// @return The region's rectangle, empty if it is.
	[[nodiscard]] static Rect highlighted(ImageFit fit, const Rect& frame, int width, int height,
	                                      const std::array<double, 4>& region) noexcept;

	/// Sets how the image fills the panel (default: contain).
	/// @param fit The fit.
	void setFit(ImageFit fit);
	/// How the image fills the panel.
	[[nodiscard]] ImageFit fit() const noexcept { return fit_; }

	/// Where an image is drawn in a frame: for cover, past the frame (the panel clips it).
	/// @param fit The fit.
	/// @param frame The panel's frame.
	/// @param width The image's width, in pixels.
	/// @param height The image's height, in pixels.
	/// @return The image's rectangle.
	[[nodiscard]] static Rect fitted(ImageFit fit, const Rect& frame, int width, int height) noexcept;

protected:
	void paint(Painter& painter) const override;

private:
	/// Shows what a request delivered.
	/// @param bitmap The image, or nullptr.
	void deliver(const std::shared_ptr<const Bitmap>& bitmap);

	std::shared_ptr<const Bitmap> bitmap_;           ///< See bitmap().
	ImageFit fit_ = ImageFit::contain;               ///< See fit().
	std::optional<std::array<double, 4>> highlight_; ///< See setHighlight().
	Color highlightColor_ = Color::hex(0xEC407A);    ///< See setHighlightColor().
	std::string source_;          ///< What was shown ("file:...", "name:..." or "data:..."), or empty.
	ImageCache::Request request_; ///< Declared last: cancelled first, while the view is whole.
};

} // namespace affresco
