/// @file
/// host::Exploded: the exploded view's window and its planes. Not built yet: the pictures are asked for, and no
/// window opens.

#include "Exploded.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace host {

Exploded::Exploded(Layers& layers, const Layers::Link& link) : layers_(layers), link_(link) {}

Exploded::~Exploded() { close(); }

bool Exploded::open() {
	std::vector<affresco::LayerPicture> pictures;
	if(std::optional<std::string> why = link_.screen.drawLayerPictures(layers_.view(), 1, pictures)) {
		error_ = std::move(*why);
		return false;
	}
	error_ = "the exploded view is not built yet";
	return false;
}

void Exploded::close() { opened_ = nullptr; }

bool Exploded::isOpen() const noexcept { return opened_ != nullptr; }

affresco::Screen* Exploded::opened() const noexcept { return opened_; }

void Exploded::pick(std::string_view key) { layers_.select(key); }

} // namespace host
