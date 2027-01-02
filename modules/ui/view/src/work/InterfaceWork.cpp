/// @file
/// format::useInterface(): everything the interface gives the document's modules, in one place.

#include "InterfaceWork.hpp"

#include "AudioPlayers.hpp"
#include "ImageOperations.hpp"
#include "InterfaceRunners.hpp"

#include "affresco/render/Bitmap.hpp"

#include <array>
#include <vector>

namespace affresco::format {

namespace {

/// The operations of the "image" step, as the checker reads them.
/// @return They, in the reference's order.
std::vector<ImageOperationWords> imageWords() {
	std::vector<ImageOperationWords> words;
	for(const editing::ImageOperation& operation : editing::imageOperations())
		words.push_back({.name = operation.name, .with = operation.with});
	return words;
}

/// Decodes a picture (InterfaceParts::probePicture).
/// @param bytes Its bytes.
/// @return Its size.
json pictureSize(std::span<const std::uint8_t> bytes) {
	const std::shared_ptr<const Bitmap> bitmap = Bitmap::decode(bytes, {});
	return {{"width", bitmap->width()}, {"height", bitmap->height()}};
}

/// The work of every function the interface works out.
/// @return It.
std::span<const FunctionWork> functionWork() {
	static const std::vector<FunctionWork> all = [] {
		std::vector<FunctionWork> work;
		for(const std::span<const FunctionWork> group :
		    {detail::curveWork(), detail::keyframeWork(), detail::gitWork(), detail::meshWork()})
			work.insert(work.end(), group.begin(), group.end());
		return work;
	}();
	return all;
}

/// The runners of the interface's steps.
/// @return They.
std::span<const InterfaceSteps> stepWork() {
	static const std::array steps{
	    InterfaceSteps{.group = "navigation", .run = navigationSteps()},
	    InterfaceSteps{.group = "editor", .run = editorSteps()},
	    InterfaceSteps{.group = "keys", .run = keySteps()},
	    InterfaceSteps{.group = "folder", .run = folderSteps()},
	    InterfaceSteps{.group = "file", .run = fileSteps()},
	    InterfaceSteps{.group = "export", .run = exportSteps()},
	    InterfaceSteps{.group = "scene", .run = sceneSteps()},
	    InterfaceSteps{.group = "pick", .run = pickSteps()},
	    InterfaceSteps{.group = "speech", .run = speechSteps()},
	    InterfaceSteps{.group = "portal", .run = portalSteps()},
	    InterfaceSteps{.group = "view", .run = formSteps()},
	    InterfaceSteps{.group = "windows", .run = windowSteps()},
	    InterfaceSteps{.group = "terminal", .run = terminalSteps()},
	    InterfaceSteps{.group = "image", .run = imageSteps()},
	    InterfaceSteps{.group = "audio", .run = audioSteps()},
	    InterfaceSteps{.group = "attach", .run = attachSteps()},
	    InterfaceSteps{.group = "clipboard", .run = clipboardSteps()},
	};
	return steps;
}

} // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): only making the tables can throw, if memory runs out at the start
bool useInterface() noexcept {
	static const bool given = [] {
		provideInterface({.functions = functionWork(),
		                  .steps = stepWork(),
		                  .images = imagesValidator(),
		                  .imageOperations = imageWords,
		                  .probePicture = pictureSize,
		                  .probeSound = probeSound});
		return true;
	}();
	return given;
}

} // namespace affresco::format
