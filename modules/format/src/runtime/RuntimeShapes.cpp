/// @file
/// format::Runtime's shapes (Runtime.hpp, "Shapes"): the screen's collections and their shapes, found on demand
/// (shapes/Collections.hpp) and never during an update, and the catalogue of what wires can do (Wires.hpp).

#include "Collections.hpp"
#include "Engine.hpp"
#include "LensNodes.hpp"

#include "affresco/render/Panel.hpp"

#include <algorithm>

namespace affresco::format {

std::vector<Collection> Runtime::collections() const {
	std::vector<Collection> collections;
	for(shapes::Found& found : shapes::findCollections(engine())) collections.push_back(std::move(found.collection));
	return collections;
}

std::optional<Collection> Runtime::collectionAt(const Panel& panel) const {
	std::vector<shapes::Found> found = shapes::findCollections(engine());
	const json& written = engine().lenses.written();
	std::erase_if(found, [&](const shapes::Found& one) { return !lensTarget(written, one.collection.address); });
	for(const Panel* at = &panel; at; at = at->parent()) {
		const auto holding = std::ranges::find_if(
		    found, [&](const shapes::Found& one) { return std::ranges::find(one.holders, at) != one.holders.end(); });
		if(holding != found.end()) return std::move(holding->collection);
	}
	return std::nullopt;
}

std::optional<Shape> Runtime::shapeOf(std::string_view address) const {
	for(shapes::Found& found : shapes::findCollections(engine()))
		if(found.collection.address == address) return std::move(found.collection.shape);
	return std::nullopt;
}

Shapes& Runtime::shapes() noexcept { return engine().shapes; }

Wires& Runtime::wires() noexcept { return engine().wires; }

} // namespace affresco::format
