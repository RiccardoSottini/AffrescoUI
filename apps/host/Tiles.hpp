#pragma once

/// @file
/// The host's live tiles: each app the Launcher opened, drawn in its `tile` form (Screen::tileForm()) offscreen and
/// given to the Launcher as the named image `tile:<app id>`, which its grid shows over the app's card while it is
/// open. The Launcher receives a picture only, never the app's state or tree.

#include <affresco/affresco.hpp>
#include <affresco/render/Clock.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

namespace affresco {
class Embedding;
} // namespace affresco

namespace host {

/// A tile's size, in window units, and its pixels per unit.
inline constexpr int tileWidth = 288;
inline constexpr int tileHeight = 180;   ///< See tileWidth.
inline constexpr float tileScale = 2.0F; ///< See tileWidth.
/// The shortest time between two pictures of one tile, in milliseconds: at most 2 a second.
inline constexpr double tileInterval = 500.0;
/// The state revisions a tile's screen takes before it is built afresh: each is a commit in its history, which
/// would otherwise grow for as long as the app runs.
inline constexpr int tileRevisions = 64;

/// The document a tile is drawn from: the app's look (fonts, colours, tokens, theme, strings, styles, components),
/// its state as it is now, what it computes from it, and the tile as the root, in a window of the tile's size. Its
/// actions are kept so the components that name them still build, but nothing runs them: no `onLoad`, `watch`,
/// keys, menus, channels or data come along, and the tile gets no input.
/// @param document The app's document.
/// @param state Its state now.
/// @param tile Its tile form (Screen::tileForm()).
/// @return The tile's document.
[[nodiscard]] affresco::json tileDocument(const affresco::json& document, const affresco::json& state,
                                          const affresco::json& tile);

/// Draws the tiles of the apps the Launcher opened, offscreen in the Launcher's OpenGL context, at most every
/// tileInterval and only when the app updated (Screen::lastUpdate(): a count, nothing serialised when idle), and gives
/// each to the Launcher's screen as the image `tile:<app id>`; an app that closes takes its image with it. Main thread
/// only.
class Tiles {
public:
	/// Starts watching, on the Launcher's window's timers.
	/// @param launcher The Launcher's screen; outlives this.
	/// @param window Its window; outlives this.
	Tiles(affresco::Screen& launcher, affresco::Window& window);
	/// Stops, removes the images and deletes the offscreen windows in the Launcher's context.
	~Tiles();

	Tiles(const Tiles&) = delete;            ///< Its timer holds it.
	Tiles& operator=(const Tiles&) = delete; ///< Its timer holds it.
	Tiles(Tiles&&) = delete;                 ///< Its timer holds it.
	Tiles& operator=(Tiles&&) = delete;      ///< Its timer holds it.

	/// Draws an app's tile from now on.
	/// @param id The app's id (its image is `tile:<id>`).
	/// @param app Its screen; must stay until remove().
	/// @param folder Its screen file's folder, where the tile's files (its icon, its fonts) are read.
	void add(const std::string& id, affresco::Screen& app, std::filesystem::path folder);
	/// Stops drawing an app's tile and removes its image.
	/// @param app Its screen; nothing happens for one not added.
	void remove(const affresco::Screen& app);

private:
	/// An app whose tile is drawn, and the offscreen screen it is drawn with.
	struct Tile {
		std::string id{};                               ///< Its id.
		std::string image{};                            ///< Its image's name among the Launcher's: `tile:<id>`.
		affresco::Screen* app = nullptr;                ///< Its screen.
		std::filesystem::path folder{};                 ///< Its screen file's folder.
		std::uint64_t updates = ~std::uint64_t{0};      ///< The app's update count at the last picture; none yet.
		affresco::json look{};                          ///< The tile's document without its state, as built.
		int revisions = 0;                              ///< The state revisions its screen took since built.
		std::unique_ptr<affresco::Embedding> embedding; ///< The offscreen window, in the Launcher's context.
		std::unique_ptr<affresco::Screen> screen;       ///< The tile's screen, built into it (destroyed first).
	};

	/// Draws the tiles that changed, then waits tileInterval again.
	void tick();
	/// Draws one tile again if its app updated since the last picture: its state by a revision of the tile's screen,
	/// or a new screen when the tile's look changed or after tileRevisions. An app with a data layer gets its
	/// derived tile (Screen::tileForm()): a written one could read that layer, which the tile's screen lacks.
	/// @param tile The tile.
	void refresh(Tile& tile);
	/// Builds a tile's screen afresh, in a new offscreen window, with no history.
	/// @param tile The tile.
	/// @param document Its document (tileDocument()).
	void build(Tile& tile, const affresco::json& document);
	/// Draws a tile's screen and gives the picture to the Launcher.
	/// @param tile The tile.
	void draw(const Tile& tile);
	/// Deletes a tile's offscreen screen and window in the Launcher's context, where their OpenGL objects live, and
	/// forgets its look.
	/// @param tile The tile.
	void release(Tile& tile);

	affresco::Screen& launcher_;                    ///< The Launcher's screen.
	affresco::Window& window_;                      ///< Its window: its timers and its OpenGL context.
	std::map<const affresco::Screen*, Tile> tiles_; ///< The tiles, by their app's screen.
	affresco::SteadyClock clock_;                   ///< The offscreen windows' clock.
	std::uint64_t timer_ = 0;                       ///< The next tick, on the window's timers.
};

} // namespace host
