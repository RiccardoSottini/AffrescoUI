#pragma once

/// @file
/// How often one address may connect: a token bucket each, for the servers of this module.

#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <unordered_map>

namespace affresco::net {

/// What AddressRate decides.
enum class Admission {
	Admitted, ///< It may go on.
	Refused,  ///< Over the rate: tell it so.
	Dropped,  ///< Over the rate again, already told so: close it at once.
};

/// Token buckets by address, each full at first and refilled at a steady rate. Thread-safe. Only the first attempt over
/// the rate is Refused; the next ones are Dropped until the address may go on again, so a flood from one address
/// doesn't cost an answer and a log line each.
class AddressRate {
public:
	/// Sets the rate.
	/// @param burst A full bucket: attempts at once (at least 1).
	/// @param perSecond How many come back each second.
	AddressRate(double burst, double perSecond) noexcept;

	/// Takes one attempt from an address's bucket.
	/// @param address The address.
	/// @return What to do with it.
	[[nodiscard]] Admission admit(const std::string& address);
	/// Whether an address has an attempt left, without taking it.
	/// @param address The address.
	[[nodiscard]] bool allows(const std::string& address);

private:
	using Clock = std::chrono::steady_clock; ///< The buckets' time.

	/// One address's bucket.
	struct Bucket {
		double tokens = 0;      ///< Attempts left.
		Clock::time_point at{}; ///< When tokens was last brought up to date.
		bool refused = false;   ///< It was refused since it was last admitted.
	};

	/// A bucket's tokens now.
	/// @param bucket The bucket.
	/// @param now The time.
	[[nodiscard]] double tokensAt(const Bucket& bucket, Clock::time_point now) const;
	/// Forgets the addresses whose bucket is full again (or all, if none is), so the map stays bounded.
	/// @param now The time.
	void forgetFull(Clock::time_point now);

	double burst_;                                    ///< See the constructor.
	double perSecond_;                                ///< See the constructor.
	std::mutex mutex_;                                ///< Guards buckets_.
	std::unordered_map<std::string, Bucket> buckets_; ///< By address.
};

/// The address to count by: an IPv4 address itself, also one written as IPv6 ("::ffff:192.168.1.4"), and an IPv6
/// address's /64, as one machine picks any address it likes within its own.
/// @param address The address, without a port.
/// @return It.
[[nodiscard]] std::string countedAddress(const std::string& address);

} // namespace affresco::net
