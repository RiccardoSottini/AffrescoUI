/// @file
/// format::Runtime's portals (Runtime.hpp, "Portals"): parts of the screen built live in other windows. Declared
/// ahead of the building: no portal opens yet, and with none open nothing here runs.

#include "Engine.hpp"

#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

std::optional<PortalId> Runtime::openPortal(const PortalSpec& spec, Window& window) {
	static_cast<void>(window);
	engine().portalError = "AffrescoUI screen: the portal of \"" + spec.address + "\": portals are not built yet";
	return std::nullopt;
}

std::string Runtime::portalError() const { return engine().portalError; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, which will close the engine's portal
void Runtime::closePortal(PortalId id) { static_cast<void>(id); }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a seam, which will list the engine's portals
std::vector<PortalInfo> Runtime::portals() const { return {}; }

} // namespace affresco::format
