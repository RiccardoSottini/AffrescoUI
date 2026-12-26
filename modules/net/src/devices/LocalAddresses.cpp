/// @file
/// This machine's addresses, from the system: getifaddrs on POSIX, GetAdaptersAddresses on Windows.

#include "devices/DeviceAddress.hpp"

#include <array>
#include <memory>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <algorithm>
#include <cstddef>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace affresco::net::device {

namespace {

/// An IPv4 address as text.
/// @param address The address, of any family.
/// @return It, or empty for another family.
std::string ipv4Text(const sockaddr* address) {
	std::array<char, INET_ADDRSTRLEN> text{};
	if(!address || address->sa_family != AF_INET) return {};
	const auto* const v4 = reinterpret_cast<const sockaddr_in*>(address);
	return inet_ntop(AF_INET, &v4->sin_addr, text.data(), text.size()) ? text.data() : std::string{};
}

} // namespace

#ifdef _WIN32

namespace {

/// Adds an adapter's addresses.
/// @param adapter The adapter.
/// @param into Receives them.
void addAddresses(const IP_ADAPTER_ADDRESSES& adapter, std::vector<LocalAddress>& into) {
	const bool wireless = adapter.IfType == IF_TYPE_IEEE80211;
	const std::wstring description = adapter.Description ? adapter.Description : L"";
	const bool isVirtual = (!wireless && adapter.IfType != IF_TYPE_ETHERNET_CSMACD) ||
	                       description.contains(L"Virtual") || description.contains(L"VPN") ||
	                       description.contains(L"TAP-");
	for(const auto* at = adapter.FirstUnicastAddress; at; at = at->Next)
		if(std::string text = ipv4Text(at->Address.lpSockaddr); !text.empty())
			into.push_back({adapter.AdapterName ? adapter.AdapterName : "", std::move(text), wireless, isVirtual});
}

} // namespace

std::vector<LocalAddress> localAddresses() {
	constexpr ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	ULONG size = 16384; // what the system's documentation says to start with
	std::vector<LocalAddress> found;
	for(int attempt = 0; attempt < 3; ++attempt) { // the list may grow between two calls
		// The system writes structures into it, so it is made of the strictest alignment
		std::vector<std::max_align_t> buffer((size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
		auto* const adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
		const ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapters, &size);
		if(result == ERROR_BUFFER_OVERFLOW) continue;
		if(result != ERROR_SUCCESS) break;
		for(const auto* at = adapters; at; at = at->Next)
			if(at->OperStatus == IfOperStatusUp && at->IfType != IF_TYPE_SOFTWARE_LOOPBACK) addAddresses(*at, found);
		break;
	}
	return found;
}

#else

namespace {

/// Frees the system's list of addresses.
struct FreeAddresses {
	/// Frees it.
	/// @param list The list.
	void operator()(ifaddrs* list) const { freeifaddrs(list); }
};

} // namespace

std::vector<LocalAddress> localAddresses() {
	ifaddrs* first = nullptr;
	if(getifaddrs(&first) != 0) return {};
	const std::unique_ptr<ifaddrs, FreeAddresses> list(first);
	std::vector<LocalAddress> found;
	for(const ifaddrs* at = list.get(); at; at = at->ifa_next) {
		if((at->ifa_flags & IFF_UP) == 0 || (at->ifa_flags & IFF_RUNNING) == 0) continue;
		if((at->ifa_flags & IFF_LOOPBACK) != 0) continue;
		LocalAddress local;
		local.address = ipv4Text(at->ifa_addr);
		if(local.address.empty()) continue;
		local.interface = at->ifa_name;
		local.virtualInterface = (at->ifa_flags & IFF_POINTOPOINT) != 0;
		found.push_back(std::move(local));
	}
	return found;
}

#endif

} // namespace affresco::net::device
