#pragma once

/// @file
/// Addresses on the local network: which ones a device server listens on and lets in, the one a code names, and the
/// address a device opens.

#include "devices/DeviceProtocol.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::net::device {

/// Whether an address is a private IPv4 one: 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16 (RFC 1918) or the link-local
/// 169.254.0.0/16. IPv6 is not used: a browser can't open a link-local IPv6 address, as it has no way to name the
/// interface.
/// @param address The address, in dotted decimal.
[[nodiscard]] bool isPrivateAddress(std::string_view address) noexcept;

/// Whether an address is on the IPv4 loopback, 127.0.0.0/8.
/// @param address The address, in dotted decimal.
[[nodiscard]] bool isLoopbackAddress(std::string_view address) noexcept;

/// An address of this machine.
struct LocalAddress {
	std::string interface;         ///< Its network interface, e.g. "en0".
	std::string address;           ///< The address, in dotted decimal.
	bool wireless = false;         ///< The system says the interface is Wi-Fi.
	bool virtualInterface = false; ///< The system says it isn't a network of its own (a tunnel, point to point).
};

/// This machine's IPv4 addresses on the interfaces that are up, the loopback left out.
/// @return Them, in the system's order; empty if it can't say.
[[nodiscard]] std::vector<LocalAddress> localAddresses();

/// The addresses a device server listens on, the one a phone most likely reaches first: the private ones of Wi-Fi and
/// en0, then of the other interfaces, then link-local ones. Those of virtual interfaces (VPNs, virtual machines,
/// containers) are left out, unless there are no others.
/// @param addresses This machine's addresses.
/// @return Them, best first.
[[nodiscard]] std::vector<std::string> servedAddresses(const std::vector<LocalAddress>& addresses);

/// An address and a port as a Host header has them: the port left out if it is 80.
/// @param address The address.
/// @param port The port.
[[nodiscard]] std::string authorityOf(std::string_view address, std::uint16_t port);

/// What a page's address says.
struct DeviceUrl {
	std::string address;          ///< The server's IPv4 address.
	std::uint16_t port = 0;       ///< Its port.
	std::optional<Secret> secret; ///< The code's secret, if the address has one.
};

/// Reads the address of a device page.
/// @param url "http://192.168.1.4:49200/device.html#...", or without the "#" and what follows it.
/// @return It, or nullopt if no DeviceServer makes such an address: another scheme, host, page or fragment.
[[nodiscard]] std::optional<DeviceUrl> parseDeviceUrl(std::string_view url);

} // namespace affresco::net::device
