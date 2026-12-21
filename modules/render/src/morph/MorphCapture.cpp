/// @file
/// Morph's records: what a window shows, by morph key, before a change (as drawn, a morph in flight included) and
/// after it (as laid out).

#include "morph/MorphState.hpp"

#include "affresco/render/Carry.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>

namespace affresco {

namespace {

using detail::MorphLook;
using detail::MorphRecord;
using detail::MorphSide;
using detail::noIndex;

/// What a panel takes from its ancestors in a walk.
struct Inherited {
	std::uint32_t parent = noIndex;            ///< The nearest recorded ancestor's record.
	std::uint64_t parentKey = 0;               ///< Its key.
	MorphPolicy policy = MorphPolicy::Changes; ///< The nearest policy given; Changes at the top.
	MorphTimingOverride timing{};              ///< The nearest duration and curve given, each on its own.
	Vec2 offset{};                             ///< The presentations' offsets above it, added up (drawn only).
	bool inFlight = false;                     ///< A presentation above it, or its own, isn't idle (drawn only).
};

/// A rectangle moved by an offset.
/// @param rect The rectangle.
/// @param offset How far.
/// @return It, moved.
[[nodiscard]] Rect moved(const Rect& rect, Vec2 offset) noexcept {
	return {rect.left + offset.x, rect.top + offset.y, rect.right + offset.x, rect.bottom + offset.y};
}

/// Whether two rectangles share some area.
/// @param a One.
/// @param b The other.
/// @return true if they overlap.
[[nodiscard]] bool overlap(const Rect& a, const Rect& b) noexcept {
	return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

/// Mixes bytes into an FNV-1a hash.
/// @param hash The hash so far.
/// @param value The value; its low 32 bits are mixed in, low byte first.
/// @return The hash.
[[nodiscard]] constexpr std::uint64_t mixed(std::uint64_t hash, std::uint32_t value) noexcept {
	constexpr std::uint64_t prime = 0x100000001b3ULL;
	for(unsigned shift = 0; shift < 32U; shift += 8U) hash = (hash ^ ((value >> shift) & 0xffU)) * prime;
	return hash;
}

/// A label's text version: a hash of its text and its icon, so the same words give the same version even on a
/// panel built again (a full rebuild), and a version costs no copy of the text.
/// @param panel The panel.
/// @return The version, never 0; 0 for a panel that isn't a label.
[[nodiscard]] std::uint64_t textVersionOf(const Panel& panel) noexcept {
	const auto* label = dynamic_cast<const Label*>(&panel);
	if(!label) return 0;
	std::uint64_t hash = 0xcbf29ce484222325ULL;
	for(const char32_t c : label->codepoints()) hash = mixed(hash, static_cast<std::uint32_t>(c));
	hash = mixed(hash, 0xffffffffU); // between the text and the icon, so they can't trade characters
	for(const char c : label->icon()) hash = mixed(hash, static_cast<unsigned char>(c));
	return hash == 0 ? 1 : hash;
}

/// A panel's material version: a hash of every value of its material, so that a change to any of them shows.
/// @param panel The panel.
/// @return The version, never 0; 0 for a panel without a material.
[[nodiscard]] std::uint64_t materialVersionOf(const Panel& panel) noexcept {
	const MaterialLook* material = panel.material();
	if(!material) return 0;
	std::uint64_t hash = mixed(0xcbf29ce484222325ULL, static_cast<std::uint32_t>(material->kind));
	const float values[] = {material->tint.r,  material->tint.g,       material->tint.b,
	                        material->tint.a,  material->blur,         material->saturation,
	                        material->refraction, material->rim,       material->grain,
	                        material->elevation};
	for(const float value : values) hash = mixed(hash, std::bit_cast<std::uint32_t>(value));
	return hash == 0 ? 1 : hash;
}

/// A panel's look, as laid out or as a presentation draws it.
/// @param panel The panel.
/// @param shown Its presentation when the record is of what is drawn, else nullptr.
/// @return The look.
[[nodiscard]] MorphLook lookOf(const Panel& panel, const Presentation* shown) noexcept {
	MorphLook look;
	look.background = panel.color();
	look.border = panel.borderColor();
	look.borderWidth = panel.borderWidth();
	const CornerRadii& radii = panel.cornerRadii();
	look.radius = radii.topLeft;
	look.evenRadius =
	    radii.topRight == radii.topLeft && radii.bottomRight == radii.topLeft && radii.bottomLeft == radii.topLeft;
	if(const auto* label = dynamic_cast<const Label*>(&panel)) look.foreground = label->textColor();
	if(!shown) return look;
	look.background = shown->background.value_or(look.background);
	look.foreground = shown->foreground.value_or(look.foreground);
	look.border = shown->border.value_or(look.border);
	look.radius = shown->radius.value_or(look.radius);
	look.borderWidth = shown->borderWidth.value_or(look.borderWidth);
	return look;
}

/// Records a window's panels, depth first.
class Walker {
public:
	/// Prepares a walk.
	/// @param side Where the records go.
	/// @param area The window's area: a panel outside it isn't recorded.
	/// @param presented true to record panels as drawn, false as laid out.
	/// @param input A panel whose subtree isn't recorded, or nullptr.
	/// @param carried Another one, or nullptr.
	Walker(MorphSide& side, const Rect& area, bool presented, const Panel* input, const Panel* carried) noexcept
	    : side_(side), area_(area), presented_(presented), input_(input), carried_(carried) {}

	/// Records a panel and its subtree.
	/// @param panel The panel.
	/// @param inherited What it takes from its ancestors.
	void visit(Panel& panel, Inherited inherited) { // NOLINT(misc-no-recursion): the tree's depth, as layout
		if(!panel.isShown() || &panel == input_ || &panel == carried_) return;
		takeOwn(panel, inherited);
		const Presentation* shown = presented_ && panel.hasPresentation() ? &panel.presentation() : nullptr;
		if(shown) {
			inherited.offset.x += shown->dx;
			inherited.offset.y += shown->dy;
			inherited.inFlight = inherited.inFlight || !shown->idle();
		}
		if(panel.morphKey() != 0 && overlap(panel.bounds(), area_)) {
			const auto index = static_cast<std::uint32_t>(side_.records.size());
			side_.records.push_back(recordOf(panel, inherited, shown));
			inherited.parent = index;
			inherited.parentKey = panel.morphKey();
		}
		for(const auto& child : panel.children()) visit(*child, inherited);
	}

private:
	/// Takes a panel's own policy and timing, where it gives one, over its ancestors'. Its spring is its timing's,
	/// else its weight's (Panel::weight()): a part with a weight moves on its spring.
	/// @param panel The panel.
	/// @param inherited What it takes from its ancestors, then what its children do.
	static void takeOwn(const Panel& panel, Inherited& inherited) noexcept {
		if(panel.morphPolicy() != MorphPolicy::Inherit) inherited.policy = panel.morphPolicy();
		const MorphTimingOverride& own = panel.morphTiming();
		if(own.ms) inherited.timing.ms = own.ms;
		if(own.easing) inherited.timing.easing = own.easing;
		if(own.spring) inherited.timing.spring = own.spring;
		else if(const Weight* weight = panel.weight()) inherited.timing.spring = *weight;
	}
	/// One panel's record.
	/// @param panel The panel.
	/// @param inherited What it takes from its ancestors, its own policy, timing and offset included.
	/// @param shown Its presentation when the walk records what is drawn, else nullptr.
	/// @return The record.
	[[nodiscard]] static MorphRecord recordOf(Panel& panel, const Inherited& inherited, const Presentation* shown) {
		MorphRecord record;
		record.panel = &panel;
		record.key = panel.morphKey();
		record.parentKey = inherited.parentKey;
		record.itemKey = panel.itemKey();
		record.parent = inherited.parent;
		record.drawn = moved(shown && shown->box ? *shown->box : panel.frame(), inherited.offset);
		record.bounds = moved(panel.bounds(), inherited.offset);
		record.look = lookOf(panel, shown);
		record.alpha = panel.opacity() * (shown ? shown->alpha : 1.0f);
		record.text = textVersionOf(panel);
		record.material = materialVersionOf(panel);
		record.timing = inherited.timing;
		record.policy = inherited.policy;
		record.inFlight = inherited.inFlight;
		return record;
	}

	MorphSide& side_;      ///< Where the records go.
	Rect area_;            ///< The window's area.
	bool presented_;       ///< Whether panels are recorded as drawn.
	const Panel* input_;   ///< A subtree left out, or nullptr.
	const Panel* carried_; ///< Another, or nullptr.
};

/// Whether a second capture's cause, before the layout, widens the pending one's: a theme or a locale the change
/// switched cross-fades the window, as any does; and a change that flies every part (a revision, a form, a lens) takes
/// over one that flies only the parts saying `morph: "all"` (the app's state, navigation), as a resize that switches
/// the form while such a part follows the window's size. The picture is the same: nothing was laid out between.
/// @param why The second capture's cause.
/// @param pending The pending one's.
/// @return Whether the second's cause is taken.
[[nodiscard]] bool widens(MorphCause why, MorphCause pending) noexcept {
	if(why == pending || pending == MorphCause::Scrub || why == MorphCause::Scrub) return false;
	if(why == MorphCause::Appearance) return true;
	const auto ownOnly = [](MorphCause cause) { return cause == MorphCause::State || cause == MorphCause::Navigation; };
	return ownOnly(pending) && !ownOnly(why);
}

} // namespace

void detail::MorphSide::index() {
	byKey.reserve(records.size());
	for(std::uint32_t i = 0; i < records.size(); ++i) byKey.emplace_back(records[i].key, i);
	std::ranges::sort(byKey);
	for(std::size_t i = 1; i < byKey.size(); ++i)
		if(byKey[i].first == byKey[i - 1].first)
			records[byKey[i].second].duplicate = records[byKey[i - 1].second].duplicate = true;
}

std::span<const std::pair<std::uint64_t, std::uint32_t>> detail::MorphSide::find(std::uint64_t key) const noexcept {
	const auto range = std::ranges::equal_range(byKey, key, {}, &std::pair<std::uint64_t, std::uint32_t>::first);
	return {range.begin(), range.end()};
}

void Morph::Impl::recordSide(detail::MorphSide& side, bool presented, const Panel* input, const Panel* carried) {
	side.clear();
	const Rect area{0.0f, 0.0f, static_cast<float>(window.width()), static_cast<float>(window.height())};
	Walker(side, area, presented, input, carried).visit(window.root(), {});
	side.index();
}

const Panel* Morph::Impl::focusedInput() const noexcept {
	const Panel* focused = window.focusedPanel();
	if(dynamic_cast<const TextArea*>(focused) || dynamic_cast<const TextEditor*>(focused)) return focused;
	return nullptr;
}

const Panel* Morph::Impl::carriedPart() const noexcept { return window.carry().part(); }

void Morph::Impl::capture(MorphCause why) {
	if(!enabled) return;
	if(pending) { // a second capture before the layout: the first picture, what the person saw, wins
		if(widens(why, cause)) cause = why; // but its cause may widen
		return;
	}
	if(active && held) finish(); // the scrub's held morph ends before the next change
	if(window.layoutPass_ == 0 || window.reducedMotion()) {
		++statistics.skipped;
		return;
	}
	if(active) disarm(); // interrupted: what is drawn stays still until the plan starts from it
	cause = why;
	capturedScale = window.contentScale();
	capturedWidth = window.width();
	capturedHeight = window.height();
	capturedSeconds = window.clock().seconds();
	const Panel* input = focusedInput();
	skippedKey = input ? input->morphKey() : 0;
	const Panel* carried = carriedPart(); // the carry draws it, until it lets it go
	carriedKey = carried ? carried->morphKey() : 0;
	recordSide(previous, true, input, carried);
	pending = true;
	wantsPicture = true;
	++statistics.captures;
	window.requestLayout(); // the plan runs after the next layout, even if the change marks nothing
}

} // namespace affresco
