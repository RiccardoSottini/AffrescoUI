#pragma once

/// @file
/// Addresses that aren't the public internet's: this computer, its own network, a cloud's metadata. A server that calls
/// other systems refuses them unless whoever runs it allowed the host (ClientOptions::privateHosts).

#include <cstdint>
#include <span>
#include <string_view>

namespace affresco::net {

/// Whether an address is private: the loopback, a local network's (RFC 1918, RFC 6598, unique local), link-local (a
/// cloud's metadata), unspecified, multicast or reserved. An IPv6 address that carries an IPv4 one is judged by it.
/// @param bytes Its 4 or 16 bytes, in network order. @return true if it is, or if it is no address.
[[nodiscard]] bool isPrivateAddress(std::span<const std::uint8_t> bytes) noexcept;

/// Whether a host is private by its name alone: a private address, however it is written (`127.1`, `0x7f000001`), or a
/// name only a local network knows (`localhost`, `printer.local`, `printer`). A public name may still lead to a private
/// address, which only a connection finds out.
/// @param host The host, in lower case, an IPv6 address without its brackets. @return true if so.
[[nodiscard]] bool isPrivateHost(std::string_view host);

} // namespace affresco::net
