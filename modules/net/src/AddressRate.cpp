/// @file
/// Token buckets by address.

#include "AddressRate.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#endif

namespace affresco::net {

namespace {

/// Addresses whose rate is tracked; past it, those back to a full burst are forgotten.
constexpr std::size_t maxTrackedAddresses = 4096;

} // namespace

AddressRate::AddressRate(double burst, double perSecond) noexcept
    : burst_(std::max(burst, 1.0)), perSecond_(perSecond) {}

double AddressRate::tokensAt(const Bucket& bucket, Clock::time_point now) const {
	const std::chrono::duration<double> elapsed = now - bucket.at;
	return std::min(burst_, bucket.tokens + elapsed.count() * perSecond_);
}

Admission AddressRate::admit(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	const auto now = Clock::now();
	if(buckets_.size() >= maxTrackedAddresses) forgetFull(now);
	Bucket& bucket = buckets_.try_emplace(address, Bucket{.tokens = burst_, .at = now, .refused = false}).first->second;
	bucket.tokens = tokensAt(bucket, now);
	bucket.at = now;
	if(bucket.tokens < 1) return std::exchange(bucket.refused, true) ? Admission::Dropped : Admission::Refused;
	bucket.tokens -= 1;
	bucket.refused = false;
	return Admission::Admitted;
}

bool AddressRate::allows(const std::string& address) {
	const std::scoped_lock lock(mutex_);
	const auto found = buckets_.find(address);
	return found == buckets_.end() || tokensAt(found->second, Clock::now()) >= 1;
}

void AddressRate::forgetFull(Clock::time_point now) {
	std::erase_if(buckets_, [&](const auto& entry) { return tokensAt(entry.second, now) >= burst_; });
	if(buckets_.size() >= maxTrackedAddresses) buckets_.clear();
}

std::string countedAddress(const std::string& address) {
	std::array<std::uint8_t, 16> bytes{};
	if(inet_pton(AF_INET6, address.c_str(), bytes.data()) != 1) return address;
	std::array<char, INET6_ADDRSTRLEN> text{};
	const bool mapped =
	    std::ranges::all_of(bytes.begin(), bytes.begin() + 10, [](std::uint8_t byte) { return byte == 0; }) &&
	    bytes[10] == 0xff && bytes[11] == 0xff;
	if(mapped) return inet_ntop(AF_INET, &bytes[12], text.data(), text.size()) ? text.data() : address;
	std::fill(bytes.begin() + 8, bytes.end(), std::uint8_t{0});
	if(!inet_ntop(AF_INET6, bytes.data(), text.data(), text.size())) return address;
	return std::string(text.data()) + "/64";
}

} // namespace affresco::net
