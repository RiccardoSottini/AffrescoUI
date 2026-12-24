/// @file
/// Window::setTool(): the Toolbox, what the person's own pointer and keys do to the app; detail::ToolStrip, the strip
/// the window draws for it, its keys and clicks, and the corner mark that says a tool is on. Where the app hears
/// nothing while a tool is on is WindowInput.cpp's routing.

#include "Picking.hpp"
#include "Sculpting.hpp"
#include "Sketching.hpp"
#include "Toolboxing.hpp"

#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

constexpr float padding = 6.0f;             ///< The room inside the strip, around its buttons.
constexpr float gap = 4.0f;                 ///< The room between two buttons.
constexpr float dotSize = 6.0f;             ///< The corner mark's diameter.
constexpr float dotInset = 6.0f;            ///< The corner mark's distance from the window's edges.
constexpr float markReach = 24.0f;          ///< The corner's square in which the pointer shows the mark's hint.
constexpr int modifierBits = 0x000F;        ///< Shift, Control, Alt and Super (Mods::bits).
constexpr Color ink = Color::hex(0x111827); ///< The strip's text, as the chooser's.

/// Whether a tool points at one part of the app, with a pick a listener of Window::onToolChanged starts.
/// @param tool The tool.
/// @return true for Tool::Ask, Tool::Lens, Tool::Cut, Tool::Style and Tool::Draw (which points with a drawing:
/// Window::sketch()).
constexpr bool pointsAtAPart(Tool tool) noexcept {
	return tool == Tool::Ask || tool == Tool::Lens || tool == Tool::Cut || tool == Tool::Draw || tool == Tool::Style;
}

/// A tool's entry in detail::toolKinds.
/// @param tool The tool.
/// @return It.
const detail::ToolKind& kindOf(Tool tool) noexcept {
	return detail::toolKinds[static_cast<std::size_t>(std::to_underlying(tool))];
}

/// The corner mark that says a tool is on, made the first time (the window attaches it).
/// @param dot Where it is kept.
/// @return It.
Panel& cornerMark(std::unique_ptr<Panel>& dot) {
	if(!dot) {
		dot = std::make_unique<Panel>();
		dot->setColor(colors::accent);
		dot->setCornerRadii(CornerRadii::all(dotSize / 2.0f));
		dot->setAccessibleRole("status");
	}
	return *dot;
}

/// Whether the platform's command modifier and Shift, and no other, are held: Cmd+Shift on macOS, else Ctrl+Shift.
/// @param mods The modifiers.
/// @return true if they are.
constexpr bool commandShift(Mods mods) noexcept {
	return (mods.bits & modifierBits) == (detail::commandModifier | 0x0001);
}

/// Whether the platform's command modifier, and no other, is held: Cmd on macOS, else Ctrl.
/// @param mods The modifiers.
/// @return true if it is.
constexpr bool commandOnly(Mods mods) noexcept { return (mods.bits & modifierBits) == detail::commandModifier; }

/// A chord as runs of a label: the modifier's glyph as an icon run, as the tools' glyphs (a text glyph would need
/// it in every app's font), then its text.
/// @param chord The chord (detail::chordOf()).
/// @param color Their colour; none: the label's.
/// @return The runs.
std::vector<TextRun> chordRuns(const detail::Chord& chord, std::optional<Color> color) {
	std::vector<TextRun> runs;
	if(!chord.glyph.empty()) {
		TextRun glyph;
		glyph.icon = std::string(chord.glyph);
		glyph.color = color;
		runs.push_back(std::move(glyph));
	}
	TextRun text;
	text.text = codepointsOf(chord.text);
	text.color = color;
	runs.push_back(std::move(text));
	return runs;
}

/// Whether the person is typing into a panel: a text field or an editor has the keys.
/// @param focused The focused panel, or nullptr.
/// @return true if it is.
bool typing(const Panel* focused) {
	return dynamic_cast<const TextArea*>(focused) || dynamic_cast<const TextEditor*>(focused);
}

/// The corner mark's hint: the note, then the chord that opens the strip, then ": tools".
/// @param note The note (Window::setToolNote()); empty: none.
/// @param shifted Whether the chord is Mod+Shift+T, as the app took Mod+T.
/// @return Its runs.
std::vector<TextRun> markHint(const std::string& note, bool shifted) {
	std::vector<TextRun> runs;
	if(!note.empty()) {
		TextRun text;
		text.text = codepointsOf(note + " · ");
		runs.push_back(std::move(text));
	}
	detail::Chord chord = detail::chordOf(shifted ? "Shift+T" : "T");
	chord.text += ": tools";
	std::ranges::move(chordRuns(chord, std::nullopt), std::back_inserter(runs));
	return runs;
}

/// Whether any of these owners holds something.
/// @param owned The owners (pointers, say).
/// @return true if one does.
template <typename... Owned> bool anyHeld(const Owned&... owned) noexcept { return (static_cast<bool>(owned) || ...); }

/// The tool whose button is under a point of the strip, if the strip is shown and there is one.
/// @tparam Box Window::Toolboxing, which is the window's own.
/// @param box The Toolbox's state.
/// @param point The point, in window pixels.
/// @return The tool, or none.
template <class Box> std::optional<Tool> toolAt(const Box& box, Vec2 point) {
	if(!box.strip || !box.stripArea.contains(point)) return std::nullopt;
	return box.strip->toolOf(box.strip->hitTest(point));
}

/// Keeps what a press on the strip or the corner mark began on, for its release, and where a drag may start.
/// @tparam Box Window::Toolboxing, which is the window's own.
/// @param box The Toolbox's state.
/// @param position Where the press is, in window pixels.
/// @param onMark Whether it is on the corner mark.
/// @param onTool The tool whose button it is on, if any.
template <class Box> void pressToolbox(Box& box, Vec2 position, bool onMark, std::optional<Tool> onTool) {
	box.pressed = true;
	box.pressedOnMark = onMark;
	box.pressedOn = onTool;
	box.dragFrom = box.strip && box.stripArea.contains(position) ? std::optional{position} : std::nullopt;
	box.dragStart = Vec2{box.stripArea.left, box.stripArea.top};
	box.dragged = false;
}

} // namespace

/* What it draws */

detail::Chord detail::chordOf(std::string_view letter, int command) {
	if(command == 0x0008) return {"command", std::string(letter), "Command " + std::string(letter)};
	return {{}, "Ctrl+" + std::string(letter), "Control " + std::string(letter)};
}

detail::ToolStrip::ToolStrip(const std::vector<Tool>& tools) : tools_(tools) {
	setColor(colors::white);
	setBorder(1.0f, colors::idle);
	setCornerRadii(CornerRadii::all(8.0f));
	setAccessibleRole("toolbar");
	setAccessibleLabel("Tools");
	for(const Tool tool : tools_) {
		const ToolKind& kind = kindOf(tool);
		auto& button = add<Label>();
		button.setAccessibleRole("radio");
		button.setAccessibleLabel(std::string(kind.name));
		button.setAccessibleDescription(detail::chordOf(kind.letter).spoken);
		button.setPadding(6.0f);
		button.setCornerRadii(CornerRadii::all(6.0f));
		button.setFitToText(true);
		button.setCursor(Cursor::Hand);
		buttons_.push_back(&button);
	}
}

Rect detail::ToolStrip::place(Vec2 window, std::optional<Vec2> at) {
	float x = padding, height = 0.0f;
	for(Label* button : buttons_) {
		const float width = std::ceil(button->measuredWidth(window.x));
		button->setPosition(px(x), px(padding));
		x += width + gap;
		height = std::max(height, std::ceil(button->measuredHeight(window.y)));
	}
	const Vec2 size{x - gap + padding, height + padding * 2.0f};
	setSize(px(size.x), px(size.y));
	const Vec2 room{std::max(window.x - size.x, 0.0f), std::max(window.y - detail::stripBottomGap - size.y, 0.0f)};
	const Vec2 share = at.value_or(Vec2{0.5f, 1.0f});
	const float left = std::round(room.x * std::clamp(share.x, 0.0f, 1.0f));
	const float top = std::round(room.y * std::clamp(share.y, 0.0f, 1.0f));
	return Rect{left, top, left + size.x, top + size.y};
}

void detail::ToolStrip::mark(Tool on) {
	for(std::size_t index = 0; index < buttons_.size(); ++index) {
		Label& button = *buttons_[index];
		const ToolKind& kind = kindOf(tools_[index]);
		const bool chosen = tools_[index] == on;
		button.setColor(chosen ? colors::accent : colors::transparent);
		button.setTextColor(chosen ? colors::white : ink);
		// The glyph is an icon run, as the chooser's arrow: a text glyph would need it in every app's font
		TextRun icon;
		icon.icon = std::string(kind.icon);
		TextRun name;
		name.text = codepointsOf(" " + std::string(kind.name) + " ");
		std::vector<TextRun> runs{std::move(icon), std::move(name)};
		std::ranges::move(
		    chordRuns(detail::chordOf(kind.letter), chosen ? colors::white.withAlpha(0.7f) : colors::muted),
		    std::back_inserter(runs));
		button.setRuns(std::move(runs));
		AccessibleState state;
		state.selected = chosen;
		button.setAccessibleState(state);
	}
}

std::optional<Tool> detail::ToolStrip::toolOf(const Panel* panel) const noexcept {
	for(; panel; panel = panel->parent())
		for(std::size_t index = 0; index < buttons_.size(); ++index)
			if(panel == buttons_[index]) return tools_[index];
	return std::nullopt;
}

const Label* detail::ToolStrip::buttonOf(Tool tool) const noexcept {
	const auto found = std::ranges::find(tools_, tool);
	if(found == tools_.end()) return nullptr;
	return buttons_[static_cast<std::size_t>(std::distance(tools_.begin(), found))];
}

/* The tool */

void Window::setTool(Tool tool) {
	if(tool == tool_ || !toolOffered(tool)) return;
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	Toolboxing& box = *toolbox_; // never goes before the window does
	const std::uint64_t pointing = std::exchange(box.pick, 0);
	tool_ = tool;
	endPointing(pointing);
	if(tool == Tool::Use) {
		box.dot.reset();
		box.hint.reset();
		box.overMark = false;
		showUseMark(); // a note, or the chord the app took, keeps it
	} else {
		becomeClay(tool);
	}
	if(box.strip) box.strip->mark(tool);
	requestLayout();
	updateCursor();
	const bool wasPicking = picking_ != nullptr;
	const bool wasSketching = sketching_ != nullptr;
	onToolChanged(tool);
	if(tool_ != tool) return;
	if(tool == Tool::Forms) { // its listener opened the choice: the tool has done its part
		setTool(Tool::Use);
		return;
	}
	// A pointing tool lasts as long as the pick (or, for Draw, the drawing) a listener started for it; with none, it
	// was nothing to point with
	if(!pointsAtAPart(tool)) return;
	if(picking_ && !wasPicking) box.pick = picking_->id;
	else if(sketching_ && !wasSketching) box.pick = sketching_->id;
	else setTool(Tool::Use);
}

void Window::toolPickEnded(std::uint64_t pick) {
	if(!toolbox_ || pick == 0 || toolbox_->pick != pick) return;
	toolbox_->pick = 0;
	setTool(Tool::Use);
}

void Window::endPointing(std::uint64_t pointing) {
	if(pointing == 0) return;
	if(picking_ && picking_->id == pointing) finishPick(nullptr);
	if(sketching_ && sketching_->id == pointing) finishSketch(std::nullopt);
}

void Window::setToolOffered(Tool tool, bool offered) {
	if(tool == Tool::Use || offered == toolOffered(tool)) return;
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	Toolboxing& box = *toolbox_;
	box.hidden = offered ? static_cast<std::uint16_t>(box.hidden & ~detail::toolBit(tool))
	                     : (box.hidden | detail::toolBit(tool));
	if(!offered && tool_ == tool) setTool(Tool::Use);
	if(box.open) buildToolStrip();
	requestLayout();
}

bool Window::toolOffered(Tool tool) const noexcept {
	const std::uint16_t hidden = toolbox_ ? toolbox_->hidden : detail::hiddenByDefault();
	return tool == Tool::Use || (hidden & detail::toolBit(tool)) == 0U;
}

/* The strip */

void Window::setToolboxOpen(bool open) {
	if(open == toolboxOpen()) return;
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	Toolboxing& box = *toolbox_;
	box.open = open;
	if(open) {
		buildToolStrip();
		if(box.keyTaken) { // the person found the chord that works: the corner mark has said what it had to
			box.keyTaken = false;
			showUseMark();
		}
	} else {
		box.strip.reset();
		box.stripArea = {};
		box.card.reset();
		box.keys.reset();
		box.overTool.reset();
		box.keysShown = false;
	}
	requestLayout();
	onToolboxToggled(open);
}

bool Window::toolboxOpen() const noexcept { return toolbox_ && toolbox_->open; }

Panel* Window::toolbox() const noexcept { return toolbox_ ? toolbox_->strip.get() : nullptr; }

Panel* Window::toolMark() const noexcept { return toolbox_ ? toolbox_->dot.get() : nullptr; }

void Window::buildToolStrip() {
	std::vector<Tool> tools;
	for(const detail::ToolKind& kind : detail::toolKinds)
		if(toolOffered(kind.tool)) tools.push_back(kind.tool);
	Toolboxing& box = *toolbox_;
	box.strip = std::make_unique<detail::ToolStrip>(tools);
	box.strip->attachTo(this);
	box.strip->mark(tool_);
}

void Window::layoutToolbox() {
	if(!toolbox_) return;
	Toolboxing& box = *toolbox_;
	box.stripArea = {};
	box.markArea = {};
	if(!pickLayerVisible_) return;
	const auto width = static_cast<float>(width_), height = static_cast<float>(height_);
	const Rect area{0.0f, 0.0f, width, height};
	const Vec2 size{width, height};
	if(box.strip) {
		box.stripArea = box.strip->place(size, box.place);
		box.strip->layout(box.stripArea, area, size, true);
		drawn_.push_back(box.strip.get());
		layoutToolCards();
	}
	if(!box.dot) return;
	const Rect dot{width - dotInset - dotSize, height - dotInset - dotSize, width - dotInset, height - dotInset};
	box.dot->setSize(px(dotSize), px(dotSize));
	box.dot->layout(dot, area, size, true);
	drawn_.push_back(box.dot.get());
	box.markArea = Rect{std::max(width - markReach, 0.0f), std::max(height - markReach, 0.0f), width, height};
	if(!box.overMark) return;
	if(!box.hint) {
		box.hint = std::make_unique<Label>();
		box.hint->attachTo(this);
		box.hint->setColor(ink);
		box.hint->setTextColor(colors::white);
		box.hint->setCornerRadii(CornerRadii::all(4.0f));
		box.hint->setPadding(4.0f);
		box.hint->setFitToText(true);
	}
	Label& hint = *box.hint;
	hint.setRuns(markHint(tool_ == Tool::Use ? box.note : std::string{}, tool_ == Tool::Use && box.keyTaken));
	const Vec2 hintSize{std::ceil(hint.measuredWidth(width)), std::ceil(hint.measuredHeight(height))};
	const float left = std::max(dot.left - dotInset - hintSize.x, 0.0f);
	const float top = std::max(height - dotInset - hintSize.y, 0.0f);
	hint.layout(Rect{left, top, left + hintSize.x, top + hintSize.y}, area, size, true);
	drawn_.push_back(&hint);
}

/* Its input */

bool Window::toolboxKey(const KeyEvent& event) {
	const bool press = event.action == Action::Press;
	if(toolbox_ && toolbox_->heldKey == event.key) {
		if(!press) { // the repeats and the release of a key it took
			if(event.action == Action::Release) toolbox_->heldKey.reset();
			takeKey();
			return true;
		}
		toolbox_->heldKey.reset(); // its release went elsewhere (a question came up meanwhile)
	}
	if(!press || !toolboxPress(event)) return false;
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>(); // made by what the press did, but to be sure
	toolbox_->heldKey = event.key;
	takeKey();
	return true;
}

void Window::becomeClay(Tool tool) {
	// The app is clay: what it showed under the pointer ends, and so does a drag under way
	cancelTimer(std::exchange(tooltipTimer_, 0));
	tooltipShown_ = false;
	if(Panel* const held = std::exchange(grabbed_, nullptr)) {    // the control being pressed hears the release
		const Vec2 at = held->toLocal(cursor_).value_or(cursor_); // in its layout space, as it hears the pointer
		held->mouseButtonEvent(MouseButtonEvent{MouseButton::Left, Action::Release, Mods{}, at});
	}
	setHovered(nullptr);
	Panel& dot = cornerMark(toolbox_->dot);
	dot.attachTo(this);
	dot.setAccessibleLabel(std::string(kindOf(tool).name) + " is on. " + detail::chordOf("T").spoken + ": tools");
	dot.setColor(colors::accent);
}

void Window::showUseMark() {
	if(!toolbox_ || tool_ != Tool::Use) return;
	Toolboxing& box = *toolbox_;
	if(box.note.empty() && !box.keyTaken) {
		box.dot.reset();
		box.hint.reset();
		box.overMark = false;
		requestLayout();
		return;
	}
	Panel& dot = cornerMark(box.dot);
	dot.attachTo(this);
	dot.setColor(colors::muted); // no tool is on: the mark only says where the Toolbox is
	const detail::Chord chord = detail::chordOf(box.keyTaken ? "Shift+T" : "T");
	dot.setAccessibleLabel((box.note.empty() ? std::string{} : box.note + ". ") + chord.spoken + ": tools");
	requestLayout();
}

bool Window::toolboxPress(const KeyEvent& event) {
	if(event.key == Key::T && commandShift(event.mods)) return toolboxShortcut();
	if(picking_ || sketching_ || choosing_) return false;
	if(event.key == Key::Escape) return (event.mods.bits & modifierBits) == 0 && toolboxEscape();
	if(!commandOnly(event.mods)) return false; // a bare letter is never the Toolbox's: typing never switches a tool
	if(toolboxOpen() && event.key == Key::Slash) {
		toolbox_->keysShown = !toolbox_->keysShown;
		requestLayout();
		return true;
	}
	if(toolboxOpen() && chooseToolByKey(event.key)) return true;
	if(event.key != Key::T || tool_ == Tool::Use) return false;
	setToolboxOpen(!toolboxOpen());
	return true;
}

bool Window::toolboxShortcut() {
	// With no tool on, the app hears it first: an app that binds it keeps it (toolboxAfterApp())
	if(tool_ == Tool::Use && !sculpting_ && !picking_ && !sketching_ && !choosing_) return false;
	setToolboxOpen(!toolboxOpen());
	return true;
}

bool Window::toolboxEscape() {
	// A drag or a stroke in Sculpt hears Escape first: it drops that, not the tool
	const bool underWay = sculpting_ && (sculpting_->pressed || sculpting_->erasing);
	if(underWay || (tool_ == Tool::Use && !toolboxOpen())) return false;
	if(tool_ != Tool::Use) setTool(Tool::Use);
	else setToolboxOpen(false);
	return true;
}

bool Window::chooseToolByKey(Key key) {
	// While the strip shows, its chords are its own, even with a text field's keys; but Mod+C copies there
	if(key == Key::C && typing(focused_)) return false;
	std::optional<Tool> chosen;
	for(const detail::ToolKind& kind : detail::toolKinds)
		if(kind.key == key && toolOffered(kind.tool)) {
			chosen = kind.tool;
			break;
		}
	if(!chosen) return false;
	setTool(*chosen);
	return true;
}

void Window::toolboxAfterApp(const KeyEvent& event) {
	if(event.key != Key::T || event.action != Action::Press) return;
	// Mod+Shift+T works even while typing, unless a binding of the app's keeps T; Mod+T is the text's then, as when a
	// pick or a choice is open
	const bool shortcut = !keyTaken_ && commandShift(event.mods);
	if(!shortcut && !commandOnly(event.mods)) return;
	if(keyTaken_ ? tool_ != Tool::Use : !shortcut && anyHeld(picking_, sketching_, choosing_, asking_)) return;
	if(!toolbox_) toolbox_ = std::make_unique<Toolboxing>();
	if(keyTaken_ || (!shortcut && typing(focused_))) { // the app's or the text's: the corner mark names the chord
		toolbox_->keyTaken = true;                     // that works, and opens it
		showUseMark();
		return;
	}
	toolbox_->heldKey = event.key; // its repeats and its release are the Toolbox's too
	takeKey();
	setToolboxOpen(!toolboxOpen());
}

bool Window::overToolbox(Vec2 point) const noexcept {
	if(!toolbox_) return false;
	return (toolbox_->strip && toolbox_->stripArea.contains(point)) ||
	       (toolbox_->dot && toolbox_->markArea.contains(point));
}

// A click acts when it ends where it began, from the person's own press: on a tool's button it chooses the tool, on
// the corner mark it opens or closes the strip. A press on either reaches nothing under it, and nor does its release
bool Window::toolboxButton(const MouseButtonEvent& event) {
	if(!toolbox_) return false;
	Toolboxing& box = *toolbox_;
	const bool over = overToolbox(event.position);
	const bool onMark = box.dot && box.markArea.contains(event.position);
	const std::optional<Tool> onTool = toolAt(box, event.position);
	if(event.button != MouseButton::Left) return over;
	if(event.action == Action::Press) {
		if(over) pressToolbox(box, event.position, onMark, onTool);
		return over;
	}
	if(event.action != Action::Release || !std::exchange(box.pressed, false)) return false;
	box.dragFrom.reset();
	if(std::exchange(box.dragged, false)) { // the strip was moved: no tool is chosen
		if(box.place) onToolboxMoved(*box.place);
		return true;
	}
	if(!routingOwnPress()) return true;
	if(box.pressedOnMark && onMark) setToolboxOpen(!box.open);
	else if(box.pressedOn && onTool == box.pressedOn) setTool(*box.pressedOn);
	return true;
}

void Window::toolboxPointerMoved(Vec2 position) {
	if(!toolbox_) return;
	Toolboxing& box = *toolbox_;
	if(dragToolbox(position)) return;
	const std::optional<Tool> overTool = toolAt(box, position);
	if(std::exchange(box.overTool, overTool) != overTool) requestLayout();
	if(!box.dot) return;
	const bool over = box.markArea.contains(position);
	if(std::exchange(box.overMark, over) != over) requestLayout();
}

} // namespace affresco
