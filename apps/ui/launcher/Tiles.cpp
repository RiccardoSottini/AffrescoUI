/// @file
/// The host's live tiles (Tiles.hpp).

#include "Tiles.hpp"

#include <affresco/format/Runtime.hpp>
#include <affresco/render/Embedding.hpp>

#define GLFW_INCLUDE_NONE // GLFW only: no system OpenGL header (Linux may have none installed)
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace host {

namespace {

/// The sections of an app's document a tile keeps: how it looks and what it computes, never what runs or reaches out.
constexpr std::array<std::string_view, 13> tileSections{"version",  "format",     "fonts",   "languages", "colors",
                                                        "tokens",   "theme",      "strings", "styles",    "components",
                                                        "computed", "stateTypes", "actions"};

/// Looks an OpenGL function up in the current context, for the offscreen window.
/// @param name The function's name.
/// @return Its address, or nullptr.
void* glFunction(const char* name) {
	return reinterpret_cast<void*>(glfwGetProcAddress(name)); // NOLINT(*-reinterpret-cast): GLFW's own type
}

/// Turns premultiplied pixels into straight ones, as Screen::setImage() takes them.
/// @param pixels RGBA, premultiplied; changed in place.
void unpremultiply(std::vector<std::uint8_t>& pixels) {
	for(std::size_t at = 0; at + 3U < pixels.size(); at += 4U) {
		const unsigned alpha = pixels[at + 3U];
		if(alpha == 0U || alpha == 255U) continue;
		for(std::size_t channel = 0; channel < 3U; ++channel)
			pixels[at + channel] =
			    static_cast<std::uint8_t>(std::min(255U, (pixels[at + channel] * 255U + alpha / 2U) / alpha));
	}
}

/// The name of an app's tile among the Launcher's images.
/// @param id The app's id.
/// @return `tile:<id>`.
std::string imageName(const std::string& id) { return "tile:" + id; }

/// Whether an app reads a data layer (`models`, `queries`), which a tile's screen doesn't have.
/// @param document The app's document.
/// @return true if it does.
bool readsData(const affresco::json& document) {
	return std::ranges::any_of(std::array<std::string_view, 2>{"models", "queries"}, [&](std::string_view section) {
		const auto found = document.find(section);
		return found != document.end() && !found->empty();
	});
}

} // namespace

affresco::json tileDocument(const affresco::json& document, const affresco::json& state, const affresco::json& tile) {
	affresco::json made = affresco::json::object();
	for(const std::string_view section : tileSections)
		if(const auto found = document.find(section); found != document.end()) made[std::string(section)] = *found;
	made["window"] = {{"title", "tile"}, {"width", tileWidth}, {"height", tileHeight}};
	made["state"] = state.is_object() ? state : affresco::json::object();
	made["root"] = tile;
	return made;
}

Tiles::Tiles(affresco::Screen& launcher, affresco::Window& window) : launcher_(launcher), window_(window) {
	timer_ = window_.setTimer(tileInterval, [this] { tick(); });
}

Tiles::~Tiles() {
	window_.cancelTimer(timer_);
	for(auto& [screen, tile] : tiles_) {
		launcher_.setImage(tile.image, nullptr);
		release(tile);
	}
}

void Tiles::add(const std::string& id, affresco::Screen& app, std::filesystem::path folder) {
	Tile& tile = tiles_[&app];
	release(tile);
	tile = Tile{};
	tile.id = id;
	tile.image = imageName(id);
	tile.app = &app;
	tile.folder = std::move(folder);
}

void Tiles::remove(const affresco::Screen& app) {
	const auto found = tiles_.find(&app);
	if(found == tiles_.end()) return;
	launcher_.setImage(found->second.image, nullptr);
	release(found->second);
	tiles_.erase(found);
}

void Tiles::release(Tile& tile) {
	if(!tile.embedding && !tile.screen) return;
	if(window_.nativeHandle()) glfwMakeContextCurrent(window_.nativeHandle());
	tile.screen.reset(); // before the window it is built into
	tile.embedding.reset();
	tile.look = affresco::json{};
}

void Tiles::tick() {
	for(auto& [screen, tile] : tiles_) refresh(tile);
	timer_ = window_.setTimer(tileInterval, [this] { tick(); });
}

void Tiles::refresh(Tile& tile) {
	if(!window_.nativeHandle()) return; // a headless Launcher draws nothing
	const std::uint64_t updates = tile.app->lastUpdate().updates;
	if(updates == tile.updates) return; // nothing changed since the last picture (or since it failed)
	tile.updates = updates;
	try {
		const affresco::json document = affresco::json::parse(tile.app->documentJson());
		// a written tile reading the data layer would draw empty here: the derived one stands in for it
		affresco::json look =
		    tileDocument(document, affresco::json::object(), tile.app->tileForm(!readsData(document)));
		affresco::json state = affresco::json::parse(tile.app->stateJson());
		if(!tile.screen || look != tile.look || tile.revisions >= tileRevisions) {
			affresco::json made = look;
			made["state"] = state.is_object() ? std::move(state) : affresco::json::object();
			build(tile, made);
			tile.look = std::move(look);
		} else {
			const affresco::json revision = {
			    {"author", "host"},
			    {"message", "the app's state"},
			    {"patch",
				 affresco::json::array({{{"op", "replace"}, {"path", "/state"}, {"value", std::move(state)}}})}};
			std::string error;
			if(!tile.screen->applyRevision(revision.dump(), &error)) throw std::runtime_error(error);
			++tile.revisions;
		}
		draw(tile);
	} catch(const std::exception& error) { // a tile that can't be drawn keeps its last picture: the app goes on
		release(tile);
		affresco::log(affresco::LogLevel::Warning, "the tile of " + tile.id + " can't be drawn: " + error.what());
	}
}

void Tiles::build(Tile& tile, const affresco::json& document) {
	release(tile);
	glfwMakeContextCurrent(window_.nativeHandle());
	tile.embedding = std::make_unique<affresco::Embedding>(glFunction, clock_, "tile", tileWidth, tileHeight);
	tile.screen = std::make_unique<affresco::Screen>(affresco::Screen::fromString(document.dump(), tile.folder));
	tile.screen->embed(*tile.embedding);
	tile.revisions = 0;
}

void Tiles::draw(const Tile& tile) {
	glfwMakeContextCurrent(window_.nativeHandle());
	tile.embedding->setAppearance(window_.colorScheme(), true);
	tile.screen->waitForImages();
	const int width = static_cast<int>(tileWidth * tileScale);
	const int height = static_cast<int>(tileHeight * tileScale);
	std::vector<std::uint8_t> pixels = tile.embedding->renderPixels(width, height, tileScale);
	if(pixels.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U) return;
	unpremultiply(pixels);
	launcher_.setImage(tile.image, width, height, pixels);
}

} // namespace host
