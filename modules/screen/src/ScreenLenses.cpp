/// @file
/// affresco::Screen's lenses (Screen.hpp, "Lenses"): which collection is shown through which lens. No lens is known
/// yet: every choice is refused, and none is listed.

#include "ScreenImpl.hpp"

#include <utility>

namespace affresco {

bool Screen::setLens(std::string_view /*address*/, std::string_view /*lens*/, const json& /*mapping*/) { return false; }

std::vector<format::LensChoice> Screen::lenses() const { return {}; }

Connection Screen::onLensesChanged(std::function<void()> listener) {
	return impl_->lensesChanged.connect(std::move(listener));
}

} // namespace affresco
