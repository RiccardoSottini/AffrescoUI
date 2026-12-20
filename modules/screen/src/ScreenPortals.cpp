/// @file
/// affresco::Screen's portals (Screen.hpp, "Portals"): parts of the screen built live in other windows, kept by the
/// runtime, never in the document.

#include "ScreenImpl.hpp"

#include <utility>

namespace affresco {

std::optional<format::PortalId> Screen::openPortal(const format::PortalSpec& spec, Window& window) {
	return impl_->runtime.openPortal(spec, window);
}

std::string Screen::portalError() const { return impl_->runtime.portalError(); }

void Screen::closePortal(format::PortalId id) { impl_->runtime.closePortal(id); }

std::vector<format::PortalInfo> Screen::portals() const { return impl_->runtime.portals(); }

std::optional<format::PortalPart> Screen::portalPartAt(Panel* panel) const {
	return impl_->runtime.portalPartAt(panel);
}

Connection Screen::onPortalRequested(std::function<void(const format::PortalSpec&)> listener) {
	return impl_->runtime.onPortalRequested.connect(std::move(listener));
}

Connection Screen::onPortalCloseRequested(std::function<void(const format::PortalSpec&)> listener) {
	return impl_->runtime.onPortalCloseRequested.connect(std::move(listener));
}

} // namespace affresco
