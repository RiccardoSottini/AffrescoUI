/// @file
/// format::Runtime's forms (Runtime.hpp, "Forms"): other roots of the same screen, kept by the FormLayer.

#include "ViewEngine.hpp"

namespace affresco::format {

std::vector<FormInfo> Runtime::forms() const { return engine().forms.forms(); }

std::string Runtime::form() const { return engine().forms.shown(); }

bool Runtime::setForm(std::string_view name) { return engine().forms.pin(name); }

std::string Runtime::pinnedForm() const { return engine().forms.pinned(); }

std::string Runtime::formBySize() const { return engine().forms.bySize(); }

bool Runtime::beginFormPicture(std::string_view name) { return engine().forms.beginPicture(name); }

void Runtime::endFormPicture() { engine().forms.endPicture(); }

} // namespace affresco::format
