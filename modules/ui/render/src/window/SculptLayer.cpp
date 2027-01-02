/// @file
/// detail::SculptLayer: what Window::sculpt() draws (the halo, its grip, its bar and resize handles, the siblings'
/// outlines, the drop line, the lit target, the snapping guides, the eraser's tint and the note), placed from
/// rectangles the mode computes.

#include "Sculpting.hpp"
#include "Toolboxing.hpp"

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
constexpr Color ink = Color::hex(0x111827);    ///< The bar's and the note's ground: the colour of the pick's hint.
constexpr float barGap = 6.0f;                 ///< The bar's distance from its part.
constexpr float barWidest = 200.0f;            ///< The widest the bar's name is before it is cut.
constexpr float targetAlpha = 0.15f;           ///< How strong the lit target's fill is.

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

/// What a resize handle is called, for a screen reader and automation: "Resize from the right edge", "Resize from the
/// top left corner".
/// @param edges The edges it drags (Window::Sculpting::handles()).
/// @return Its name.
std::string handleName(unsigned edges) {
	const std::string vertical = (edges & 4U) != 0U ? "top" : (edges & 8U) != 0U ? "bottom" : "";
	const std::string horizontal = (edges & 1U) != 0U ? "left" : (edges & 2U) != 0U ? "right" : "";
	if(!vertical.empty() && !horizontal.empty()) return "Resize from the " + vertical + " " + horizontal + " corner";
	return "Resize from the " + vertical + horizontal + " edge";
}

} // namespace

SculptLayer::SculptLayer(Color color)
    : color_(color), outlineBox_(&add<Panel>()), tintBox_(&add<Panel>()), halo_(&add<Panel>()), grip_(&add<Panel>()),
      drop_(&add<Panel>()), target_(&add<Panel>()), bar_(&add<Panel>()), name_(&bar_->add<Label>()),
      put_(&bar_->add<Label>()), remove_(&bar_->add<Label>()), cut_(&bar_->add<Label>()), note_(&add<Label>()) {
	setColor(colors::transparent);
	outlineBox_->setColor(colors::transparent);
	tintBox_->setColor(colors::transparent);
	halo_->setColor(colors::transparent);
	halo_->setBorder(haloWidth, color);
	grip_->setColor(color);
	grip_->setCornerRadii(CornerRadii::all(3.0f));
	drop_->setColor(color);
	target_->setColor(color.withAlpha(targetAlpha));
	target_->setBorder(haloWidth, color);
	bar_->setColor(ink);
	bar_->setCornerRadii(CornerRadii::all(4.0f));
	bar_->setAccessibleRole("toolbar");
	bar_->setAccessibleLabel("Sculpt");
	name_->setTextColor(colors::white.withAlpha(0.7f));
	for(Label* label : {name_, put_, remove_, cut_}) {
		label->setColor(colors::transparent);
		label->setPadding(6.0f);
		label->setFitToText(true, barWidest);
	}
	for(Label* button : {put_, remove_, cut_}) {
		button->setTextColor(colors::white);
		button->setAccessibleRole("button");
	}
	remove_->setText("Remove");
	remove_->setAccessibleDescription("Delete");
	cut_->setText("Cut out");
	cut_->setAccessibleDescription(chordOf("Enter").spoken);
	put_->setAccessibleDescription("Shift Delete");
	note_->setColor(ink);
	note_->setTextColor(colors::white);
	note_->setPadding(8.0f);
	note_->setCornerRadii(CornerRadii::all(4.0f));
	note_->setFitToText(true, noteWidth);
	note_->setWrap(true);
	AccessibleState live;
	live.live = LiveRegion::Polite; // read when it changes, the focus staying where it is
	note_->setAccessibleState(live);
	for(Panel* part : {halo_, grip_, drop_, target_, bar_, static_cast<Panel*>(note_)}) part->setVisible(false);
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
	handled_ = placePool(handles_, look.handles, [this] -> Panel& {
		Panel& handle = add<Panel>();
		handle.setColor(colors::white);
		handle.setBorder(1.0f, color_);
		handle.setAccessibleRole("separator"); // a splitter's role: dragged, it resizes
		return handle;
	});
	for(std::size_t index = 0; index < handled_ && index < look.handleEdges.size(); ++index)
		handles_[index]->setAccessibleLabel(handleName(look.handleEdges[index]));
	guided_ = placePool(guides_, look.guides, [this] -> Panel& {
		Panel& guide = add<Panel>();
		guide.setColor(color_.withAlpha(siblingAlpha * 2.0f));
		return guide;
	});
	coverOrHide(*halo_, look.halo);
	coverOrHide(*grip_, look.grip);
	coverOrHide(*drop_, look.dropLine);
	coverOrHide(*target_, look.target);
	placeBar(look.bar, window);
	note_->setVisible(!note.empty());
	if(note.empty()) return;
	note_->setText(note);
	const Vec2 size{note_->measuredWidth(window.x), note_->measuredHeight(window.y)};
	note_->setPosition(px(std::round(std::max((window.x - size.x) / 2.0f, 0.0f))),
	                   px(std::round(std::max(window.y - noteMargin - size.y, 0.0f))));
}

void SculptLayer::placeBar(const std::optional<SculptBar>& bar, Vec2 window) {
	bar_->setVisible(bar.has_value());
	if(!bar) return;
	name_->setText(bar->name);
	put_->setText(bar->tucked ? "Bring back" : "Put away");
	put_->setAccessibleDescription(bar->tucked ? "Delete" : "Shift Delete");
	for(Label* button : {put_, remove_, cut_}) button->setAccessibleLabel(button->text() + " " + bar->name);
	cut_->setVisible(bar->cuttable);
	float along = 0.0f, tall = 0.0f;
	for(Label* label : {name_, put_, remove_, cut_}) {
		if(!label->isVisible()) continue;
		const Vec2 size{label->measuredWidth(window.x), label->measuredHeight(window.y)};
		label->setPosition(px(along), px(0.0f));
		along += size.x;
		tall = std::max(tall, size.y);
	}
	bar_->setSize(px(along), px(tall));
	const float above = bar->over.top - barGap - tall;
	const float top =
	    above >= 0.0f ? above : std::min(bar->over.bottom + barGap, window.y - tall); // below near the top
	const float left = std::clamp(bar->over.left, 0.0f, std::max(window.x - along, 0.0f));
	bar_->setPosition(px(std::round(left)), px(std::round(std::max(top, 0.0f))));
}

std::optional<SculptAction> SculptLayer::barActionAt(Vec2 at, bool tucked) const {
	if(!bar_->isVisible()) return std::nullopt;
	if(put_->screenBounds().contains(at)) return tucked ? SculptAction::Untuck : SculptAction::Tuck;
	if(remove_->screenBounds().contains(at)) return SculptAction::Remove;
	if(cut_->isVisible() && cut_->screenBounds().contains(at)) return SculptAction::CutOut;
	return std::nullopt;
}

} // namespace affresco::detail
