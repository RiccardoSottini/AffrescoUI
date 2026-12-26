/// @file
/// format::Runtime's shapes (Runtime.hpp, "Shapes"): the screen's collections and their shapes, found on demand
/// (shapes/Collections.hpp) and never during an update.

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

namespace {

/// Tells whether a person sees a panel: shown, and drawn on the window, not into a snapshot's image.
/// @param panel The panel.
/// @return Whether they do.
bool isSeen(const Panel& panel) {
	if(!panel.isShown()) return false;
	for(const Panel* at = &panel; at; at = at->parent())
		if(at->isSnapshot()) return false;
	return true;
}

/// Tells whether a collection can be offered a lens where it is seen: through a lens already (the person's own view,
/// to change or leave), or holding two items or more, one of them seen.
/// @param found The collection.
/// @return Whether it can.
bool offered(const shapes::Found& found) {
	if(found.lens) return true;
	return found.collection.items.size() >= 2 &&
	       std::ranges::any_of(found.rows, [](const Panel* row) { return isSeen(*row); });
}

} // namespace

std::optional<Collection> Runtime::collectionAt(const Panel& panel) const {
	if(!isSeen(panel)) return std::nullopt; // what isn't on screen is no one's to point at
	std::vector<shapes::Found> found = shapes::findCollections(engine());
	const json& written = engine().lenses.written();
	std::erase_if(found, [&](const shapes::Found& one) {
		return !lensTarget(written, one.collection.address) || !offered(one);
	});
	const auto holds = [](const std::vector<const Panel*>& panels, const Panel* at) {
		return std::ranges::find(panels, at) != panels.end();
	};
	// From the panel up, the first collection one of whose items it is, or is in. The panel its items are built in
	// counts only for itself (the room between the rows): a part beside the rows, or around them, holds no list
	for(const Panel* at = &panel; at; at = at->parent()) {
		const auto item = std::ranges::find_if(found, [&](const shapes::Found& one) { return holds(one.rows, at); });
		if(item != found.end()) return std::move(item->collection);
		if(at != &panel) continue;
		const auto holder =
		    std::ranges::find_if(found, [&](const shapes::Found& one) { return holds(one.holders, at); });
		if(holder != found.end()) return std::move(holder->collection);
	}
	return std::nullopt;
}

std::optional<Shape> Runtime::shapeOf(std::string_view address) const {
	for(shapes::Found& found : shapes::findCollections(engine()))
		if(found.collection.address == address) return std::move(found.collection.shape);
	return std::nullopt;
}

Shapes& Runtime::shapes() noexcept { return engine().shapes; }

} // namespace affresco::format
