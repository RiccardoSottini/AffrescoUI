/// @file
/// Counting calls in slots of time.

#include "Meter.hpp"

#include <algorithm>

namespace affresco::telemetry {

namespace {

constexpr std::int64_t minute = 60'000'000'000; ///< A minute, in nanoseconds.

/// Adds an extent to a slot's. @param into The slot. @param empty Whether it holds nothing yet. @param sum The sum.
/// @param least The least. @param most The greatest. @tparam Slot The slot's type.
template <typename Slot> void widen(Slot& into, bool empty, float sum, float least, float most) {
	into.sum += sum;
	into.least = empty ? least : std::min(into.least, least);
	into.most = empty ? most : std::max(into.most, most);
}

} // namespace

Stretches::Stretches()
    : tiers_{Tier{minute, std::vector<Slot>(61)}, Tier{60 * minute, std::vector<Slot>(49)},
	         Tier{24 * (60 * minute), std::vector<Slot>(32)}} {}

Stretches::Slot* Stretches::slotAt(Tier& tier, std::int64_t place) {
	if(place < 0) return nullptr;
	Slot& slot = tier.slots[static_cast<std::size_t>(place) % tier.slots.size()];
	if(slot.place > place) return nullptr; // the clock went back further than the ring reaches
	if(slot.place < place) {
		slot.place = place;
		slot.ended = {};
		slot.sum = slot.least = slot.most = 0;
		std::ranges::fill(slot.buckets, 0u);
	}
	return &slot;
}

void Stretches::add(std::int64_t unixNanos, Outcome outcome, double milliseconds) {
	Tally one;
	one.count(outcome);
	const auto took = static_cast<float>(milliseconds);
	for(Tier& tier : tiers_) {
		Slot* const slot = slotAt(tier, unixNanos / tier.width);
		if(!slot) continue;
		const bool empty = slot->ended == std::array<std::uint32_t, 3>{};
		slot->ended[0] += static_cast<std::uint32_t>(one.done);
		slot->ended[1] += static_cast<std::uint32_t>(one.refused);
		slot->ended[2] += static_cast<std::uint32_t>(one.failed);
		widen(*slot, empty, took, took, took);
		slot->buckets.resize(Histogram::buckets);
		++slot->buckets[Histogram::bucketOf(milliseconds)];
	}
}

void Stretches::add(const Stretches& other) {
	for(std::size_t t = 0; t < tiers_.size(); ++t)
		for(const Slot& from : other.tiers_[t].slots) {
			Slot* const slot = slotAt(tiers_[t], from.place);
			if(!slot || from.buckets.empty()) continue;
			widen(*slot, slot->ended == std::array<std::uint32_t, 3>{}, from.sum, from.least, from.most);
			for(std::size_t i = 0; i < slot->ended.size(); ++i) slot->ended[i] += from.ended[i];
			slot->buckets.resize(Histogram::buckets);
			for(std::size_t i = 0; i < Histogram::buckets; ++i) slot->buckets[i] += from.buckets[i];
		}
}

void Stretches::read(std::int64_t unixNanos, std::int64_t over, Tally& into) const {
	std::size_t t = 0;
	while(t + 1 < tiers_.size() && over > tiers_[t].width * static_cast<std::int64_t>(tiers_[t].slots.size() - 1)) ++t;
	const Tier& tier = tiers_[t];
	const std::int64_t last = unixNanos / tier.width;
	const std::int64_t first = std::max<std::int64_t>(0, unixNanos - over) / tier.width;
	for(const Slot& slot : tier.slots) {
		if(slot.place < first || slot.place > last || slot.buckets.empty()) continue;
		into.done += slot.ended[0];
		into.refused += slot.ended[1];
		into.failed += slot.ended[2];
		for(std::size_t i = 0; i < Histogram::buckets; ++i) into.durations.addBucket(i, slot.buckets[i]);
		into.durations.addExtent(double{slot.sum}, double{slot.least}, double{slot.most});
	}
}

} // namespace affresco::telemetry
