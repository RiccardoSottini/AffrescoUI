/// @file
/// host::Layers: an app's view of its layers, its file, and the calls between its panel and its exploded view. Not
/// built yet: every change of the view is refused, and the file is neither read nor written.

#include "Layers.hpp"

#include "Exploded.hpp"
#include "LayersWindow.hpp"
#include "PersonFiles.hpp"

#include <utility>

namespace host {

namespace {

/// Why a change of the view is refused while layers aren't built.
constexpr std::string_view notBuilt = "layers are not built yet";

} // namespace

std::filesystem::path layersFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                 const std::filesystem::path& entry) {
	return personFile(dataDirectory, appId, entry, "layers");
}

Layers::Layers(Link link)
    : link_(std::move(link)), panel_(std::make_unique<LayersWindow>(*this, link_)),
      exploded_(std::make_unique<Exploded>(*this, link_)) {}

Layers::~Layers() { close(); }

void Layers::restore() {}

void Layers::open() { panel_->open(); }

void Layers::close() {
	exploded_->close();
	panel_->close();
}

bool Layers::isOpen() const noexcept { return panel_->isOpen(); }

std::optional<std::string> Layers::setHidden([[maybe_unused]] std::string_view key, [[maybe_unused]] bool hidden) {
	return std::string(notBuilt);
}

std::optional<std::string> Layers::setShown([[maybe_unused]] int proposal, [[maybe_unused]] bool shown) {
	return std::string(notBuilt);
}

std::optional<std::string> Layers::solo([[maybe_unused]] std::string_view key) { return std::string(notBuilt); }

void Layers::showAll() {}

bool Layers::fade(std::string_view key, float progress) { return link_.screen.fadeLayer(key, progress); }

void Layers::endFade() { link_.screen.endFade(); }

std::optional<std::string> Layers::keep() { return std::string(notBuilt); }

std::optional<std::string> Layers::accept([[maybe_unused]] int proposal) { return std::string(notBuilt); }

std::optional<std::string> Layers::reject([[maybe_unused]] int proposal) { return std::string(notBuilt); }

bool Layers::explode() {
	if(exploded_->isOpen()) {
		exploded_->close();
		return true;
	}
	return exploded_->open();
}

void Layers::select(std::string_view key) { panel_->select(key); }

const affresco::LayerView& Layers::view() const { return link_.screen.layerView(); }

LayersWindow& Layers::panel() const noexcept { return *panel_; }

Exploded& Layers::exploded() const noexcept { return *exploded_; }

} // namespace host
