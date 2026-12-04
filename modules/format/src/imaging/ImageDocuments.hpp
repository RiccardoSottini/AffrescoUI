#pragma once

/// @file
/// @brief format::editing::ImageDocuments: the images a screen edits ("images" section, "image" step), each a layered
/// document on a canvas model with its tools, view, colour profiles and the snapshot its state shows.

#include "affresco/core/Json.hpp"
#include "affresco/imaging/Brush.hpp"
#include "affresco/imaging/Canvas.hpp"
#include "affresco/imaging/Color.hpp"
#include "affresco/imaging/Filter.hpp"
#include "affresco/imaging/Gradient.hpp"
#include "affresco/imaging/Limits.hpp"
#include "affresco/imaging/Selection.hpp"
#include "affresco/imaging/Vector.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/ImageCache.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <cstddef>
#include <utility>
#include <vector>

namespace affresco {
class Window;
}

namespace affresco::format::editing {

namespace imaging = affresco::imaging;

/// @brief What a tool does on the canvas: the library's gestures, which a document's tools are named after.
enum class Gesture : std::uint8_t {
	move,            ///< Moves the active layer's pixels.
	selectRectangle, ///< Selects a rectangle.
	selectEllipse,   ///< Selects an ellipse.
	lasso,           ///< Selects a freehand shape.
	polygonLasso,    ///< Selects a polygon, click by click, closed at its first point.
	magicWand,       ///< Selects similar colours.
	crop,            ///< Crops the image to a rectangle.
	paint,           ///< Paints with the brush.
	erase,           ///< Erases with the brush.
	clone,           ///< Paints the image from an offset; the right button sets the source.
	gradient,        ///< Draws a gradient from the press to the release.
	fill,            ///< Fills similar colours.
	sample,          ///< Picks the foreground colour (the background's with the right button).
	pan,             ///< Pans the view.
	zoom,            ///< Zooms in, out with the right button.
	text,            ///< Adds a type layer where pressed, or makes the type layer pressed on the active one.
	shape,           ///< Draws a shape layer from the press to the release (the tool's "vector" options).
	pen,             ///< Adds anchors to the active path (a drag pulls the handles); the first anchor closes it.
	pathSelect,      ///< Drags the active path, or the anchor pressed on.
	quickSelect,     ///< Selects like colours under a brush dragged over them, stopping at edges.
	selectionBox,    ///< Moves the selection's outline, or scales it by a handle of the box around it.
	layerBox,        ///< Moves the active pixel layer, or scales it by a handle of the box around its pixels.
	retouch,         ///< Dodges, burns, sponges, blurs or sharpens with the brush (the "retouch" option).
};

/// @brief The gestures' names, in Gesture's order ("paint", "select-rectangle", ...).
[[nodiscard]] std::span<const std::string_view> gestureNames() noexcept;

/// @brief The limits an image may lower ("limits" in the "images" section), with the library's values.
/// @return {key, value}, in the reference's order.
[[nodiscard]] std::vector<std::pair<std::string_view, std::size_t>> libraryLimits();

/// @brief The gesture of a name.
/// @param name Its name.
/// @return The gesture, or std::nullopt for an unknown name.
[[nodiscard]] std::optional<Gesture> gestureOf(std::string_view name) noexcept;

/// @brief The keys of the tool options (the "setOptions" operation, and a tool's settings in the section).
[[nodiscard]] std::span<const std::string_view> optionKeys() noexcept;

/// @brief A tool a document declares: its own name for a gesture, and the options it sets when chosen.
struct ImageTool {
	std::string name;                     ///< The document's name for it, e.g. "brush".
	Gesture gesture = Gesture::paint;     ///< What it does.
	json settings = json::object();       ///< Options set when it is chosen (optionKeys()).
};

/// @brief One entry of the "images" section, read and checked.
struct ImageDefinition {
	int width = 1;                                           ///< The new image's width.
	int height = 1;                                          ///< The new image's height.
	imaging::PixelFormat format = imaging::PixelFormat::rgba8; ///< The new image's pixels.
	imaging::Pixel background{1.0f, 1.0f, 1.0f, 1.0f};       ///< What the new image's one layer is filled with.
	std::string into;                                        ///< The state path the snapshot goes to ("" for none).
	std::vector<ImageTool> tools;                            ///< The tools, in order (every gesture if none given).
	std::string tool;                                        ///< The tool chosen at first.
	imaging::Limits limits;                                  ///< The library's limits, lowered as it says.
};

/// @brief The most images one screen declares.
inline constexpr std::size_t maxImages = 16;

/// @brief Reads and checks one entry of the "images" section.
/// @param value The entry.
/// @param at Its place, e.g. "images.photo".
/// @return The definition.
/// @throws DocumentError If it is malformed or a limit would rise above the library's; what() names the place.
[[nodiscard]] ImageDefinition readImageDefinition(const json& value, const std::string& at);

/// @brief What the tools do, as the options set it.
struct ToolSettings {
	std::string tool;                                              ///< The document's name of the tool chosen.
	Gesture gesture = Gesture::paint;                              ///< Its gesture.
	imaging::BrushTip tip;                                         ///< paint, erase, clone: the tip.
	imaging::Pixel foreground{0.0f, 0.0f, 0.0f, 1.0f};             ///< The foreground colour.
	imaging::Pixel background{1.0f, 1.0f, 1.0f, 1.0f};             ///< The background colour.
	imaging::SelectionMode mode = imaging::SelectionMode::replace; ///< The selection gestures' mode.
	imaging::SampleOptions sample;                                 ///< magic-wand, fill: tolerance and contiguity.
	imaging::GradientShape shape = imaging::GradientShape::linear; ///< gradient: its shape.
	std::optional<imaging::Gradient> gradient; ///< gradient: its stops; none: foreground to background.
	imaging::GradientOptions gradientOptions;  ///< gradient: reverse, dither and transparency.
	float opacity = 1.0f;                      ///< fill, gradient: 0 to 1.
	bool quickMask = false;                    ///< The paint gestures paint the selection.
	bool autoSelect = false;                   ///< move: a press picks the topmost layer painted under it.
	float cropRatio = 0.0f;                    ///< crop: the width over the height a drag keeps; 0 for any.
	imaging::StrokeMode retouch = imaging::StrokeMode::dodge; ///< retouch: what the brush does to the pixels.
	bool healing = false; ///< clone: the source's texture is laid in the covered pixels' tone (the healing brush).
	std::optional<imaging::Point> cloneSource; ///< clone: the point copied from.
	/// @brief text, shape: what a new type or shape layer starts as (its font, size, shape, stroke); its fill is the
	/// foreground colour.
	imaging::LayerContent vector;
};

/// @brief A press in progress on the canvas.
struct Press {
	bool down = false;        ///< Whether a button is down.
	bool right = false;       ///< Whether it is the right button.
	imaging::Point start;     ///< Where it began, in document pixels.
	imaging::Point last;      ///< Where the pointer was last, in document pixels.
	double surfaceX = 0.0;    ///< Where it began on the surface.
	double surfaceY = 0.0;    ///< Where it began on the surface.
	imaging::CanvasView view; ///< The view when it began.
	bool pan = false;         ///< Whether it pans the view whatever the tool (the space bar was held).
	/// @brief The selection mode of what it selects: Shift held adds, Alt subtracts, both intersect, else the tool's.
	imaging::SelectionMode mode = imaging::SelectionMode::replace;
	bool shiftHeld = false; ///< Whether Shift was held at the press.
	bool altHeld = false;   ///< Whether Alt was held at the press.
	/// @brief A marquee's or crop's corners: from the press to the pointer, a square while Shift is held (not since the
	/// press), from the press as the centre while Alt is.
	imaging::Point boxFrom;
	imaging::Point boxTo; ///< @copydoc boxFrom
};

/// @brief A named copy of an image's layers, taken from the history panel and restored as a step.
struct ImageSnapshot {
	std::string name;             ///< Its name ("Snapshot 1").
	imaging::Structure structure; ///< The layers, their images copied (copy-on-write: sharing tiles).
	std::uint64_t generation = 0; ///< The canvas's generation it was taken in: another document's can't be restored.
};

/// @brief One image being edited: its document on a canvas model, and everything the operations share. Main thread
/// only.
struct ImageDocument {
	/// @brief An image as its definition says: one layer of its size, filled with its background.
	/// @param imageName Its name in the "images" section.
	/// @param read Its definition.
	/// @param source The definition's JSON, kept to notice a different one.
	ImageDocument(std::string imageName, ImageDefinition read, json source);
	/// @brief Ends the stroke and the preview, and takes back what the canvas holds (its pointer callback and the
	/// display transform): the canvas model is shared with the views that show it, which may outlive the image.
	~ImageDocument();
	ImageDocument(const ImageDocument&) = delete;
	ImageDocument& operator=(const ImageDocument&) = delete;
	ImageDocument(ImageDocument&&) = delete;
	ImageDocument& operator=(ImageDocument&&) = delete;

	std::string name;                             ///< Its name in the "images" section.
	ImageDefinition definition;                   ///< Its definition.
	json source;                                  ///< The definition as the document wrote it.
	imaging::Limits limits;                       ///< Bounds of everything opened or made (definition.limits).
	std::shared_ptr<imaging::CanvasModel> canvas; ///< The document; shared with the views that draw it.
	ToolSettings settings;                        ///< The tools' settings.
	imaging::CanvasView view;                     ///< The view the screen shows (zoom and centre).
	imaging::ColorProfile working = imaging::ColorProfile::srgb(); ///< The document's working space.
	imaging::ColorProfile display = imaging::ColorProfile::srgb(); ///< The display's (sRGB when unknown).
	std::optional<imaging::ColorProfile> proof;                    ///< The output proofed against, if any.
	std::optional<imaging::ColorTransform> displayTransform;       ///< Working to display, when they differ.
	std::unique_ptr<imaging::Stroke> stroke;                       ///< The stroke being painted.
	std::unique_ptr<imaging::FilterRun> preview;                   ///< The filter being previewed.
	imaging::Filter previewed;                                     ///< What preview runs.
	Press press;                                                   ///< The press in progress.
	std::optional<imaging::Point> cloneOffset;                     ///< clone: from the point painted to the one copied.
	float pressure = 1.0f;                                 ///< The pen's pressure of the event played (a mouse's is 1).
	bool spaceHeld = false;                                ///< The space bar is held: a press pans the view.
	std::vector<imaging::Point> path;                      ///< lasso, polygon-lasso, quick-select: the points so far.
	imaging::SelectionMode pathMode{};                     ///< polygon-lasso: the mode of the press that began it.
	std::vector<std::uint8_t> saved;                       ///< The bytes last saved or opened (revert reads them).
	std::string message;                                   ///< What the last operation has to say (a status line).
	std::shared_ptr<const imaging::Image> clipboard;       ///< What copy and cut kept, the image's size then.
	imaging::Coverage lastSelection;                       ///< The selection the last deselect took away (reselect).
	std::vector<int> histogram;                            ///< What histogram last counted, by brightness.
	std::uint64_t thumbnailRevision = ~std::uint64_t{0};   ///< The document revision the thumbnails show.
	std::uint64_t thumbnailGeneration = ~std::uint64_t{0}; ///< The document the thumbnails show.
	/// @brief Loads a font of the screen by name, size and style, for type layers; set by the runtime (ImageDocuments).
	std::weak_ptr<const std::function<std::shared_ptr<const Font>(const std::string&, float, FontStyle)>> fonts;
	int pathAnchor = -1;   ///< path-select: the anchor being dragged, or -1 for the whole path.
	imaging::Point pathLast; ///< path-select: where the pointer was at the last move of the press.
	bool typing = false;   ///< text: the canvas types into the active type layer (a press of the tool began it).
	bool pathMoved = false; ///< pen, path-select: whether the press has changed the path yet (later changes coalesce).
	std::vector<ImageSnapshot> snapshots; ///< takeSnapshot: the snapshots, the oldest first.
	/// @brief selection-box, layer-box: the handle pressed (0 to 7 clockwise from the top left, 8 inside to move, 9 the
	/// rotation handle above the top), or -1.
	int boxHandle = -1;
	std::array<float, 4> boxBefore{}; ///< selection-box, layer-box: the box at the press, left, top, right, bottom.
	std::array<float, 4> boxNow{};    ///< selection-box, layer-box: the box as the drag makes it.
	float boxAngle = 0.0f;            ///< selection-box, layer-box: the rotation handle's turn, degrees clockwise.
	/// @brief layer-box: the active layer's box (activeLayerBox()) and the document revision and layer it was measured
	/// at.
	mutable std::optional<std::array<float, 4>> layerBoxCache;
	mutable std::uint64_t layerBoxRevision = ~std::uint64_t{0}; ///< @copydoc layerBoxCache
	mutable std::uint64_t layerBoxLayer = 0;                     ///< @copydoc layerBoxCache
};

/// @brief What shows an image (a "raster" node's view): told when it changes, to draw it again.
class ImageWatcher {
public:
	/// @brief The image changed: its pixels, its view, its selection or its tools, or it was made again (a new
	/// canvas).
	/// @param image The image.
	virtual void imageChanged(ImageDocument& image) = 0;

protected:
	/// @brief Nothing to set up.
	ImageWatcher() = default;
	/// @brief Not destroyed through this interface.
	~ImageWatcher() = default;
	/// @brief Copied with the class that derives from it.
	ImageWatcher(const ImageWatcher&) = default;
	/// @brief Copied with the class that derives from it.
	ImageWatcher& operator=(const ImageWatcher&) = default;
	/// @brief Moved with the class that derives from it.
	ImageWatcher(ImageWatcher&&) noexcept = default;
	/// @brief Moved with the class that derives from it.
	ImageWatcher& operator=(ImageWatcher&&) noexcept = default;
};

/// @brief The images of one runtime, by name, made when an "image" step or a "raster" node first names one.
///
/// Shared (std::shared_ptr in TypeRegistry::imageDocuments()) because the steps and the views that show the images
/// read the same ones, and a view may outlive a screen rebuilt around it. The runtime attaches the document's
/// declarations and the publisher that hands an image to the screen (its snapshot to "into", its thumbnails); the
/// views watch the images they show. Main thread only.
class ImageDocuments {
public:
	/// @brief The "images" section of the document shown, or nullptr when it has none.
	using Declarations = std::function<const json*()>;
	/// @brief Hands an image to the screen: its snapshot to its "into" state path, its thumbnails to the image cache.
	using Publisher = std::function<void(ImageDocument&)>;
	/// @brief Loads a font of the screen by its name ("" for the default), size and style, or returns nullptr.
	using Fonts = std::function<std::shared_ptr<const Font>(const std::string&, float, FontStyle)>;

	/// @brief Attaches the runtime: where the images are declared, and how the screen hears of them.
	/// @param declarations The document's "images" section.
	/// @param publisher The publisher.
	void attach(Declarations declarations, Publisher publisher);
	/// @brief Attaches the screen's fonts, which type layers are drawn with (images hold them weakly).
	/// @param fonts The fonts.
	void attachFonts(Fonts fonts);
	/// @brief Detaches the runtime, which is going away: no image is declared or published after.
	void detach() noexcept;
	/// @brief The image of a name the document declares, made from its entry the first time (image()).
	/// @param name Its name.
	/// @return The image, or nullptr if the document (or no runtime) declares none of that name.
	/// @throws DocumentError If its entry is malformed.
	[[nodiscard]] ImageDocument* declared(const std::string& name);
	/// @brief Tells a watcher whenever the image of a name changes, until unwatch().
	/// @param name The image's name.
	/// @param watcher The watcher; it unwatches before it goes away.
	void watch(const std::string& name, ImageWatcher& watcher);
	/// @brief Stops telling a watcher of an image.
	/// @param name The image's name.
	/// @param watcher The watcher.
	void unwatch(std::string_view name, const ImageWatcher& watcher) noexcept;
	/// @brief An image changed: tells the screen (when it should hear) and the watchers of that image only.
	/// @param image The image.
	/// @param publish Whether the screen hears of it (the publisher): a stroke on its way only draws again.
	/// @throws DocumentError If the publisher can't write the snapshot.
	void changed(ImageDocument& image, bool publish);

	/// @brief The image of a name, made from its definition the first time, and made again when the definition
	/// changes (a new screen with the same name).
	/// @param name Its name.
	/// @param definition Its entry of the "images" section.
	/// @param at Its place, for errors.
	/// @return The image.
	/// @throws DocumentError If the definition is malformed.
	ImageDocument& image(const std::string& name, const json& definition, const std::string& at);
	/// @brief An image already made.
	/// @param name Its name.
	/// @return It, or nullptr.
	[[nodiscard]] ImageDocument* find(std::string_view name) noexcept;
	/// @brief Forgets every image.
	void clear() noexcept { images_.clear(); }

private:
	/// @brief Tells the watchers of an image that it changed.
	/// @param image The image.
	void tell(ImageDocument& image);

	std::map<std::string, std::unique_ptr<ImageDocument>, std::less<>> images_;    ///< The images, by name.
	std::map<std::string, std::vector<ImageWatcher*>, std::less<>> watchers_;      ///< The watchers, by image name.
	Declarations declarations_;                                                    ///< See attach().
	Publisher publisher_;                                                          ///< See attach().
	std::shared_ptr<const Fonts> fonts_;                                           ///< See attachFonts().
};

/// @brief Parses "#rrggbb" or "#rrggbbaa".
/// @param text The text.
/// @return The colour, or std::nullopt if it isn't one.
[[nodiscard]] std::optional<imaging::Pixel> colorOf(std::string_view text) noexcept;

/// @brief Writes a colour as "#rrggbb", or "#rrggbbaa" when it isn't opaque.
/// @param pixel The colour.
/// @return The text.
[[nodiscard]] std::string hexOf(const imaging::Pixel& pixel);

/// @brief A blank document: one layer named "Background", filled with a colour, and no history.
/// @param width Its width.
/// @param height Its height.
/// @param format Its pixels.
/// @param background The fill (transparent leaves the layer empty).
/// @param limits Its bounds.
/// @throws DocumentError If the size is beyond the limits.
[[nodiscard]] std::unique_ptr<imaging::Document> blankDocument(int width, int height, imaging::PixelFormat format,
                                                               const imaging::Pixel& background,
                                                               const imaging::Limits& limits);

/// @brief Replaces the document, keeping the settings, and fits it in the view.
/// @param image The image.
/// @param document The new document.
void replaceDocument(ImageDocument& image, std::unique_ptr<imaging::Document> document);

/// @brief Makes the display transform again after a profile changed (none when it would change nothing).
/// @param image The image.
void updateDisplay(ImageDocument& image);

/// @brief Zooms so the whole document fits, centred.
/// @param image The image.
void fitView(ImageDocument& image);

/// @brief What a screen shows of an image: the document, its layers, history and selection, the colours, the tool.
/// @param image The image.
/// @return The snapshot.
[[nodiscard]] json snapshot(const ImageDocument& image);

/// @brief Sends the layers' thumbnails ("<image>/layer/<id>") and the navigator's picture ("<image>/navigator") to
/// the named images, when the document changed since they were last sent.
/// @param image The image.
/// @param images Where named images go.
void updateThumbnails(ImageDocument& image, ImageCache& images);

/// @brief A document coordinate within reach: at most a billion pixels from the origin, far past any document and near
/// enough that the pixel coordinates the gestures and the canvas compute from it fit an int.
/// @param coordinate The coordinate, finite.
/// @return It, clamped.
[[nodiscard]] double withinReach(double coordinate) noexcept;

/// @brief Plays a pointer event of the canvas with the tool chosen, or, for a press while the space bar is held
/// (ImageDocument::spaceHeld), pans the view until the release. The "pointer" operation and the "raster" node's view
/// both play their events here.
/// @param image The image.
/// @param event The event, in surface and document pixels.
/// @return Whether the screen should hear of it (the document, the view or a colour changed).
bool applyPointer(ImageDocument& image, const imaging::CanvasPointer& event);

/// @brief Draws a type or shape layer's content into new pixels of the document's size (type with the screen's
/// fonts).
/// @param image The image.
/// @param content The content.
/// @return The pixels.
/// @throws DocumentError If the content is too large, or no font can draw its text.
[[nodiscard]] std::shared_ptr<imaging::Image> drawContent(const ImageDocument& image,
                                                          const imaging::LayerContent& content);

/// @brief The box a type or shape layer's content takes: {left, top, right, bottom} (text laid out with its font).
/// @param image The image.
/// @param content The content.
[[nodiscard]] std::array<float, 4> contentBounds(const ImageDocument& image, const imaging::LayerContent& content);

/// @brief Plays a press of the vector gestures (text, shape, pen, path-select).
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool pressVector(ImageDocument& image, imaging::Point at);

/// @brief Plays a drag of the vector gestures.
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool dragVector(ImageDocument& image, imaging::Point at);

/// @brief Plays a release of the vector gestures (a shape is made here).
/// @param image The image.
/// @param at Where, in document pixels.
/// @return Whether the screen should hear of it.
bool releaseVector(const ImageDocument& image, imaging::Point at);

/// @brief Whether the canvas types into the active type layer: the text gesture began typing there, and it is still
/// the active layer.
/// @param image The image.
[[nodiscard]] bool typingInto(const ImageDocument& image);

/// @brief Types into the active type layer: text added at its end, or its last character taken back; one step while
/// typing goes on.
/// @param image The image.
/// @param added The text added (UTF-8), or "" to take the last character back.
/// @throws DocumentError If the text grows past its bound.
void typeText(ImageDocument& image, std::string_view added);

/// @brief The paths of a document as a screen shows them: [{name, closed, points, active}].
/// @param document The document.
[[nodiscard]] json pathsJson(const imaging::Document& document);

/// @brief Offsets the active layer's pixels as one step.
/// @param document The document.
/// @param dx Across.
/// @param dy Down.
/// @throws DocumentError If the active layer can't be moved.
void moveActiveLayer(imaging::Document& document, int dx, int dy);

/// @brief Moves and scales the selection's outline from the box around it to another, as one step.
/// @param image The image.
/// @param from The box it is in, left, top, right, bottom.
/// @param to The box it goes to; its width and height under 1 pixel do nothing.
/// @param angle A turn about its centre too, degrees clockwise.
/// @throws DocumentError If there is no selection.
void transformSelectionTo(ImageDocument& image, const std::array<float, 4>& from, const std::array<float, 4>& to,
                          float angle = 0.0f);

/// @brief The box around the active pixel layer's pixels, measured again only when the document changed.
/// @param image The image.
/// @return Left, top, right and bottom; nothing when the active layer isn't a pixel layer or has no pixels.
[[nodiscard]] std::optional<std::array<float, 4>> activeLayerBox(const ImageDocument& image);

/// @brief Moves and scales the active pixel layer from the box around its pixels to another, as one step (Free
/// Transform).
/// @param image The image.
/// @param from The box it is in, left, top, right, bottom.
/// @param to The box it goes to; its width and height under 1 pixel do nothing.
/// @param angle A turn about its centre too, degrees clockwise.
/// @throws DocumentError If the layer can't be transformed.
void transformLayerTo(ImageDocument& image, const std::array<float, 4>& from, const std::array<float, 4>& to,
                      float angle = 0.0f);

/// @brief The handle of a selection box under a point: 0 to 7 clockwise from the top left corner, 8 inside, 9 the
/// rotation handle (boxRotationHandle()), or -1.
/// @param box The box, left, top, right, bottom, in document pixels.
/// @param at The point.
/// @param reach How near a handle the point must be, in document pixels.
[[nodiscard]] int boxHandleAt(const std::array<float, 4>& box, imaging::Point at, float reach) noexcept;

/// @brief Where a box's rotation handle is: above the middle of its top, four reaches up.
/// @param box The box, left, top, right, bottom, in document pixels.
/// @param reach How near a handle a press must be, in document pixels.
[[nodiscard]] imaging::Point boxRotationHandle(const std::array<float, 4>& box, float reach) noexcept;

/// @brief The box a handle's drag makes: the handle follows the pointer, the opposite side stays (inside moves it).
/// @param box The box at the press.
/// @param handle The handle (boxHandleAt()).
/// @param dx How far the pointer moved across.
/// @param dy How far it moved down.
[[nodiscard]] std::array<float, 4> draggedBox(std::array<float, 4> box, int handle, float dx, float dy) noexcept;

/// @brief Crops the document to a rectangle; the history starts again, since a crop changes the size.
/// @param image The image.
/// @param x Its left.
/// @param y Its top.
/// @param width Its width.
/// @param height Its height.
/// @throws DocumentError If the rectangle is empty.
void crop(ImageDocument& image, int x, int y, int width, int height);

/// @brief A number argument, within the range of a float so that it narrows to one safely.
/// @param arguments The arguments.
/// @param key Its key.
/// @param fallback When it is absent, not a number or not finite.
/// @return It, between -FLT_MAX and FLT_MAX.
[[nodiscard]] double numberOf(const json& arguments, std::string_view key, double fallback) noexcept;

/// @brief A whole number argument, rounded toward zero and within the range of an int.
/// @param arguments The arguments.
/// @param key Its key.
/// @param fallback When it is absent, not a number or not finite.
/// @return It.
[[nodiscard]] int wholeOf(const json& arguments, std::string_view key, int fallback) noexcept;

/// @brief A text argument.
/// @param arguments The arguments.
/// @param key Its key.
/// @param fallback When it is absent or not text.
/// @return It.
[[nodiscard]] std::string textOf(const json& arguments, std::string_view key, std::string_view fallback = "");

/// @brief A boolean argument.
/// @param arguments The arguments.
/// @param key Its key.
/// @param fallback When it is absent or not a boolean.
/// @return It.
[[nodiscard]] bool flagOf(const json& arguments, std::string_view key, bool fallback) noexcept;

/// @brief The layer an argument "id" names (its id as text), or the active layer without one.
/// @param image The image.
/// @param arguments The arguments.
/// @return The layer's id.
/// @throws DocumentError If there is no such layer.
[[nodiscard]] std::uint64_t layerOf(const ImageDocument& image, const json& arguments);

/// @brief Ends a stroke or a filter preview in progress, before another edit.
/// @param image The image.
void settle(ImageDocument& image);

/// @brief Selects nothing, one step, keeping the selection there was for reselect (select's "reselect").
/// @param image The image.
void deselectKeeping(ImageDocument& image);

/// @brief A selection mode by its name.
/// @param name "replace", "add", "subtract" or "intersect".
/// @param fallback When it is none of them.
/// @return The mode.
[[nodiscard]] imaging::SelectionMode selectionModeOf(std::string_view name, imaging::SelectionMode fallback) noexcept;

/// @brief A point argument: an object with x and y, within reach.
/// @param arguments The arguments.
/// @param key Its key.
/// @return The point.
/// @throws DocumentError If it is missing.
[[nodiscard]] imaging::Point pointOf(const json& arguments, std::string_view key);

/// @brief Chooses a tool by the document's name for it, and sets the options it declares.
/// @param image The image.
/// @param name The tool's name.
/// @throws DocumentError If the image has no such tool, or its options are malformed.
void chooseTool(ImageDocument& image, const std::string& name);

/// @brief Sets tool options: the brush, the sampling, the gradient and the colours (optionKeys()).
/// @param settings The settings.
/// @param cloneOffset The clone offset, forgotten when the clone source is set.
/// @param limits The bounds of the brush.
/// @param arguments The options set.
/// @throws DocumentError If an option is malformed.
void setOptions(ToolSettings& settings, std::optional<imaging::Point>& cloneOffset, const imaging::Limits& limits,
                const json& arguments);

} // namespace affresco::format::editing
