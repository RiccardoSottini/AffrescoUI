/// @file
/// format::Runtime's shapes (Runtime.hpp, "Shapes"): the screen's collections and their shapes. The inference isn't
/// here yet, so no collection is found: every query answers empty.

#include "Engine.hpp"

namespace affresco::format {

std::vector<Collection> Runtime::collections() const { return {}; }

std::optional<Collection> Runtime::collectionAt(const Panel& /*panel*/) const { return std::nullopt; }

std::optional<Shape> Runtime::shapeOf(std::string_view /*address*/) const { return std::nullopt; }

Shapes& Runtime::shapes() noexcept { return engine().shapes; }

} // namespace affresco::format
