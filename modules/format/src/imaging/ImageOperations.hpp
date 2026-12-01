#pragma once

/// @file
/// @brief format::editing::ImageOperation: what the "image" step can do to an image, one table that the step runs and
/// the checker and the reference can list.

#include "ImageDocuments.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format::editing {

/// @brief Runs an operation on an image.
/// @param image The image.
/// @param with The step's "with", an object.
/// @param window Shows file dialogs; null when there is no window (then opening fails and saving only keeps the
/// bytes for revert).
/// @throws std::exception (DocumentError, mostly) If the operation can't be done; what() says why.
using ImageOperationRunner = void (*)(ImageDocument& image, const json& with, Window* window);

/// @brief One operation of the "image" step.
struct ImageOperation {
	std::string_view name;              ///< Its name, the step's "image" value, e.g. "addLayer".
	std::vector<std::string_view> with; ///< The keys of "with" it reads.
	std::string_view summary;           ///< What it does, in one sentence.
	ImageOperationRunner run = nullptr; ///< Runs it.
};

/// @brief The operations, in the order the reference lists them; built once, never changed.
/// @return The table.
[[nodiscard]] std::span<const ImageOperation> imageOperations();

/// @brief An operation by its name.
/// @param name The name.
/// @return It, or nullptr.
[[nodiscard]] const ImageOperation* findImageOperation(std::string_view name);

/// @brief newImage, open, save, revert (ImageFiles.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> fileOperations();
/// @brief open with an asset: opens a PNG, JPEG or SVG the screen has as the document (`{"asset": name}`, which
/// the image step resolves; ImageFiles.cpp). Revert opens it again (an SVG as the PNG of its pixels).
/// @param image The image.
/// @param type The asset's type.
/// @param bytes Its bytes.
/// @throws DocumentError When it isn't a picture within the limits.
void openAsset(ImageDocument& image, std::string_view type, const std::string& bytes);
/// @brief undo, redo, history, clearHistory and the layer operations (ImageLayers.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> layerOperations();
/// @brief select, feather, fillSelection, crop, the filters (ImageEdits.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> editOperations();
/// @brief snapshot, fit, zoom, setTool, setOptions, setProfile, pointer (ImageView.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> viewOperations();

/// @brief canvasSize, imageSize, rotateCanvas, flipCanvas, convertFormat, transformLayer, transformSelection,
/// alignLayer, distributeLayers (ImageTransforms.cpp), then the merges and the clipboard's.
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> transformOperations();
/// @brief mergeDown, mergeVisible, flatten, deleteHidden (ImageMerges.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> mergeOperations();
/// @brief copy, cut, paste, clear (ImageClipboard.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> clipboardOperations();

/// @brief The list of a layer's siblings in a structure (ImageMerges.cpp).
/// @param structure The structure.
/// @param parent The parent's id, or 0 for the top.
/// @return The list, the bottom first.
[[nodiscard]] std::vector<std::uint64_t>& siblingsOf(imaging::Structure& structure, std::uint64_t parent);
/// @brief Puts a new pixel layer with an image into a structure (ImageMerges.cpp).
/// @param structure The structure.
/// @param name Its name.
/// @param pixels Its image.
/// @param parent Its parent's id, or 0 for the top.
/// @param index Its place among its siblings, the bottom 0.
/// @return Its id; it is the active layer.
std::uint64_t placeLayer(imaging::Structure& structure, const std::string& name, std::shared_ptr<imaging::Image> pixels,
                         std::uint64_t parent, std::size_t index);
/// @brief The layers of a structure composited into one image of a document's size, as the compositor shows them
/// (ImageMerges.cpp).
/// @param document The document whose images the structure names.
/// @param structure The structure (its root is what is composited).
/// @param under A colour laid under everything, if any.
/// @return The image.
[[nodiscard]] std::shared_ptr<imaging::Image> flattened(const imaging::Document& document,
                                                        const imaging::Structure& structure,
                                                        const std::optional<imaging::Pixel>& under);

/// @brief addText, addShape, editContent, rasterize and the path operations (ImageVectors.cpp).
/// @return The operations.
[[nodiscard]] std::vector<ImageOperation> vectorOperations();

/// @brief Changes the document's paths as one step (ImageVectors.cpp).
/// @param image The image.
/// @param name The step's name.
/// @param change The change.
/// @param coalesce Whether it joins a step of the same name just before.
void changePaths(ImageDocument& image, const std::string& name, const std::function<void(imaging::Structure&)>& change,
                 bool coalesce = false);
/// @brief The active path of a structure, or a DocumentError (ImageVectors.cpp).
/// @param structure The structure.
/// @return It.
[[nodiscard]] imaging::VectorPath& activePath(imaging::Structure& structure);
/// @brief The active path of a document, or a DocumentError (ImageVectors.cpp).
/// @param document The document.
/// @return It.
[[nodiscard]] const imaging::VectorPath& activePath(const imaging::Document& document);
/// @brief A new path named after the paths there ("Path 1", "Path 2"...), made the active one (ImageVectors.cpp).
/// @param structure The structure.
/// @param name Its name, or "" for the next free one.
void addPath(imaging::Structure& structure, std::string name);

/// @brief The anchor of the active path near a point, within a grab's reach on screen (ImagePens.cpp).
/// @param image The image.
/// @param at The point.
/// @return Its index, or -1.
[[nodiscard]] int anchorNear(const ImageDocument& image, imaging::Point at);
/// @brief pen's press: edits the active path where pressed on it, else adds an anchor at its end (ImagePens.cpp).
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool pressPen(ImageDocument& image, imaging::Point at);
/// @brief pen's drag: pulls the new (or converted) anchor's handles, symmetric about it (ImagePens.cpp).
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool dragPen(const ImageDocument& image, imaging::Point at);
/// @brief path-select's drag: moves the anchor pressed on (with its handles), or the whole active path
/// (ImagePens.cpp).
/// @param image The image.
/// @param at Where.
/// @return Whether it changed anything.
bool dragPathSelect(ImageDocument& image, imaging::Point at);

/// @brief The longest layer name or file name an operation takes.
inline constexpr std::size_t maxNameLength = 256;

/// @brief A name argument, at most maxNameLength bytes.
/// @param with The arguments.
/// @param key Its key.
/// @param fallback When it is absent or not text.
/// @return It.
/// @throws DocumentError If it is longer.
[[nodiscard]] std::string nameOf(const json& with, std::string_view key, std::string_view fallback = "");

} // namespace affresco::format::editing
