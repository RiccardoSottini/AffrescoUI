/// @file
/// What the Toolbox shows beside its strip: the hover card of the button under the pointer, the line of every chord
/// (Mod+/), the note of its corner mark, and where the person drags the strip.

#include "Toolboxing.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

namespace {

constexpr float cardGap = 6.0f;             ///< The room between the strip and what shows above it.
constexpr float cardWidth = 320.0f;         ///< The widest the hover card is before it wraps.
constexpr float dragReach = 4.0f;           ///< How far a press on the strip moves before it drags it.
constexpr Color ink = Color::hex(0x111827); ///< The cards' colour, as the corner mark's hint.
constexpr float cardPadding = 6.0f;         ///< The room inside a card.

/// A card above the strip, made the first time: white text on ink, wrapping. The window attaches a new one.
/// @param card Where it is kept.
/// @return It, and whether it was made now.
std::pair<Label&, bool> cardOf(std::unique_ptr<Label>& card) {
	const bool made = !card;
	if(made) {
		card = std::make_unique<Label>();
		card->setColor(ink);
		card->setTextColor(colors::white);
		card->setCornerRadii(CornerRadii::all(4.0f));
		card->setPadding(cardPadding);
		card->setFitToText(true, cardWidth);
		card->setWrap(true);
	}
	return {*card, made};
}

/// A chord as plain text, for a card's text: "Cmd+L" on macOS (a text glyph would need it in every app's font),
/// "Ctrl+L" elsewhere.
/// @param letter The key, as the strip shows it.
/// @return It.
std::string plainChord(std::string_view letter) {
	const detail::Chord chord = detail::chordOf(letter);
	return chord.glyph.empty() ? chord.text : "Cmd+" + chord.text;
}

/// What the hover card says of a tool: its name and chord, what it does, and where the other chords are.
/// @param kind The tool.
/// @return The text.
std::string cardText(const detail::ToolKind& kind) {
	return std::string(kind.name) + " · " + plainChord(kind.letter) + " while the strip is open\n" +
	       std::string(kind.about) + "\n" + plainChord("/") + " lists every chord";
}

/// The line of every chord the strip takes, for the tools offered.
/// @param offered Whether a tool is offered.
/// @return The text.
template <class Offered> std::string keysText(const Offered& offered) {
	std::string text;
	for(const detail::ToolKind& kind : detail::toolKinds)
		if(offered(kind.tool)) text += plainChord(kind.letter) + " " + std::string(kind.name) + " · ";
	return text + "Esc: back to Use · " + plainChord("T") + ": close · drag to move";
}

} // namespace

void Window::setToolboxPlace(std::optional<Vec2> place) {
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	if(place && !(std::isfinite(place->x) && std::isfinite(place->y))) place.reset(); // NaN or infinity: the default
	if(place) place = Vec2{std::clamp(place->x, 0.0f, 1.0f), std::clamp(place->y, 0.0f, 1.0f)};
	toolbox_->place = place;
	requestLayout();
}

std::optional<Vec2> Window::toolboxPlace() const noexcept { return toolbox_ ? toolbox_->place : std::optional<Vec2>{}; }

void Window::setToolNote(std::string note) {
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	toolbox_->note = std::move(note);
	showUseMark();
}

void Window::layoutToolCards() {
	Toolboxing& box = *toolbox_;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	const Vec2 size{width, height};
	float above = box.stripArea.top;                      // what shows next goes above this
	const bool below = box.stripArea.top < height / 2.0f; // a strip put near the top shows its cards below it
	float under = box.stripArea.bottom;
	const auto put = [&](Label& card, float anchor) {
		const Vec2 extent{std::ceil(card.measuredWidth(width)), std::ceil(card.measuredHeight(height))};
		const float left = std::clamp(anchor - extent.x / 2.0f, 0.0f, std::max(width - extent.x, 0.0f));
		const float wanted = below ? under + cardGap : std::max(above - cardGap - extent.y, 0.0f);
		const float top = std::min(wanted, std::max(height - extent.y, 0.0f)); // a short window: inside it still
		card.layout(Rect{std::round(left), std::round(top), std::round(left) + extent.x, std::round(top) + extent.y},
		            area, size, true);
		drawn_.push_back(&card);
		above = top;
		under = top + extent.y;
	};
	if(box.keysShown) {
		const auto [keys, made] = cardOf(box.keys);
		if(made) keys.attachTo(this);
		keys.setText(keysText([this](Tool tool) { return toolOffered(tool); }));
		put(keys, (box.stripArea.left + box.stripArea.right) / 2.0f);
	} else {
		box.keys.reset();
	}
	const std::optional<Tool> over = box.overTool;
	const Label* button = over ? box.strip->buttonOf(*over) : nullptr;
	if(!over || !button || box.dragged) {
		box.card.reset();
		return;
	}
	const auto [card, made] = cardOf(box.card);
	if(made) card.attachTo(this);
	card.setText(cardText(detail::toolKinds[static_cast<std::size_t>(std::to_underlying(*over))]));
	put(card, (button->frame().left + button->frame().right) / 2.0f);
}

bool Window::dragToolbox(Vec2 position) {
	Toolboxing& box = *toolbox_;
	if(!box.pressed || !box.dragFrom || !box.strip) return false;
	const Vec2 moved{position.x - box.dragFrom->x, position.y - box.dragFrom->y};
	if(!box.dragged && std::abs(moved.x) <= dragReach && std::abs(moved.y) <= dragReach) return false;
	box.dragged = true;
	box.pressedOn.reset(); // a drag chooses no tool
	const float stripWidth = box.stripArea.right - box.stripArea.left;
	const float stripHeight = box.stripArea.bottom - box.stripArea.top;
	// The share of the room left on each axis, as ToolStrip::place() reads it; its bottom keeps the default's gap
	const Vec2 room{std::max(static_cast<float>(width_) - stripWidth, 0.0f),
	                std::max(static_cast<float>(height_) - detail::stripBottomGap - stripHeight, 0.0f)};
	const Vec2 at{box.dragStart.x + moved.x, box.dragStart.y + moved.y};
	box.place = Vec2{room.x > 0.0f ? std::clamp(at.x / room.x, 0.0f, 1.0f) : 0.5f,
	                 room.y > 0.0f ? std::clamp(at.y / room.y, 0.0f, 1.0f) : 1.0f};
	requestLayout();
	return true;
}

} // namespace affresco
