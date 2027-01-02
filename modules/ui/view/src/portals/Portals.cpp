/// @file
/// format::Runtime's portals (Runtime.hpp, "Portals"): parts of the screen built live in other windows
/// (PortalRoots). With none open nothing here runs.

#include "ViewEngine.hpp"

#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

std::optional<PortalId> Runtime::openPortal(const PortalSpec& spec, Window& window) {
	return engine().portals.open(spec, window);
}

std::string Runtime::portalError() const { return engine().portalError; }

void Runtime::closePortal(PortalId id) { engine().portals.close(id); }

std::vector<PortalInfo> Runtime::portals() const { return engine().portals.list(); }

bool Runtime::showAlone(const PortalSpec& spec) { return engine().portals.showAlone(spec); }

void Runtime::showWhole() { engine().portals.showWhole(); }

std::optional<PortalSpec> Runtime::alone() const { return engine().portals.alone(); }

} // namespace affresco::format
