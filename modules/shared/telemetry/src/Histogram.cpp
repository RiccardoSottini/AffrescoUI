/// @file
/// Counting values in buckets, and reading a quantile back.

#include "affresco/telemetry/Histogram.hpp"

#include <algorithm>
#include <cmath>

namespace affresco::telemetry {

namespace {

constexpr double firstExponent = -6; ///< The first bound is 1/64.

/// Every bound, worked out once. @return Them, rising.
const std::array<double, Histogram::bounds>& allBounds() noexcept {
	static const std::array<double, Histogram::bounds> values = [] {
		std::array<double, Histogram::bounds> made{};
		for(std::size_t at = 0; at < made.size(); ++at)
			made[at] = std::exp2(firstExponent + static_cast<double>(at) / Histogram::boundsPerDoubling);
		return made;
	}();
	return values;
}

} // namespace

double Histogram::bound(std::size_t at) noexcept { return allBounds()[std::min(at, bounds - 1)]; }

std::size_t Histogram::bucketOf(double value) noexcept {
	const auto& all = allBounds();
	return static_cast<std::size_t>(std::ranges::lower_bound(all, value) - all.begin());
}

void Histogram::add(double value) noexcept {
	const double counted = value > 0 ? value : 0; // not a number counts as 0 too
	++counts_[bucketOf(counted)];
	++count_;
	addExtent(counted, counted, counted);
}

void Histogram::add(const Histogram& other) noexcept {
	if(other.count_ == 0) return;
	for(std::size_t at = 0; at < buckets; ++at) counts_[at] += other.counts_[at];
	count_ += other.count_;
	addExtent(other.sum_, other.least_, other.most_);
}

void Histogram::addBucket(std::size_t at, std::uint64_t many) noexcept {
	if(at >= buckets) return;
	counts_[at] += many;
	count_ += many;
}

Histogram Histogram::since(const Histogram& earlier) const noexcept {
	Histogram later;
	std::size_t first = buckets;
	std::size_t last = 0;
	for(std::size_t at = 0; at < buckets; ++at) {
		if(counts_[at] <= earlier.counts_[at]) continue;
		later.addBucket(at, counts_[at] - earlier.counts_[at]);
		first = std::min(first, at);
		last = at;
	}
	if(later.count_ == 0) return later;
	const double low = first == 0 ? 0 : bound(first - 1);
	const double high = last < bounds ? bound(last) : most_;
	later.addExtent(sum_ - earlier.sum_, std::max(least_, low), std::min(most_, high));
	return later;
}

void Histogram::addExtent(double sum, double least, double most) noexcept {
	sum_ += sum;
	least_ = std::min(least_, least);
	most_ = std::max(most_, most);
}

std::optional<double> Histogram::quantile(double share) const noexcept {
	if(count_ == 0) return std::nullopt;
	const double wanted = std::clamp(share, 0.0, 1.0) * static_cast<double>(count_);
	const double rank = std::max(1.0, std::ceil(wanted - 1e-9)); // the nearest rank: 0.99 of 100 values is the 99th
	double before = 0;
	for(std::size_t at = 0; at < buckets; ++at) {
		const auto held = static_cast<double>(counts_[at]);
		if(before + held < rank) {
			before += held;
			continue;
		}
		const double low = std::max(at == 0 ? 0 : bound(at - 1), least_);
		const double high = std::min(at < bounds ? bound(at) : most_, most_);
		return low + (std::max(high, low) - low) * ((rank - before) / held);
	}
	return most_;
}

} // namespace affresco::telemetry
