/// @file
/// affresco::Screen's forms (Screen.hpp, "Forms"): which root of the screen is shown, kept by the runtime's form
/// layer, never in the document.

#include "ScreenImpl.hpp"

#include <utility>

namespace affresco {

std::vector<format::FormInfo> Screen::forms() const { return impl_->runtime.forms(); }

std::string Screen::form() const { return impl_->runtime.form(); }

std::string Screen::pinnedForm() const { return impl_->runtime.pinnedForm(); }

bool Screen::setForm(std::string_view name) { return impl_->runtime.setForm(name); }

Connection Screen::onFormChanged(std::function<void()> listener) {
	return impl_->runtime.onFormChanged.connect(std::move(listener));
}

} // namespace affresco
