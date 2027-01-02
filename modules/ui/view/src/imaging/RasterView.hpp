#pragma once

/// @file
/// format::RasterView: the panel of a "raster" node. It shows an image the screen edits (editing::ImageDocument)
/// on its canvas surface, draws what the tools are doing over it, and plays the pointer through the current tool.

#include "ImageDocuments.hpp"

#include "affresco/render/Color.hpp"
#include "affresco/render/GpuSurface.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace affresco::format {

/// How a raster node draws, besides the image.
struct RasterLook {
	bool checker = true;                         ///< A checkerboard where the image is transparent.
	Color overlay = colors::white;               ///< The outlines of what the tools are doing, the crop's thirds.
	Color shade = colors::black.withAlpha(0.5f); ///< Over what a crop leaves out.

	/// Equal when every member is equal.
	bool operator==(const RasterLook&) const = default;
};

/// Shows an image of the store: its composite over a checkerboard where it is transparent, on the panel's own
/// background, at the image's view. Over it: the selection's marching ants and the quick mask (the canvas surface
/// draws them), the crop being dragged (its thirds, the rest shaded), the marquee or the lasso being drawn, and the
/// brush's outline under the pointer.
///
/// Its pointer events go through editing::applyPointer(), as the "pointer" operation's do; the space bar held while
/// it has the focus pans whatever the tool, and the wheel zooms about the pointer. It watches its image in the store,
/// and draws again when the store says it changed. Main thread only.
class RasterView final : public SurfaceView, private editing::ImageWatcher {
public:
	/// An empty view, until show().
	/// @param images The runtime's images; held weakly, as the view may outlive the runtime.
	explicit RasterView(std::weak_ptr<editing::ImageDocuments> images);
	/// Stops watching its image.
	~RasterView() override;
	RasterView(const RasterView&) = delete;
	RasterView& operator=(const RasterView&) = delete;
	RasterView(RasterView&&) = delete;
	RasterView& operator=(RasterView&&) = delete;

	/// Shows an image the document declares, made the first time it is named.
	/// @param name Its name in the "images" section.
	/// @param look How to draw it.
	/// @return Whether the document declares it.
	/// @throws DocumentError If its entry is malformed.
	bool show(const std::string& name, const RasterLook& look);
	/// The name of the image it shows; empty before show().
	[[nodiscard]] const std::string& imageName() const noexcept { return name_; }

	/// Whether it types into its image's type layer (plain keys type rather than run shortcuts).
	[[nodiscard]] bool typesText() const;

	/// A finger drags what it touches.
	/// @param position Unused.
	/// @return TouchDrag::Any.
	[[nodiscard]] TouchDrag touchDrag(Vec2 position) const noexcept override {
		static_cast<void>(position);
		return TouchDrag::Any;
	}

protected:
	/// Draws the image, then what the tools are doing over it.
	/// @param painter The painter.
	void paint(Painter& painter) const override;
	/// Keeps the image's view the size of the panel, in pixels; the first view to size an image fits it.
	void arrange() override;
	/// Plays a move through the tool, and moves the brush's outline.
	/// @param event The event.
	void mouseMoveEvent(const MouseMoveEvent& event) override;
	/// Plays a press or a release through the tool.
	/// @param event The event.
	void mouseButtonEvent(const MouseButtonEvent& event) override;
	/// Zooms about the pointer.
	/// @param event The event.
	void scrollEvent(const ScrollEvent& event) override;
	/// Zooms about the middle of two fingers, and pans with it.
	/// @param event What they did.
	/// @return true.
	bool pinchContent(const PinchEvent& event) override;
	/// The space bar pans while held; other keys go on.
	/// @param event The event.
	void keyEvent(const KeyEvent& event) override;
	/// Types a character into the active type layer while the Type tool types on the canvas.
	/// @param event The event.
	void charEvent(const CharEvent& event) override;
	/// Losing the focus lets go of the space bar.
	/// @param focused Whether it has the focus.
	void focusEvent(bool focused) override;
	/// Shows the brush's outline only while the pointer is over the view.
	/// @param hovered Whether it is.
	void hoverEvent(bool hovered) override;

private:
	/// Draws again: a new canvas, a new view or new pixels.
	/// @param image The image.
	void imageChanged(editing::ImageDocument& image) override;
	/// The image it shows, if the store still has it.
	/// @return It, or nullptr.
	[[nodiscard]] editing::ImageDocument* image() const;
	/// Types into the image's active type layer and tells the screen.
	/// @param image The image.
	/// @param added The text added (UTF-8), or "" to take the last character back.
	void type(editing::ImageDocument& image, std::string_view added);
	/// Handles a key while typing into a type layer: Backspace takes a character back, Enter adds a line, Escape
	/// ends the typing.
	/// @param event The key.
	/// @return Whether it was one of those (and nothing else should hear of it).
	bool typeKey(const KeyEvent& event);
	/// Sizes the image's view (and its canvas's) to the panel, in pixels, fitting the image the first time a
	/// view sizes its canvas.
	/// @param image The image.
	/// @return Whether it fitted the image.
	bool size(editing::ImageDocument& image) const;
	/// Plays a pointer event through the current tool, then tells the store what changed.
	/// @param pointer The event, in window units.
	void play(SurfacePointer pointer);
	/// Changes the image it shows, if the store still has it, then tells the store.
	/// @param change The change; gives whether the screen should hear of it.
	void tellChanged(const std::function<bool(editing::ImageDocument&)>& change);
	/// Pixels per window unit.
	/// @return The window's content scale, or 1 outside one.
	[[nodiscard]] float scale() const noexcept;
	/// Where a document point lands in the window.
	/// @param image The image.
	/// @param x Across, in document pixels.
	/// @param y Down.
	/// @return In window units.
	[[nodiscard]] Vec2 toWindow(const editing::ImageDocument& image, double x, double y) const noexcept;
	/// Draws the crop being dragged: the rest shaded, the outline and its thirds.
	/// @param painter The painter.
	/// @param image The image.
	void paintCrop(Painter& painter, const editing::ImageDocument& image) const;
	/// Draws the marquee being dragged, or the lasso being drawn.
	/// @param painter The painter.
	/// @param image The image.
	void paintOutline(Painter& painter, const editing::ImageDocument& image) const;
	/// Draws the brush's outline under the pointer, for a tool that paints with it.
	/// @param painter The painter.
	/// @param image The image.
	void paintBrush(Painter& painter, const editing::ImageDocument& image) const;
	/// Draws the active path (its anchors and the last anchor's handles), and the active type or shape layer's
	/// box while a vector tool is chosen.
	/// @param painter The painter.
	/// @param image The image shown.
	void paintPaths(Painter& painter, const editing::ImageDocument& image) const;
	/// Draws the active type or shape layer's box while a vector tool is chosen and nothing is pressed.
	/// @param painter The painter.
	/// @param image The image shown.
	void paintContentBox(Painter& painter, const editing::ImageDocument& image) const;
	/// Draws a path's anchors, and the handles of its last anchor and of the one being dragged.
	/// @param painter The painter.
	/// @param image The image shown.
	/// @param path The path.
	void paintAnchors(Painter& painter, const editing::ImageDocument& image, const imaging::VectorPath& path) const;
	/// Draws the box around the selection (selection-box) or the active layer's pixels (layer-box), and its eight
	/// handles, as the drag makes it; nothing for the other gestures.
	/// @param painter The painter.
	/// @param image The image shown.
	void paintSelectionBox(Painter& painter, const editing::ImageDocument& image) const;

	std::weak_ptr<editing::ImageDocuments> images_; ///< The runtime's images.
	std::string name_;                              ///< See imageName().
	RasterLook look_;                               ///< See show().
	std::weak_ptr<imaging::CanvasModel> shown_;     ///< The canvas the surface draws.
	std::uint64_t surfaces_ = 0;                    ///< Canvases shown so far, to name each surface anew.
	std::uint64_t changes_ = 0;                     ///< Changes told so far: each draws again.
	Vec2 pointer_;                                  ///< Where the pointer is, in window units.
	bool hovered_ = false;                          ///< Whether the pointer is over the view.
	Mods mods_;                                     ///< The modifier keys of the last button event.
};

/// Whether a panel is a raster view typing into a type layer, so plain keys type rather than run shortcuts.
/// @param panel The panel, or nullptr.
[[nodiscard]] bool typesIntoImage(const Panel* panel);

} // namespace affresco::format
