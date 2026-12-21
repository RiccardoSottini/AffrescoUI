#pragma once

/// @file
/// The exploded view of an app's layers: a host screen (exploded.screen.json or .lisp) in a borderless window exactly
/// over the app's, holding one `scene` node with a plane per layer's picture (affresco::Screen::drawLayerPictures()),
/// the base at the back, flying apart; a drag turns them, scroll zooms, a click on a plane selects its row in the
/// panel, and Escape or Mod+E closes it. A picture only: no input reaches the app, which keeps running behind it. The
/// view closes when the app's window is resized, since it no longer covers it.

#include "Layers.hpp"

#include <affresco/affresco.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

	/// Draws the layers of the view shown and opens the view over the app's window, without taking the focus; when
	/// it is open already, it comes forward.
	/// @return false if it couldn't be opened, with the reason in error().
	bool open();
	/// Closes the view: its screen, then its window. Not from the view's own callbacks: closeLater() is.
	void close();
	/// Closes the view once the event being delivered is over, so that its window isn't destroyed under its own
	/// input (Escape, the window's close). A view opened again meanwhile stays open.
	void closeLater();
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
	/// The view's window, while open; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Window* window() const noexcept { return window_; }
	/// The layer of each plane shown, the base first; for tests.
	/// @return Their keys (affresco::LayerPicture::key); empty while closed.
	[[nodiscard]] const std::vector<std::string>& planes() const noexcept { return keys_; }
	/// The bytes of the planes' pictures shown, as PNG files; for tests and the measures.
	/// @return Their sum; 0 while closed.
	[[nodiscard]] std::size_t pictureBytes() const noexcept { return bytes_; }

private:
	/// Opens the window over the app's, with the screen in it.
	void openWindow();
	/// Gives the screen the host's calls: exploded.planes, exploded.pick and exploded.close.
	void registerCalls();

	Layers& layers_;                        ///< The app's layers.
	const Layers::Link& link_;              ///< What they work with.
	std::string error_{};                   ///< See error().
	affresco::Screen* opened_ = nullptr;    ///< See opened().
	std::optional<affresco::Screen> own_{}; ///< The view's screen, while open.
	affresco::Window* window_ = nullptr;    ///< Its window, while open.
	std::string planes_{};                  ///< The answer to exploded.planes: the scene, as JSON text.
	std::vector<std::string> keys_{};       ///< See planes().
	std::size_t bytes_ = 0;                 ///< See pictureBytes().
	affresco::Connection resized_ = 0;      ///< To the app's window's onResize, while open.
	affresco::Connection closing_ = 0;      ///< To the view's window's onCloseRequested, while open.
	std::size_t opening_ = 0;               ///< Counts the openings: a close posted for an earlier one does nothing.
	std::shared_ptr<Exploded*> self_;       ///< Lets a posted close know whether this is still there.
};

} // namespace host
