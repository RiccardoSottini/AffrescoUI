#pragma once

/// @file
/// The exploded view of an app's layers: a host screen (exploded.screen.json or .lisp) in a borderless window exactly
/// over the app's, holding one `scene` node with a plane per layer's picture (affresco::Screen::drawLayerPictures()),
/// the base at the back, flying apart; drag orbits, scroll zooms, a click on a plane selects its row in the panel, and
/// Escape closes it. A picture only: no input reaches the app, which keeps running behind it. Not built yet: it opens
/// no window.

#include "Layers.hpp"

#include <affresco/affresco.hpp>

#include <string>
#include <string_view>

namespace host {

/// One app's exploded view; made and owned by its Layers.
class Exploded {
public:
	/// Makes the view, closed.
	/// @param layers The app's layers, whose rows its planes select; must outlive this.
	/// @param link What the layers work with; must outlive this.
	Exploded(Layers& layers, const Layers::Link& link);
	/// Closes the view.
	~Exploded();
	Exploded(const Exploded&) = delete;            ///< It owns a window.
	Exploded& operator=(const Exploded&) = delete; ///< It owns a window.

	/// Draws the layers of the view shown and opens the view over the app's window. Not built yet: it opens none.
	/// @return false if it couldn't be opened, with the reason in error().
	bool open();
	/// Closes the view.
	void close();
	/// Tells whether the view is open.
	/// @return true if it is.
	[[nodiscard]] bool isOpen() const noexcept;
	/// The view's screen, once it has been opened; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Screen* opened() const noexcept;
	/// Why the last open() failed.
	/// @return It; empty after a success.
	[[nodiscard]] const std::string& error() const noexcept { return error_; }
	/// A click on a plane: selects its layer's row in the panel (Layers::select()).
	/// @param key The plane's layer (affresco::LayerPicture::key).
	void pick(std::string_view key);

private:
	Layers& layers_;                     ///< The app's layers.
	const Layers::Link& link_;           ///< What they work with.
	std::string error_{};                ///< See error().
	affresco::Screen* opened_ = nullptr; ///< See opened().
};

} // namespace host
