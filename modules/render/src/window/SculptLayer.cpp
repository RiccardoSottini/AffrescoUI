/// @file
/// detail::SculptLayer: what Window::sculpt() draws (the halo, its grip, the siblings' outlines, the drop line, the
/// eraser's tint and the note), placed from rectangles the mode computes.

#include "Sculpting.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace affresco::detail {

namespace {

constexpr float haloWidth = 2.0f;              ///< How thick the halo's outline is.
constexpr float siblingWidth = 1.0f;           ///< How thick a sibling's outline is.
constexpr float siblingAlpha = 0.35f;          ///< How strong a sibling's outline is.
constexpr float tintAlpha = 0.25f;             ///< How strong the eraser's tint is.
constexpr float noteWidth = 480.0f;            ///< The widest the note is before it wraps.
constexpr float noteMargin = 24.0f;            ///< The note's distance from the window's bottom.
constexpr Color eraser = Color::hex(0xef4444); ///< The eraser's tint, red: what it paints over goes away.

/// Puts a panel over a rectangle.
/// @param panel The panel.
/// @param rect Where, in window units.
void cover(Panel& panel, const Rect& rect) {
	panel.setPosition(px(rect.left), px(rect.top));
	panel.setSize(px(std::max(rect.right - rect.left, 0.0f)), px(std::max(rect.bottom - rect.top, 0.0f)));
	panel.setVisible(true);
}

/// Places a panel over a rectangle, or hides it.
/// @param panel The panel.
/// @param rect Where, or std::nullopt to hide it.
void coverOrHide(Panel& panel, const std::optional<Rect>& rect) {
	if(rect) cover(panel, *rect);
	else panel.setVisible(false);
}

} // namespace

SculptLayer::SculptLayer(Color color)
    : color_(color), outlineBox_(&add<Panel>()), tintBox_(&add<Panel>()), halo_(&add<Panel>()), grip_(&add<Panel>()),
      drop_(&add<Panel>()), note_(&add<Label>()) {
	setColor(colors::transparent);
	outlineBox_->setColor(colors::transparent);
	tintBox_->setColor(colors::transparent);
	halo_->setColor(colors::transparent);
	halo_->setBorder(haloWidth, color);
	grip_->setColor(color);
	grip_->setCornerRadii(CornerRadii::all(3.0f));
	drop_->setColor(color);
	note_->setColor(Color::hex(0x111827)); // the colour of the pick's hint
	note_->setTextColor(colors::white);
	note_->setPadding(8.0f);
	note_->setCornerRadii(CornerRadii::all(4.0f));
	note_->setFitToText(true, noteWidth);
	note_->setWrap(true);
	AccessibleState live;
	live.live = LiveRegion::Polite; // read when it changes, the focus staying where it is
	note_->setAccessibleState(live);
	for(Panel* part : {halo_, grip_, drop_, static_cast<Panel*>(note_)}) part->setVisible(false);
}

std::size_t SculptLayer::placePool(std::vector<Panel*>& pool, const std::vector<Rect>& rects,
                                   const std::function<Panel&()>& make) {
	const std::size_t shown = std::min(rects.size(), maxOutlines);
	while(pool.size() < shown) pool.push_back(&make());
	for(std::size_t index = 0; index < pool.size(); ++index) {
		if(index < shown) cover(*pool[index], rects[index]);
		else pool[index]->setVisible(false);
	}
	return shown;
}

void SculptLayer::place(const SculptLook& look, const std::string& note, Vec2 window) {
	setSize(px(window.x), px(window.y));
	for(Panel* box : {outlineBox_, tintBox_}) box->setSize(px(window.x), px(window.y));
	outlined_ = placePool(outlines_, look.siblings, [this] -> Panel& {
		Panel& outline = outlineBox_->add<Panel>();
		outline.setColor(colors::transparent);
		outline.setBorder(siblingWidth, color_.withAlpha(siblingAlpha));
		return outline;
	});
	tinted_ = placePool(tints_, look.painted, [this] -> Panel& {
		Panel& tint = tintBox_->add<Panel>();
		tint.setColor(eraser.withAlpha(tintAlpha));
		tint.setBorder(haloWidth, eraser);
		return tint;
	});
	coverOrHide(*halo_, look.halo);
	coverOrHide(*grip_, look.grip);
	coverOrHide(*drop_, look.dropLine);
	note_->setVisible(!note.empty());
	if(note.empty()) return;
	note_->setText(note);
	const Vec2 size{note_->measuredWidth(window.x), note_->measuredHeight(window.y)};
	note_->setPosition(px(std::round(std::max((window.x - size.x) / 2.0f, 0.0f))),
	                   px(std::round(std::max(window.y - noteMargin - size.y, 0.0f))));
}

} // namespace affresco::detail
