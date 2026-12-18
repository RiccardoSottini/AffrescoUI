/// @file
/// affresco::Screen's lenses (Screen.hpp, "Lenses"): the collections a lens can show, and which is shown through
/// which lens. No lens is known yet: every choice is refused, and none is listed.

#include "ScreenImpl.hpp"

#include <utility>

namespace affresco {

bool Screen::setLens(std::string_view /*address*/, std::string_view /*lens*/, const json& /*mapping*/) { return false; }

std::vector<format::LensChoice> Screen::lenses() const { return impl_->lensesChosen; }

std::vector<format::Collection> Screen::collections() const { return impl_->runtime.collections(); }

Connection Screen::onLensesChanged(std::function<void()> listener) {
	return impl_->lensesChanged.connect(std::move(listener));
}

std::optional<format::Collection> Screen::collectionAt(const Panel& panel) const {
	return impl_->runtime.collectionAt(panel);
}

} // namespace affresco
