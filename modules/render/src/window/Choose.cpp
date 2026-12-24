/// @file
/// Window::choose(): options offered by a part of the window, in a mode the window owns, while the screen hears no
/// input; detail::ChooseStrip, what the mode draws; and Window::showMark(), the small mark that leads to it.

#include "Choosing.hpp"
#include "Toolboxing.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>

namespace affresco {

namespace {

constexpr float padding = 8.0f;             ///< The room inside the strip, around what it holds.
constexpr float gap = 4.0f;                 ///< The room between two options, two chips, or two rows.
constexpr float stripGap = 6.0f;            ///< The room between the area and the strip.
constexpr float outlineWidth = 2.0f;        ///< How thick the area's outline and the keyboard's mark are.
constexpr float tintAlpha = 0.12f;          ///< How strong the tint over the area is.
constexpr float captionWidth = 360.0f;      ///< The widest the caption is before it wraps.
constexpr float markInset = 6.0f;           ///< The mark's distance from its area's top-right corner.
constexpr Color ink = Color::hex(0x111827); ///< The strip's text, and the keyboard's mark (as the pick's hint).

/// Makes one of the strip's items: text, sized to it, in a rounded box.
/// @param parent What it goes in.
/// @param role Its accessible role.
/// @return It.
Label& item(Panel& parent, const char* role) {
	auto& made = parent.add<Label>();
	made.setAccessibleRole(role);
	made.setPadding(6.0f);
	made.setCornerRadii(CornerRadii::all(6.0f));
	made.setFitToText(true);
	made.setCursor(Cursor::Hand);
	return made;
}

/// The text of a chip: its name, its choice, and the sign that it cycles.
/// @param chip The chip.
/// @param choice Its choice.
/// @return The text.
std::string chipText(const ChooseChip& chip, std::size_t choice) {
	const std::string value = choice < chip.choices.size() ? chip.choices[choice] : std::string{};
	return chip.label + ": " + value;
}

/// Tells whether a panel is another or inside it.
/// @param panel The panel, or nullptr.
/// @param other The other.
/// @return true if it is.
bool within(const Panel* panel, const Panel* other) noexcept {
	for(; panel; panel = panel->parent())
		if(panel == other) return true;
	return false;
}

/// The next or previous of a number of things, wrapping.
/// @param index Where it is now.
/// @param count How many there are.
/// @param forward true for the next.
/// @return The index; 0 when there are none.
std::size_t stepped(std::size_t index, std::size_t count, bool forward) noexcept {
	if(count == 0U) return 0U;
	return forward ? (index + 1U) % count : (index + count - 1U) % count;
}

/// Whether a key ends a choice when let go: Escape, or a plain Enter while the options have the keys.
/// @param event The key.
/// @param onOptions true if the options have the keys, not a chip.
/// @return true if it does.
bool endsChoice(const KeyEvent& event, bool onOptions) noexcept {
	if(event.key == Key::Escape) return true;
	const Mods mods = event.mods;
	const bool plain = !mods.shift() && !mods.control() && !mods.alt() && !mods.super();
	return onOptions && plain && (event.key == Key::Enter || event.key == Key::KeypadEnter);
}

/// Whether a key steps through a choice's options from anywhere in it: Mod+Alt with an arrow.
/// @param event The key.
/// @return true for Mod+Alt and Left, Right, Up or Down, with no other modifier.
bool stepsWithMod(const KeyEvent& event) noexcept {
	constexpr int modifierBits = 0x000F; // Shift, Control, Alt and Super (Mods::bits)
	constexpr int alt = 0x0004;
	const bool arrow =
	    event.key == Key::Left || event.key == Key::Right || event.key == Key::Up || event.key == Key::Down;
	return arrow && (event.mods.bits & modifierBits) == (detail::commandModifier | alt);
}

} // namespace

/* What it draws */

detail::ChooseStrip::ChooseStrip(ChooseOptions options)
    : options_(std::move(options)), highlight_(&add<Panel>()), strip_(&add<Panel>()), row_(&strip_->add<Panel>()) {
	setColor(colors::transparent);
	highlight_->setColor(colors::accent.withAlpha(tintAlpha));
	highlight_->setBorder(outlineWidth, colors::accent);
	highlight_->setCornerRadii(CornerRadii::all(6.0f));
	strip_->setColor(colors::white);
	strip_->setBorder(1.0f, colors::idle);
	strip_->setCornerRadii(CornerRadii::all(8.0f));
	strip_->setAccessibleRole("toolbar");
	strip_->setAccessibleLabel(options_.caption);
	row_->setColor(colors::transparent);
	row_->setAccessibleRole("listbox");
	for(const ChooseOption& option : options_.options) {
		Label& made = item(*row_, "option");
		made.setText(option.label);
		made.setIcon(option.icon);
		made.setAccessibleLabel(option.label);
		made.setAccessibleDescription(option.note);
		optionItems_.push_back(&made);
	}
	while(chipItems_.size() < options_.chips.size()) { // their text comes with mark()
		Label& made = item(*strip_, "combobox");
		made.setColor(colors::track);
		made.setTextColor(ink);
		chipItems_.push_back(&made);
	}
	caption_ = &strip_->add<Label>(); // its text comes with mark(): the caption, or the marked option's note
	caption_->setColor(colors::transparent);
	caption_->setTextColor(colors::muted);
	caption_->setFitToText(true, captionWidth);
	caption_->setWrap(true);
}

Vec2 detail::ChooseStrip::placeRow(const std::vector<Label*>& labels, float left, float top, Vec2 window) {
	float x = left, height = 0.0f;
	for(Label* label : labels) {
		const float width = std::ceil(label->measuredWidth(window.x));
		label->setPosition(px(x), px(top));
		x += width + gap;
		height = std::max(height, std::ceil(label->measuredHeight(window.y)));
	}
	return {labels.empty() ? 0.0f : x - gap - left, height};
}

void detail::ChooseStrip::place(const Rect& area, Vec2 window) {
	setSize(px(window.x), px(window.y));
	highlight_->setPosition(px(area.left), px(area.top));
	highlight_->setSize(px(area.width()), px(area.height()));
	const Vec2 options = placeRow(optionItems_, 0.0f, 0.0f, window);
	row_->setPosition(px(padding), px(padding));
	row_->setSize(px(options.x), px(options.y));
	float top = padding + options.y, width = options.x;
	if(!chipItems_.empty()) {
		const Vec2 chips = placeRow(chipItems_, padding, top + gap, window);
		top += gap + chips.y;
		width = std::max(width, chips.x);
	}
	if(caption_->isVisible()) {
		caption_->setPosition(px(padding), px(top + gap));
		top += gap + std::ceil(caption_->measuredHeight(window.y));
		width = std::max(width, std::ceil(caption_->measuredWidth(window.x)));
	}
	const Vec2 size{width + padding * 2.0f, top + padding};
	float y = area.bottom + stripGap; // under the area; above it where there is no room, else inside the window
	if(y + size.y > window.y) y = area.top - stripGap - size.y;
	y = std::clamp(y, 0.0f, std::max(window.y - size.y, 0.0f));
	const float x = std::clamp(area.left, 0.0f, std::max(window.x - size.x, 0.0f));
	strip_->setPosition(px(std::round(x)), px(std::round(y)));
	strip_->setSize(px(size.x), px(size.y));
}

void detail::ChooseStrip::mark(std::size_t option, const std::vector<std::size_t>& chips, int focus) {
	const std::string& note = option < options_.options.size() ? options_.options[option].note : options_.caption;
	const std::string& line = note.empty() ? options_.caption : note;
	if(caption_->text() != line) caption_->setText(line);
	caption_->setVisible(!line.empty());
	for(std::size_t index = 0; index < optionItems_.size(); ++index) {
		Label& label = *optionItems_[index];
		const bool chosen = index == option;
		label.setColor(chosen ? colors::accent : colors::transparent);
		label.setTextColor(chosen ? colors::white : ink);
		label.setBorder(chosen && focus == onOptions ? outlineWidth : 0.0f, ink);
		AccessibleState state;
		state.selected = chosen;
		label.setAccessibleState(state);
	}
	for(std::size_t index = 0; index < chipItems_.size() && index < chips.size(); ++index) {
		Label& label = *chipItems_[index];
		const std::string text = chipText(options_.chips[index], chips[index]);
		// The arrow is an icon, as the options' are: a text glyph would need it in every app's font
		TextRun words;
		words.text = codepointsOf(text + " ");
		TextRun arrow;
		arrow.icon = "chevron-down";
		label.setRuns({std::move(words), std::move(arrow)});
		label.setAccessibleLabel(text);
		label.setBorder(std::cmp_equal(focus, index) ? outlineWidth : 0.0f, ink);
		AccessibleState state;
		state.expanded = false;
		label.setAccessibleState(state);
	}
}

std::optional<std::size_t> detail::ChooseStrip::optionOf(const Panel* panel) const noexcept {
	for(std::size_t index = 0; index < optionItems_.size(); ++index)
		if(within(panel, optionItems_[index])) return index;
	return std::nullopt;
}

std::optional<std::size_t> detail::ChooseStrip::chipOf(const Panel* panel) const noexcept {
	for(std::size_t index = 0; index < chipItems_.size(); ++index)
		if(within(panel, chipItems_[index])) return index;
	return std::nullopt;
}

const Panel* detail::ChooseStrip::target(const Panel* panel) const noexcept {
	if(optionOf(panel) || chipOf(panel)) return panel;
	return within(panel, strip_) ? nullptr : this;
}

/* The mode */

std::uint64_t Window::choose(ChooseOptions options, std::function<void(ChooseResult result)> done) {
	if(choosing_ || picking_ || sketching_ || asking_ || options.options.empty()) {
		if(done) done(ChooseResult{.closed = true});
		return 0;
	}
	auto choosing = std::make_unique<Choosing>();
	choosing->id = nextChoice_++;
	choosing->area = options.area;
	choosing->done = std::move(done);
	choosing->marked = std::move(options.marked);
	choosing->count = options.options.size();
	choosing->option = std::min(options.selected, options.options.size() - 1U);
	for(const ChooseChip& chip : options.chips) {
		choosing->choices.push_back(chip.choices.size());
		choosing->chips.push_back(chip.choices.empty() ? 0U : std::min(chip.selected, chip.choices.size() - 1U));
	}
	choosing->layer = std::make_unique<detail::ChooseStrip>(std::move(options));
	choosing->layer->attachTo(this);
	choosing->layer->mark(choosing->option, choosing->chips, choosing->focus);
	choosing_ = std::move(choosing);
	// What a screen showed under the pointer stops, and a drag under way ends: the choice has the input now
	cancelTimer(std::exchange(tooltipTimer_, 0));
	tooltipShown_ = false;
	grabbed_ = nullptr;
	requestLayout();
	return choosing_->id;
}

void Window::cancelChoose(std::uint64_t id) {
	if(choosing_ && choosing_->id == id) endChoose();
	std::erase(choicesTold_, id); // ended, not yet told
}

Panel* Window::chooser() const noexcept { return choosing_ ? choosing_->layer.get() : nullptr; }

void Window::layoutChoice() {
	if(!pickLayerVisible_) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	const Vec2 size{width, height};
	if(marking_ && !choosing_ && !picking_) { // at its area's top-right corner, inside the window
		Label& label = *marking_->label;
		const Vec2 box{std::ceil(label.measuredWidth(width)), std::ceil(label.measuredHeight(height))};
		const float left = std::clamp(marking_->area.right - markInset - box.x, 0.0f, std::max(width - box.x, 0.0f));
		const float top = std::clamp(marking_->area.top + markInset, 0.0f, std::max(height - box.y, 0.0f));
		label.layout(Rect{left, top, left + box.x, top + box.y}, area, size, true);
		drawn_.push_back(&label);
	}
	if(choosing_) {
		choosing_->layer->place(choosing_->area, size);
		choosing_->layer->layout(area, area, size, true);
		drawn_.push_back(choosing_->layer.get());
	}
}

// Enter on the options and Escape act when let go, if pressed while the choice is open: so the key that opened it
// can't end it, and nothing of the key reaches the screen
void Window::chooseKey(const KeyEvent& event) {
	Choosing& choosing = *choosing_;
	if(endsChoice(event, choosing.focus == detail::ChooseStrip::onOptions)) {
		if(event.action == Action::Press) choosing.pressedKey = event.key;
		if(event.action == Action::Release && std::exchange(choosing.pressedKey, std::nullopt) == event.key &&
		   routingOwnPress())
			finishChoose(event.key != Key::Escape);
		return;
	}
	const std::size_t before = choosing.option;
	if(event.action != Action::Release && chooseMoveKey(event)) {
		choosing.layer->mark(choosing.option, choosing.chips, choosing.focus);
		requestLayout();
		if(choosing.option != before && choosing.marked)
			defer([this, id = choosing.id, option = choosing.option] { // once the key is delivered, if still open
				if(choosing_ && choosing_->id == id && choosing_->marked) choosing_->marked(option);
			});
	}
}

bool Window::chooseMoveKey(const KeyEvent& event) {
	Choosing& choosing = *choosing_;
	const bool onChip = choosing.focus != detail::ChooseStrip::onOptions;
	const auto chip = static_cast<std::size_t>(std::max(choosing.focus, 0));
	if(stepsWithMod(event)) { // the options, wherever the keys are
		choosing.option = stepped(choosing.option, choosing.count, event.key == Key::Right || event.key == Key::Down);
		return true;
	}
	switch(event.key) {
	case Key::Tab: { // the options, then each chip, wrapping
		const auto places = static_cast<int>(choosing.chips.size()) + 1;
		const int at = choosing.focus + 1;
		choosing.focus = (event.mods.shift() ? (at + places - 1) % places : (at + 1) % places) - 1;
		return true;
	}
	case Key::Left:
	case Key::Right:
		if(onChip)
			choosing.chips[chip] = stepped(choosing.chips[chip], choosing.choices[chip], event.key == Key::Right);
		else choosing.option = stepped(choosing.option, choosing.count, event.key == Key::Right);
		return true;
	case Key::Space:
	case Key::Enter:
	case Key::KeypadEnter:
		if(!onChip) return false;
		choosing.chips[chip] = stepped(choosing.chips[chip], choosing.choices[chip], true);
		return true;
	default:
		return false;
	}
}

// A click acts when it ends where it began: on an option it chooses, on a chip it cycles, outside the strip it closes
void Window::chooseButton(const MouseButtonEvent& event) {
	if(event.button != MouseButton::Left) return;
	Choosing& choosing = *choosing_;
	detail::ChooseStrip& layer = *choosing.layer;
	const Panel* hit = layer.isShown() ? layer.hitTest(event.position) : nullptr;
	const std::optional<std::size_t> option = layer.optionOf(hit), chip = layer.chipOf(hit);
	const Panel* on = layer.target(hit);
	if(event.action == Action::Press) choosing.pressedOn = on;
	if(event.action != Action::Release || !on || on != std::exchange(choosing.pressedOn, nullptr) || !routingOwnPress())
		return;
	if(option) {
		choosing.option = *option;
		return finishChoose(true);
	}
	if(!chip) return finishChoose(false);
	choosing.focus = static_cast<int>(*chip);
	choosing.chips[*chip] = stepped(choosing.chips[*chip], choosing.choices[*chip], true);
	layer.mark(choosing.option, choosing.chips, choosing.focus);
	requestLayout();
}

void Window::finishChoose(bool chosen) {
	const std::unique_ptr<Choosing> ended = std::move(choosing_); // what it drew goes now: no panel of it is pressed
	requestLayout();
	if(!ended->done) return;
	ChooseResult result{.closed = true};
	if(chosen) result = ChooseResult{.closed = false, .option = ended->option, .chips = ended->chips};
	// The callback runs once the event is delivered
	choicesTold_.push_back(ended->id);
	defer([this, id = ended->id, done = std::move(ended->done), result = std::move(result)] {
		const auto found = std::ranges::find(choicesTold_, id);
		if(found == choicesTold_.end()) return; // cancelled since (cancelChoose())
		choicesTold_.erase(found);
		done(result);
	});
}

void Window::endChoose() {
	if(!choosing_) return;
	choosing_.reset();
	requestLayout();
}

/* The mark */

std::uint64_t Window::showMark(AreaMark mark, std::function<void()> clicked) {
	auto marking = std::make_unique<Marking>();
	marking->id = nextChoice_++;
	marking->area = mark.area;
	marking->clicked = std::make_shared<std::function<void()>>(std::move(clicked));
	marking->label = std::make_unique<Label>();
	Label& label = *marking->label;
	label.attachTo(this);
	label.setIcon(mark.icon);
	if(mark.icon.empty()) label.setText(mark.label);
	label.setAccessibleRole("button");
	label.setAccessibleLabel(std::move(mark.label));
	label.setColor(colors::white);
	label.setTextColor(colors::accent);
	label.setBorder(1.0f, colors::idle);
	label.setCornerRadii(CornerRadii::all(6.0f));
	label.setPadding(4.0f);
	label.setFitToText(true);
	marking_ = std::move(marking);
	requestLayout();
	return marking_->id;
}

void Window::hideMark(std::uint64_t id) {
	if(!marking_ || marking_->id != id) return;
	marking_.reset();
	requestLayout();
}

Panel* Window::areaMark() const noexcept { return marking_ ? marking_->label.get() : nullptr; }

bool Window::markButton(const MouseButtonEvent& event) {
	if(!marking_ || event.button != MouseButton::Left) return false;
	Marking& marking = *marking_;
	const bool drawn = std::ranges::find(drawn_, marking.label.get()) != drawn_.end();
	const bool over = drawn && marking.label->frame().contains(event.position);
	if(event.action == Action::Press) {
		marking.pressed = over;
		return over;
	}
	if(!std::exchange(marking.pressed, false)) return false;
	// Once the event is delivered, unless the mark went meanwhile (its callback with it)
	if(over && routingOwnPress())
		defer([clicked = std::weak_ptr(marking.clicked)] {
			if(const auto call = clicked.lock(); call && *call) (*call)();
		});
	return true;
}

} // namespace affresco
