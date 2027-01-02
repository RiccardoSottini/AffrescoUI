#pragma once

/// @file
/// detail::takePicture: draws what a window shows, and compares it with a golden image or saves it.

#include "affresco/automation/Scenarios.hpp"

#include <filesystem>
#include <string>

namespace affresco {
class Window;
namespace detail {
struct RgbImage;
}
} // namespace affresco

namespace affresco::automation::detail {

/// What a picture step asks for.
enum class PictureKind {
	Expect, ///< `expect image`: compare with the golden image.
	Capture ///< `capture`: save it, compare nothing.
};

/// What a picture is drawn from: a window at a scale, through a folder of the run's own. Holds references
/// only, for the length of one takePicture call.
struct Camera {
	Window& window;                       ///< The window; it must be able to draw (not headless).
	float scale;                          ///< Pixels per window unit (1 to 4, in quarters).
	const std::filesystem::path& scratch; ///< A folder of this run's own, for the drawn frame.
	bool presented = false; ///< The frame as shown, a morph in flight included (Scenario::morph); else the settled app.
};

/// Draws what a window shows offscreen, as the rendering check always has (Window::saveScreenshot at a fixed
/// scale), then compares it with its golden image or saves it, as the options say.
/// @param camera The window, its scale, and the folder for the drawn frame.
/// @param name The picture's name: `<scenario>-<name in the step>`.
/// @param kind Expect or Capture.
/// @param options Where golden images are and where pictures go.
/// @return What became of it; its problem says why when it Differs.
[[nodiscard]] Picture takePicture(const Camera& camera, const std::string& name, PictureKind kind,
                                  const Options& options);

/// Records a frame as its golden image, or compares it with the one there, as the options' policy says. A
/// golden image that is a link is never written through, and one over 256 MiB is never read.
/// @param frame What the window showed.
/// @param picture The picture: Recorded, Same, or Differs with its problem.
/// @param options Where golden images are, and when to record them.
void checkGolden(const affresco::detail::RgbImage& frame, Picture& picture, const Options& options);

} // namespace affresco::automation::detail
