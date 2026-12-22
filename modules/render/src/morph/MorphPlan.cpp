/// @file
/// Morph's plan: after the layout that follows a capture, the panels before and after are matched by key, each
/// part is given what it does (moves, flies, enters, exits, fades its text, blends its look), and the morph starts.

#include "morph/MorphState.hpp"

#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace affresco {

namespace {

using detail::MorphEntry;
using detail::MorphKind;
using detail::MorphLook;
using detail::MorphRecord;
using detail::noIndex;

/// Two lengths closer than this are the same: layout rounding never moves a part by itself.
constexpr float sameDistance = 0.01f;

/// Whether two lengths are the same, within sameDistance.
/// @param a One.
/// @param b The other.
/// @return true if they are.
[[nodiscard]] bool same(float a, float b) noexcept { return std::fabs(a - b) < sameDistance; }

/// Whether two rectangles have the same size.
/// @param a One.
/// @param b The other.
/// @return true if they do.
[[nodiscard]] bool sameSize(const Rect& a, const Rect& b) noexcept {
	return same(a.width(), b.width()) && same(a.height(), b.height());
}

/// Whether two rectangles are the same.
/// @param a One.
/// @param b The other.
/// @return true if they are.
[[nodiscard]] bool sameRect(const Rect& a, const Rect& b) noexcept {
	return same(a.left, b.left) && same(a.top, b.top) && sameSize(a, b);
}

/// Whether a part's look changed.
/// @param old Its record before.
/// @param record Its record after.
/// @return true if a colour, its radius, its border width or its opacity changed.
[[nodiscard]] bool lookChanged(const MorphRecord& old, const MorphRecord& record) noexcept {
	const MorphLook& a = old.look;
	const MorphLook& b = record.look;
	const bool radius = a.evenRadius && b.evenRadius && !same(a.radius, b.radius);
	const bool text = old.text != 0 && record.text != 0 && a.foreground != b.foreground;
	return a.background != b.background || a.border != b.border || !same(a.borderWidth, b.borderWidth) || radius ||
	       text || !same(old.alpha, record.alpha);
}

/// Whether a part keeps its place inside the part that carries it: then it rides with it, and has no tween of its
/// own.
/// @param old Its record before.
/// @param record Its record after.
/// @param carrierOld The carrier's record before.
/// @param carrierNow The carrier's record after.
/// @return true if it keeps its offset from the carrier's corner and its size.
[[nodiscard]] bool rides(const MorphRecord& old, const MorphRecord& record, const MorphRecord& carrierOld,
                         const MorphRecord& carrierNow) noexcept {
	return same(old.drawn.left - carrierOld.drawn.left, record.drawn.left - carrierNow.drawn.left) &&
	       same(old.drawn.top - carrierOld.drawn.top, record.drawn.top - carrierNow.drawn.top) &&
	       sameSize(old.drawn, record.drawn);
}

} // namespace

bool Morph::Impl::allows(MorphPolicy policy) const noexcept {
	if(policy == MorphPolicy::Off) return false;
	switch(cause) {
	case MorphCause::Revision:
	case MorphCause::Appearance:
		return policy != MorphPolicy::Inherit;
	case MorphCause::State:
	case MorphCause::Navigation:
		return policy == MorphPolicy::All;
	case MorphCause::Scrub:
	case MorphCause::Lens: // a person asked for this change, and sees it happen
	case MorphCause::Form: // the app becomes another form of itself: its parts, matched by id, fly into it
	case MorphCause::Drop: // a part with momentum lands where the person dropped it
		return true;
	}
	return false;
}

bool Morph::Impl::resized() const noexcept {
	return window.contentScale() != capturedScale || window.width() != capturedWidth ||
	       window.height() != capturedHeight;
}

namespace {

/// The records of one side left unmatched with an item key, by that key: (item key, record), sorted. A record whose
/// key is on two parts (MorphRecord::duplicate) is among them: the rows of a list often share one key.
/// @param side The side.
/// @return They.
std::vector<std::pair<std::uint64_t, std::uint32_t>> unmatchedItems(const detail::MorphSide& side) {
	std::vector<std::pair<std::uint64_t, std::uint32_t>> items;
	for(std::uint32_t i = 0; i < side.records.size(); ++i) {
		const MorphRecord& record = side.records[i];
		if(record.itemKey != 0 && record.match == noIndex) items.emplace_back(record.itemKey, i);
	}
	std::ranges::sort(items);
	return items;
}

/// Tells whether an item key is on one record only of a side's list (unmatchedItems()).
/// @param items The list.
/// @param at A position in it.
/// @return true when its neighbours have other keys.
bool single(const std::vector<std::pair<std::uint64_t, std::uint32_t>>& items, std::size_t at) noexcept {
	const std::uint64_t key = items[at].first;
	return (at == 0 || items[at - 1U].first != key) && (at + 1U == items.size() || items[at + 1U].first != key);
}

/// For a lens's change, matches the records the keys left unmatched by their item key. A lens draws the same items
/// as other parts: an item as the app draws it and as the lens does share the item key the runtime gave both
/// (Panel::setItemKey()), so each item flies to its new place. As with keys, an item key on two parts of either side
/// is never matched; a pair it matches is one part, whatever its key.
/// @param before The side before.
/// @param after The side after.
void matchItems(detail::MorphSide& before, detail::MorphSide& after) {
	const auto old = unmatchedItems(before);
	const auto now = unmatchedItems(after);
	for(std::size_t i = 0, j = 0; i < old.size() && j < now.size();) {
		if(old[i].first < now[j].first) ++i;
		else if(now[j].first < old[i].first) ++j;
		else {
			if(single(old, i) && single(now, j)) {
				MorphRecord& was = before.records[old[i].second];
				MorphRecord& is = after.records[now[j].second];
				was.match = now[j].second;
				is.match = old[i].second;
				was.absent = was.duplicate = false;
				is.absent = is.duplicate = false;
			}
			const std::uint64_t key = old[i].first;
			while(i < old.size() && old[i].first == key) ++i;
			while(j < now.size() && now[j].first == key) ++j;
		}
	}
}

} // namespace

void Morph::Impl::afterLayout() {
	if(!pending) return;
	pending = false;
	finish(); // an interrupted morph gives way: the before picture shows it as it was drawn
	if(!enabled || resized() || previous.records.empty()) return skip(); // the first build has nothing before
	recordSide(current, false, focusedInput(), carriedPart());
	match();
	const bool rootReplaced = current.records.empty() || current.records.front().key != previous.records.front().key;
	if(cause == MorphCause::Appearance || rootReplaced) { // one cross-fade of the whole window (D6, D12)
		if(!allows(previous.records.front().policy)) return skip();
		planCrossFade();
		return start();
	}
	const std::uint64_t participants = classify();
	if(participants == 0) return skip();
	if(participants > detail::mostParticipants) {
		planCrossFade();
	} else {
		buildEntries();
		statistics.participants += participants;
	}
	start();
}

void Morph::Impl::match() {
	for(std::uint32_t i = 0; i < current.records.size(); ++i) {
		MorphRecord& record = current.records[i];
		const auto found = previous.find(record.key);
		record.absent = found.empty();
		if(found.size() != 1 || record.duplicate) continue; // a duplicate on either side is never matched
		record.match = found.front().second;
		previous.records[record.match].match = i;
	}
	for(MorphRecord& old : previous.records) old.absent = current.find(old.key).empty();
	if(cause == MorphCause::Lens) matchItems(previous, current);
}

std::uint64_t Morph::Impl::classify() {
	std::uint64_t participants = 0;
	for(MorphRecord& record : current.records) {
		if(record.parent != noIndex) { // the nearest ancestor that moves: a part that keeps its place in it rides
			const MorphRecord& parent = current.records[record.parent];
			const bool moves = (parent.kinds & (MorphKind::moves | MorphKind::entersInside)) != 0;
			record.moving = moves ? record.parent : parent.moving;
		}
		if(record.duplicate) continue;
		if(record.match != noIndex) classifyKept(record, previous.records[record.match]);
		else if(record.absent) classifyNew(record);
		if((record.kinds & MorphKind::participating) != 0) ++participants;
	}
	return participants + classifyGone();
}

void Morph::Impl::classifyKept(MorphRecord& record, const MorphRecord& old) {
	if(!allows(old.policy) && !old.inFlight) return; // the policy captured decides; a part in flight finishes
	if(old.parentKey != record.parentKey) {
		record.kinds |= MorphKind::moves | MorphKind::flies;
	} else if(record.moving != noIndex) {
		const MorphRecord& carrier = current.records[record.moving];
		const bool kept = carrier.match != noIndex && rides(old, record, previous.records[carrier.match], carrier);
		if(!kept) record.kinds |= MorphKind::moves;
	} else if(!sameRect(old.drawn, record.drawn)) {
		record.kinds |= MorphKind::moves;
	}
	if(old.text != record.text) record.kinds |= MorphKind::fadesText;
	if(old.backdrop != record.backdrop) record.kinds |= MorphKind::fadesBackdrop; // drawn another way: cross-fades
	if(lookChanged(old, record)) record.kinds |= MorphKind::blendsLook;
}

void Morph::Impl::classifyNew(MorphRecord& record) {
	if(record.key == skippedKey || record.key == carriedKey) return; // the focused input or the carried part (key ≠ 0)
	const MorphRecord* parent = record.parent == noIndex ? nullptr : &current.records[record.parent];
	if(parent && parent->match == noIndex) { // inside a new part: it grows with it
		if((parent->kinds & MorphKind::enters) != 0) record.kinds |= MorphKind::entersInside;
		return;
	}
	// A new part has no policy captured: its parent's is, which it inherits unless it says its own
	const MorphPolicy policy = parent ? previous.records[parent->match].policy : record.policy;
	if(allows(policy)) record.kinds |= growArea ? MorphKind::moves : MorphKind::enters; // growFrom(): from its area
}

std::uint64_t Morph::Impl::classifyGone() {
	std::uint64_t gone = 0;
	for(MorphRecord& old : previous.records) {
		if(!old.absent || old.duplicate) continue;
		if(old.parent != noIndex && previous.records[old.parent].absent) continue; // only the topmost dissolves
		if(!allows(old.policy) && !old.inFlight) continue;
		old.kinds |= MorphKind::exits;
		++gone;
	}
	return gone;
}

void Morph::Impl::buildEntries() {
	const auto planned = std::ranges::count_if(current.records, [](const MorphRecord& record) {
		return (record.kinds & (MorphKind::participating | MorphKind::entersInside)) != 0;
	});
	entries.reserve(static_cast<std::size_t>(planned));
	for(MorphRecord& record : current.records) {
		if(record.parent != noIndex) {
			const MorphRecord& parent = current.records[record.parent];
			record.carrier = parent.entry != noIndex ? parent.entry : parent.carrier;
		}
		if((record.kinds & (MorphKind::participating | MorphKind::entersInside)) == 0) continue;
		record.entry = static_cast<std::uint32_t>(entries.size());
		entries.push_back(entryOf(record));
		count(record.kinds, entries.back());
		if((record.kinds & MorphKind::fadesOver) == 0) continue;
		const MorphRecord& old = previous.records[record.match]; // the old words or backdrop, where they were
		ghosts.push_back({old.bounds, old.bounds, 1.0f, (record.kinds & MorphKind::flies) != 0});
		ghostPlans.push_back({entries.back().ms, entries.back().fadeEasing, record.entry});
	}
	for(const MorphRecord& old : previous.records) {
		if((old.kinds & MorphKind::exits) == 0) continue;
		MorphEntry timed;
		timeEntry(old.timing, timed);
		ghosts.push_back({old.bounds, old.bounds, 1.0f, true}); // a flight: a parent that moved in never covers it
		ghostPlans.push_back({timed.ms, timed.fadeEasing, noIndex});
		++statistics.exits;
	}
}

MorphEntry Morph::Impl::entryOf(const MorphRecord& record) const {
	const MorphRecord* old = record.match == noIndex ? nullptr : &previous.records[record.match];
	MorphEntry entry;
	entry.panel = record.panel;
	entry.key = record.key;
	entry.carrier = record.carrier;
	entry.from = old ? old->drawn : growArea.value_or(record.drawn);
	entry.to = record.drawn;
	entry.lookFrom = old ? old->look : record.look;
	entry.lookTo = record.look;
	if(old && record.alpha > 0.0f) entry.alphaFrom = std::clamp(old->alpha / record.alpha, 0.0f, 1.0f);
	entry.kinds = record.kinds;
	if((record.kinds & MorphKind::entersInside) != 0) {
		const MorphEntry& enter = entries[current.records[record.parent].entry];
		entry.enter = current.records[record.parent].entry;
		entry.ms = enter.ms;
		entry.moveMs = enter.moveMs;
		entry.spring = enter.spring;
		entry.moveEasing = enter.moveEasing;
		entry.fadeEasing = enter.fadeEasing;
		return entry;
	}
	// A new part's timing is its parent's, captured, as its policy is
	const MorphRecord* timed = old;
	if(!timed && record.parent != noIndex && current.records[record.parent].match != noIndex)
		timed = &previous.records[current.records[record.parent].match];
	timeEntry(timed ? timed->timing : record.timing, entry);
	return entry;
}

void Morph::Impl::timeEntry(const MorphTimingOverride& own, MorphEntry& entry) const noexcept {
	entry.ms = own.ms ? static_cast<double>(*own.ms) : static_cast<double>(timing.ms);
	entry.moveMs = entry.ms;
	entry.moveEasing = own.easing.value_or(timing.easing);
	entry.fadeEasing = own.easing.value_or(MorphEasing::Out);
	if(!own.spring) return;
	entry.spring = detail::Spring::of(*own.spring); // its moves last as long as the spring takes; its fades don't
	entry.moveMs = entry.spring->settlingSeconds() * 1000.0;
}

void Morph::Impl::count(std::uint8_t kinds, const MorphEntry& entry) noexcept {
	if((kinds & MorphKind::moves) != 0 && entry.spring) ++statistics.springs;
	if((kinds & MorphKind::fadesBackdrop) != 0) ++statistics.backdropFades;
	if((kinds & MorphKind::moves) != 0) ++statistics.movers;
	if((kinds & MorphKind::flies) != 0) ++statistics.flights;
	if((kinds & MorphKind::enters) != 0) ++statistics.enters;
	if((kinds & MorphKind::fadesText) != 0) ++statistics.textFades;
	if((kinds & MorphKind::blendsLook) != 0) ++statistics.lookBlends;
}

void Morph::Impl::planCrossFade() {
	const Rect area{0.0f, 0.0f, static_cast<float>(window.width()), static_cast<float>(window.height())};
	MorphEntry timed;
	timeEntry(previous.records.front().timing, timed);
	ghosts.push_back({area, area, 1.0f, true});
	ghostPlans.push_back({timed.ms, timed.fadeEasing, noIndex});
	++statistics.crossFades;
}

void Morph::Impl::start() {
	growArea.reset(); // growFrom() is for one morph
	active = true;
	heldProgress = 0.0;
	startSeconds = capturedSeconds; // the flight runs from the change: a layout that comes late doesn't hold it back
	generation = window.treeGeneration_;
	longestMs = 0.0;
	for(const MorphEntry& entry : entries) longestMs = std::max({longestMs, entry.ms, entry.moveMs});
	for(const detail::MorphGhostPlan& plan : ghostPlans) longestMs = std::max(longestMs, plan.ms);
	++statistics.morphs;
	const double now = elapsed();
	if(now >= longestMs) return finish(); // 0 ms, or over before its first frame: settled at once
	apply(now);                           // the first frame: the picture before, as much of the flight as has passed
	if(!held) arm();
}

void Morph::Impl::skip() {
	growArea.reset(); // growFrom() is for one morph
	++statistics.skipped;
	current.clear();
}

} // namespace affresco
