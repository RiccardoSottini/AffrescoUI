#pragma once

/// @file
/// The host's side of a drawing the person sent with a request (the Toolbox's Draw, Window::sketch()): while a
/// proposal that answers it is previewed, the drawing's ink shows faintly over the app (Window::showInk()), and what
/// the proposal adds grows out of where the person drew (Morph::growFrom()).

#include <affresco/affresco.hpp>

#include <optional>

namespace host {

/// Where a proposal that answers a drawing grows from: the bounds of the drawing's first region (a box, an ellipse or
/// a place the person marked).
/// @param sketch A drawing's record (Screen::sketchFor()).
/// @return The region, in window units; std::nullopt if the drawing marks none (only arrows, crosses, lines or ink).
[[nodiscard]] std::optional<affresco::Rect> firstRegion(const affresco::json& sketch);

/// Follows the proposal previewed in one app's window: while it answers a drawing, shows that drawing's ink, and
/// makes the preview's new parts grow from its first region; hides the ink when the preview ends or moves to a
/// proposal with none. Main thread only, as the screen and the window are.
class Draw {
public:
	/// Listens for the review (VersionControl::onReviewChanged), which a preview starting or ending changes.
	/// @param screen The app's screen; must outlive this.
	/// @param window Its window; must outlive this.
	Draw(affresco::Screen& screen, affresco::Window& window);
	/// Stops listening, and hides the ink it shows.
	~Draw();
	Draw(const Draw&) = delete;            ///< It holds a connection to the screen's review.
	Draw& operator=(const Draw&) = delete; ///< It holds a connection to the screen's review.

	/// Shows or hides the ink for the proposal previewed now; nothing if it is the one followed already.
	void follow();

private:
	affresco::Screen& screen_;         ///< The app's screen.
	affresco::Window& window_;         ///< Its window.
	affresco::Connection reviews_ = 0; ///< The screen's onReviewChanged.
	std::optional<int> previewed_;     ///< The proposal followed, if one is previewed.
	bool shown_ = false;               ///< Whether this shows ink (Window::showInk()).
};

} // namespace host
