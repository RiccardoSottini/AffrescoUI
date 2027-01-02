/// @file
/// Which addresses aren't the public internet's (PrivateAddress.hpp).

#include "affresco/net/PrivateAddress.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace affresco::net {

namespace {

/// A range of IPv4 addresses.
struct Range {
	std::uint32_t from; ///< Its first address.
	int bits;           ///< The bits its addresses share.
};

/// The ranges that aren't public (the IANA special-purpose registry).
constexpr auto privateRanges = std::to_array<Range>({
    {0x00000000, 8},  // this network
    {0x0a000000, 8},  // private
    {0x64400000, 10}, // shared by a provider
    {0x7f000000, 8},  // this computer
    {0xa9fe0000, 16}, // link-local, a cloud's metadata
    {0xac100000, 12}, // private
    {0xc0000000, 24}, // protocols
    {0xc0000200, 24}, // examples
    {0xc0a80000, 16}, // private
    {0xc6120000, 15}, // measurements
    {0xc6336400, 24}, // examples
    {0xcb007100, 24}, // examples
    {0xe0000000, 3},  // multicast and reserved
});

/// Whether an IPv4 address is private. @param bytes Its bytes. @return true if so.
bool isPrivateV4(std::span<const std::uint8_t> bytes) noexcept {
	std::uint32_t address = 0;
	for(const std::uint8_t byte : bytes) address = (address << 8U) | byte;
	return std::ranges::any_of(privateRanges, [address](const Range& range) {
		return ((address ^ range.from) >> (32U - static_cast<unsigned>(range.bits))) == 0;
	});
}

/// Whether the first bytes of an address are some. @param bytes It. @param start They. @return true if so.
template <std::size_t size>
bool startsWith(std::span<const std::uint8_t> bytes, const std::array<std::uint8_t, size>& start) noexcept {
	return std::ranges::equal(bytes.first(size), start);
}

/// Whether a label of a host is a number, as the oldest ways of writing an address have it: `127`, `0x7f`.
/// @param label It. @return true if so.
bool isNumber(std::string_view label) {
	if(label.starts_with("0x")) return true;
	return !label.empty() && std::ranges::all_of(label, [](unsigned char c) { return std::isdigit(c) != 0; });
}

} // namespace

bool isPrivateAddress(std::span<const std::uint8_t> bytes) noexcept {
	if(bytes.size() == 4) return isPrivateV4(bytes);
	if(bytes.size() != 16) return true;
	static constexpr std::array<std::uint8_t, 12> mapped = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
	static constexpr std::array<std::uint8_t, 12> translated = {0, 0x64, 0xff, 0x9b, 0, 0, 0, 0, 0, 0, 0, 0};
	if(startsWith(bytes, mapped) || startsWith(bytes, translated)) return isPrivateV4(bytes.last(4));
	static constexpr std::array<std::uint8_t, 2> tunnelled = {0x20, 0x02}; // 6to4
	if(startsWith(bytes, tunnelled)) return isPrivateV4(bytes.subspan(2, 4));
	return (bytes[0] & 0xe0U) != 0x20U; // only 2000::/3 is the internet's
}

bool isPrivateHost(std::string_view host) {
	const std::string text(host);
	if(host.contains(':')) {
		std::array<std::uint8_t, 16> bytes{};
		return inet_pton(AF_INET6, text.c_str(), bytes.data()) != 1 || isPrivateAddress(bytes);
	}
	const std::size_t dot = host.rfind('.');
	const std::string_view last = dot == std::string_view::npos ? host : host.substr(dot + 1);
	if(isNumber(last)) {
		std::array<std::uint8_t, 4> bytes{};
		return inet_pton(AF_INET, text.c_str(), bytes.data()) != 1 || isPrivateAddress(bytes);
	}
	static constexpr auto local =
	    std::to_array<std::string_view>({"local", "localhost", "internal", "lan", "home", "intranet", "arpa", ""});
	return dot == std::string_view::npos || std::ranges::contains(local, last);
}

} // namespace affresco::net
