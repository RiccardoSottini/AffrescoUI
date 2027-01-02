#pragma once

/// @file
/// telemetry::Histogram: how values are spread, in buckets of a fixed width, for quantiles.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace affresco::telemetry {

/// Values counted in buckets, four to each doubling, from 1/64 to 92,682 (milliseconds, or bytes).
///
/// A bucket holds the values over the bound before it, up to its own. Two histograms are added bucket by bucket.
class Histogram {
public:
	static constexpr std::size_t bounds = 91;           ///< How many bounds there are.
	static constexpr std::size_t buckets = bounds + 1;  ///< The last holds what is over every bound.
	static constexpr std::size_t boundsPerDoubling = 4; ///< Every fourth bound is a power of two.

	/// A bucket's upper bound. @param at The bucket, below `bounds`. @return The bound.
	[[nodiscard]] static double bound(std::size_t at) noexcept;
	/// The bucket a value is in. @param value The value. @return Its place, below `buckets`.
	[[nodiscard]] static std::size_t bucketOf(double value) noexcept;

	/// Counts a value. @param value The value; less than 0 counts as 0.
	void add(double value) noexcept;
	/// Adds another histogram's values. @param other The other one.
	void add(const Histogram& other) noexcept;
	/// What was counted after an earlier copy of this histogram was taken.
	/// @param earlier The copy.
	/// @return The difference; its least and greatest values are known to a bucket.
	[[nodiscard]] Histogram since(const Histogram& earlier) const noexcept;
	/// Adds what was read back from a record.
	/// @param at A bucket; one that doesn't exist is left out.
	/// @param many How many values it had.
	void addBucket(std::size_t at, std::uint64_t many) noexcept;
	/// Adds the extent of what was read back from a record. @param sum The values' sum. @param least The least.
	/// @param most The greatest.
	void addExtent(double sum, double least, double most) noexcept;

	/// The value that a share of the values don't exceed.
	///
	/// Within a fifth of the true value for few or many values, and exact when they are all equal.
	/// @param share From 0 to 1: 0.99 for p99.
	/// @return The value; std::nullopt when nothing was counted.
	[[nodiscard]] std::optional<double> quantile(double share) const noexcept;

	/// How many values were counted. @return The number.
	[[nodiscard]] std::uint64_t count() const noexcept { return count_; }
	/// The values' sum. @return It.
	[[nodiscard]] double sum() const noexcept { return sum_; }
	/// The least value. @return It; 0 when nothing was counted.
	[[nodiscard]] double least() const noexcept { return count_ ? least_ : 0; }
	/// The greatest value. @return It; 0 when nothing was counted.
	[[nodiscard]] double most() const noexcept { return count_ ? most_ : 0; }
	/// How many values each bucket holds. @return The numbers.
	[[nodiscard]] const std::array<std::uint64_t, buckets>& counts() const noexcept { return counts_; }

private:
	std::array<std::uint64_t, buckets> counts_{}; ///< See counts().
	std::uint64_t count_ = 0;                     ///< See count().
	double sum_ = 0;                              ///< See sum().
	double least_ = 1e300;                        ///< See least().
	double most_ = 0;                             ///< See most().
};

} // namespace affresco::telemetry
