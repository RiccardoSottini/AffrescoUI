/// @file
/// format::Runtime's lenses (Runtime.hpp, "Lenses"): a person's own view of a collection, kept by the LensLayer.

#include "ViewEngine.hpp"

namespace affresco::format {

bool Runtime::setLens(std::string_view address, std::string_view lens, const json& mapping) {
	return engine().lenses.set(address, lens, mapping);
}

std::vector<LensChoice> Runtime::lenses() const { return engine().lenses.choices(); }

bool Runtime::keyUsed() const { return engine().events.keyUsed(); }

std::string Runtime::lensesJson() const { return engine().lenses.toJson(); }

std::size_t Runtime::restoreLenses(std::string_view text) { return engine().lenses.restore(text); }

void Runtime::setLensesDrawn(bool drawn) { engine().lenses.setDrawn(drawn); }

} // namespace affresco::format
