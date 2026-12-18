/// @file
/// affresco::Screen's lenses (Screen.hpp, "Lenses"): the collections a lens can show, and which is shown through
/// which lens, kept by the runtime's lens layer, never in the document; and the parts sculpting moves and tucks.

#include "ScreenImpl.hpp"

#include <utility>

namespace affresco {

bool Screen::setLens(std::string_view address, std::string_view lens, const json& mapping) {
	return impl_->runtime.setLens(address, lens, mapping);
}

std::vector<format::LensChoice> Screen::lenses() const { return impl_->runtime.lenses(); }

bool Screen::keyUsed() const { return impl_->runtime.keyUsed(); }

std::string Screen::lensesJson() const { return impl_->runtime.lensesJson(); }

std::size_t Screen::restoreLenses(std::string_view text) { return impl_->runtime.restoreLenses(text); }

std::vector<format::Collection> Screen::collections() const { return impl_->runtime.collections(); }

Connection Screen::onLensesChanged(std::function<void()> listener) {
	return impl_->runtime.onLensesChanged.connect(std::move(listener));
}

std::optional<format::Collection> Screen::collectionAt(const Panel& panel) const {
	return impl_->runtime.collectionAt(panel);
}

Panel* Screen::partOf(Panel* panel) const { return impl_->runtime.partOf(panel); }

json Screen::describePart(const Panel& panel) const { return impl_->runtime.describePart(panel); }

} // namespace affresco
