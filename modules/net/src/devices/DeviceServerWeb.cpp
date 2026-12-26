/// @file
/// DeviceServer (affresco/net/DeviceLink.hpp) in a browser: a page can't listen on a port, so there never is one.

#include "affresco/net/DeviceLink.hpp"

#include <stdexcept>

namespace affresco::net {

/// Nothing: there is no listener in a browser.
class DeviceServer::State {};

DeviceServer::DeviceServer(Executor& executor, Connected onConnected, DeviceServerOptions options) {
	static_cast<void>(executor);
	static_cast<void>(onConnected);
	static_cast<void>(options);
	throw std::runtime_error("a browser can't listen for devices");
}

DeviceServer::~DeviceServer() = default;

std::string DeviceServer::newCode() { return {}; }

void DeviceServer::endCode() {}

bool DeviceServer::codeLive() const { return false; }

void DeviceServer::forget(std::string_view id) { static_cast<void>(id); }

std::uint16_t DeviceServer::port() const noexcept { return 0; }

} // namespace affresco::net
