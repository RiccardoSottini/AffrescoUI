/// @file
/// affresco::Screen's drawings and kept picks (Screen.hpp, "Drawings and kept picks"): the engine's records a host
/// asks for, kept by the runtime.

#include "ScreenImpl.hpp"

#include <optional>
#include <string>

namespace affresco {

std::optional<std::string> Screen::keepPick(const Panel& panel) { return impl_->runtime.keepPick(panel); }

std::optional<json> Screen::sketchFor(int proposal) const { return impl_->runtime.sketchFor(proposal); }

} // namespace affresco
