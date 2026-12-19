/// @file
/// affresco::Screen's wires (Screen.hpp, "Sculpt"): what a wire a person draws can do, and the wires there are, read
/// from the runtime (format::Runtime::wireAt(), wireLinks()) for the host's Toolbox to offer and draw.

#include "ScreenImpl.hpp"

namespace affresco {

std::optional<format::WireAt> Screen::wireAt(const Panel& from, const Panel& to) const {
	return impl_->runtime.wireAt(from, to);
}

std::vector<format::WireLink> Screen::wireLinks() const { return impl_->runtime.wireLinks(); }

} // namespace affresco
