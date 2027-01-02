/// @file
/// Which addresses a device server uses, and reading the address of a device page.

#include "devices/DeviceAddress.hpp"

#include "affresco/net/Url.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::net::device {

namespace {

/// Reads an IPv4 address strictly: four numbers from 0 to 255 without leading zeros.
/// @param text The text.
/// @return Its bytes, or nullopt.
std::optional<std::array<std::uint8_t, 4>> parseIpv4(std::string_view text) noexcept {
	std::array<std::uint8_t, 4> bytes{};
	for(std::size_t i = 0; i < bytes.size(); ++i) {
		std::string_view digits = text;
		if(i < 3) digits.remove_suffix(text.size() - std::min(text.find('.'), text.size()));
		if(digits.empty() || digits.size() > 3 || (digits.size() > 1 && digits.front() == '0')) return std::nullopt;
		unsigned value = 0;
		for(const char c : digits) {
			if(c < '0' || c > '9') return std::nullopt;
			value = value * 10 + static_cast<unsigned>(c - '0');
		}
		if(value > 255) return std::nullopt;
		bytes[i] = static_cast<std::uint8_t>(value);
		if(i == 3) return bytes;
		if(text.size() == digits.size()) return std::nullopt; // no dot
		text.remove_prefix(digits.size() + 1);
	}
	return std::nullopt;
}

/// Whether an interface's name is one that virtual machines, containers, VPNs or the system's own links use.
/// @param name The name.
bool hasVirtualName(std::string_view name) noexcept {
	static constexpr std::array<std::string_view, 24> prefixes{
	    "utun",    "tun",       "tap", "ppp",  "ipsec", "bridge",    "vmnet", "vmenet",
	    "vboxnet", "docker",    "br-", "veth", "virbr", "vEthernet", "awdl",  "llw",
	    "wg",      "tailscale", "zt",  "gif",  "stf",   "feth",      "lxc",   "podman"};
	return std::ranges::any_of(prefixes, [name](std::string_view prefix) { return name.starts_with(prefix); });
}

/// How likely a phone reaches an address: 0 is best.
/// @param local The address, a private one.
int rankOf(const LocalAddress& local) noexcept {
	if(local.address.starts_with("169.254.")) return 2;
	return local.wireless || local.interface == "en0" || local.interface.starts_with("wl") ? 0 : 1;
}

} // namespace

bool isPrivateAddress(std::string_view address) noexcept {
	const auto bytes = parseIpv4(address);
	if(!bytes) return false;
	const auto [first, second, third, fourth] = *bytes;
	static_cast<void>(third);
	static_cast<void>(fourth);
	return first == 10 || (first == 172 && second >= 16 && second < 32) || (first == 192 && second == 168) ||
	       (first == 169 && second == 254);
}

bool isLoopbackAddress(std::string_view address) noexcept {
	const auto bytes = parseIpv4(address);
	return bytes && bytes->front() == 127;
}

std::vector<std::string> servedAddresses(const std::vector<LocalAddress>& addresses) {
	std::vector<LocalAddress> usable;
	std::ranges::copy_if(addresses, std::back_inserter(usable),
	                     [](const LocalAddress& local) { return isPrivateAddress(local.address); });
	const auto isVirtual = [](const LocalAddress& local) {
		return local.virtualInterface || hasVirtualName(local.interface);
	};
	if(!std::ranges::all_of(usable, isVirtual)) std::erase_if(usable, isVirtual);
	std::ranges::stable_sort(usable, {}, rankOf);
	std::vector<std::string> served;
	for(LocalAddress& local : usable)
		if(!std::ranges::contains(served, local.address)) served.push_back(std::move(local.address));
	return served;
}

std::string authorityOf(std::string_view address, std::uint16_t port) {
	std::string authority(address);
	if(port != 80) authority += ":" + std::to_string(port);
	return authority;
}

std::optional<DeviceUrl> parseDeviceUrl(std::string_view url) {
	const auto hash = url.find('#');
	const auto parsed = parseUrl(url.substr(0, hash));
	if(!parsed || parsed->scheme != "http" || parsed->target != pagePath) return std::nullopt;
	if(!isPrivateAddress(parsed->host) && !isLoopbackAddress(parsed->host)) return std::nullopt;
	DeviceUrl result{.address = parsed->host, .port = parsed->port, .secret = std::nullopt};
	if(hash == std::string_view::npos || hash + 1 == url.size()) return result;
	result.secret = Secret::parse(url.substr(hash + 1));
	if(!result.secret) return std::nullopt;
	return result;
}

} // namespace affresco::net::device
