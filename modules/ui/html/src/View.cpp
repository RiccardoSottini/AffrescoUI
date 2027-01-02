/// @file
/// html::View: a page kept up to date, and the person's input in it given to the window.

#include "affresco/html/View.hpp"

#include "affresco/html/PageReader.hpp"
#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Controls.hpp"
#include "affresco/render/Events.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/ListView.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/RichText.hpp"
#include "affresco/render/ScrollBar.hpp"
#include "affresco/render/TableView.hpp"
#include "affresco/render/Tabs.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"

#include <nlohmann/json.hpp>

#include "affresco/core/Utf8.hpp"
#include "window/Toolboxing.hpp"

#include "Css.hpp"
#include "Keys.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::html {

namespace {

using nlohmann::json; // what is read

/// The kinds of input as JSON names them.
constexpr std::array<std::pair<std::string_view, Input::Kind>, 14> kinds{{
    {"press", Input::Kind::Press},
    {"release", Input::Kind::Release},
    {"move", Input::Kind::Move},
    {"activate", Input::Kind::Activate},
    {"text", Input::Kind::Text},
    {"check", Input::Kind::Check},
    {"slide", Input::Kind::Slide},
    {"scroll", Input::Kind::Scroll},
    {"wheel", Input::Kind::Wheel},
    {"focus", Input::Kind::Focus},
    {"key", Input::Kind::Key},
    {"character", Input::Kind::Character},
    {"menu", Input::Kind::Menu},
    {"resize", Input::Kind::Resize},
}};

/// The bit of an input's modifiers for the command key of the person's own machine (decodeInput()).
constexpr int commandKey = 0x10;

/// The element with an id.
/// @param within Where to look.
/// @param id The id.
/// @return It, or nullptr.
Element* find(Element& within, std::uint64_t id) { // NOLINT(misc-no-recursion): the page's tree
	if(within.id == id) return &within;
	for(Element& child : within.children)
		if(Element* found = find(child, id)) return found;
	return nullptr;
}

/// The middle of a run of a label's text.
/// @param label The label.
/// @param index The run.
/// @return A small rectangle there, in window units.
Rect runRect(const Label& label, std::size_t index) {
	const TextLayout& laid = label.textLayout();
	const Rect& frame = label.frame();
	const float room = frame.height() - 2.0f * label.padding() - laid.height();
	const float over = label.verticalAlign() == Align::Center ? room / 2.0f
	                   : label.verticalAlign() == Align::End  ? room
	                                                          : 0.0f;
	const float left = frame.left + label.padding(), top = frame.top + label.padding() + over;
	for(const TextLayout::Line& line : laid.lines())
		for(std::size_t at = line.firstPiece; at < line.endPiece; ++at)
			if(const TextLayout::Piece& piece = laid.pieces()[at]; piece.run == index)
				return {left + piece.x, top + line.top, left + piece.x + piece.width, top + line.top + line.height};
	return frame;
}

/// Where a cell or a header of a table is.
/// @param table The table; may be null.
/// @param target The cell or the header.
/// @return Its rectangle, or nothing when the table has none there.
std::optional<Rect> tableRect(const TableView* table, const Target& target) {
	if(!table) return std::nullopt;
	if(target.kind == Target::Kind::Header)
		return target.index < table->columns().size() ? std::optional(table->headerRect(target.index)) : std::nullopt;
	if(target.index >= table->rowCount() || target.cell >= table->columns().size()) return std::nullopt;
	return table->cellRect(target.index, target.cell);
}

/// Where a target is in its window, before its panel's transform.
/// @param target The target.
/// @return Its rectangle.
Rect rectOf(const Target& target) {
	const Panel& panel = *target.panel;
	const auto* list = dynamic_cast<const ListView*>(&panel);
	const auto* tabs = dynamic_cast<const Tabs*>(&panel);
	const auto* label = dynamic_cast<const Label*>(&panel);
	switch(target.kind) {
	case Target::Kind::Row:
		if(list && target.index < list->rowCount()) return list->rowRect(target.index);
		break;
	case Target::Kind::Cell:
	case Target::Kind::Header:
		return tableRect(dynamic_cast<const TableView*>(&panel), target).value_or(panel.frame());
	case Target::Kind::Tab:
		if(tabs && target.index < tabs->tabs().size()) return tabs->tabRect(target.index);
		break;
	case Target::Kind::Run:
		return label ? runRect(*label, target.index) : panel.frame();
	case Target::Kind::Panel:
	case Target::Kind::Other:
		break;
	}
	return panel.frame();
}

/// Pixels a window scrolls for one step of the wheel.
constexpr float wheelStep = 24.0f;

/// A press in the middle of a target.
/// @param target The target.
/// @return It.
Input middleOf(const Target& target) {
	const Rect rect = rectOf(target);
	return {.kind = Input::Kind::Press, .x = rect.width() / 2.0f, .y = rect.height() / 2.0f};
}

/// A number a page sent, as a coordinate.
/// @param value The number.
/// @return It, within a million pixels; 0 when it isn't finite.
float coordinate(double value) {
	constexpr double farthest = 1.0e6;
	return std::isfinite(value) ? static_cast<float>(std::clamp(value, -farthest, farthest)) : 0.0f;
}

/// Presses a key and lets it go.
/// @param window The window.
/// @param event The key, pressed.
void strike(Window& window, KeyEvent event) {
	window.routeKey(event);
	if(event.action == Action::Repeat) return;
	event.action = Action::Release;
	window.routeKey(event);
}

/// The place in a text after some of its characters.
/// @param text The text.
/// @param count How many characters.
/// @return Its line and its column.
TextPosition positionAfter(std::u32string_view text, std::size_t count) {
	const std::u32string_view before = text.substr(0, count);
	const std::size_t line = before.rfind(U'\n');
	return {static_cast<std::size_t>(std::ranges::count(before, U'\n')),
	        line == std::u32string_view::npos ? count : count - line - 1};
}

/// Turns an editor's text into another by changing only what differs, as typing does: one step to undo.
/// @param window The window.
/// @param editor The editor, focused.
/// @param wanted The text.
void edit(Window& window, TextEditor& editor, const std::string& wanted) {
	const std::u32string before = detail::fromUtf8(editor.text()), after = detail::fromUtf8(wanted);
	const auto start = static_cast<std::size_t>(std::ranges::mismatch(before, after).in1 - before.begin());
	std::size_t end = 0; // how many characters are the same at the end
	while(end < std::min(before.size(), after.size()) - start &&
	      before[before.size() - 1 - end] == after[after.size() - 1 - end])
		++end;
	if(start == before.size() && start == after.size()) return;
	editor.selectRange(positionAfter(before, start), positionAfter(before, before.size() - end));
	const std::u32string_view typed = std::u32string_view(after).substr(start, after.size() - end - start);
	if(typed.empty()) strike(window, {.key = Key::Backspace, .mods = {}});
	else if(typed.size() == 1 && typed.front() != U'\n') window.routeChar({typed.front()});
	else window.routePaste(detail::toUtf8(typed));
}

/// Turns a field's text into another: a character typed or deleted at its end as such, else the whole at once.
/// @param window The window.
/// @param field The field, focused.
/// @param wanted The text.
void edit(Window& window, TextArea& field, const std::string& wanted) {
	const std::u32string before = field.codepoints(), after = detail::fromUtf8(wanted);
	if(before == after) return;
	if(after.size() == before.size() + 1 && after.starts_with(before)) return window.routeChar({after.back()});
	if(before.size() == after.size() + 1 && before.starts_with(after))
		return strike(window, {.key = Key::Backspace, .mods = {}});
	static_cast<void>(setAccessibleValue(window, field, wanted));
}

/// The kind of input a word names.
/// @param word The word.
/// @return It, or nothing.
std::optional<Input::Kind> kindOf(std::string_view word) {
	for(const auto& [name, kind] : kinds)
		if(name == word) return kind;
	return std::nullopt;
}

/// Reads a member of an input that is a number.
/// @param object The input.
/// @param name The member.
/// @param value Set to it, if it is there.
/// @return false when it is there and isn't a finite number.
bool readNumber(const json& object, const char* name, double& value) {
	const auto found = object.find(name);
	if(found == object.end()) return true;
	if(!found->is_number()) return false;
	value = found->get<double>();
	return std::isfinite(value);
}

/// Reads a member of an input that is a text.
/// @param object The input.
/// @param name The member.
/// @param value Set to it, if it is there.
/// @return false when it is there and isn't a text.
bool readText(const json& object, const char* name, std::string& value) {
	const auto found = object.find(name);
	if(found == object.end()) return true;
	if(!found->is_string()) return false;
	value = found->get<std::string>();
	return true;
}

/// Reads the numbers of an input: where it is, its button and modifier keys, and what it selects.
/// @param object The input.
/// @param input Set to them.
/// @return false when one isn't a number, or is none a page sends.
bool readNumbers(const json& object, Input& input) {
	double x = 0.0, y = 0.0, button = 0.0, mods = 0.0, start = -1.0, end = -1.0;
	const auto wanted = std::to_array<std::pair<const char*, double*>>({{"x", &x},
	                                                                    {"y", &y},
	                                                                    {"button", &button},
	                                                                    {"mods", &mods},
	                                                                    {"number", &input.number},
	                                                                    {"start", &start},
	                                                                    {"end", &end}});
	if(!std::ranges::all_of(wanted, [&](const auto& one) { return readNumber(object, one.first, *one.second); }))
		return false;
	if(button < 0.0 || button > 2.0 || mods < 0.0 || mods > 31.0) return false;
	input.x = coordinate(x);
	input.y = coordinate(y);
	input.button = static_cast<int>(button);
	input.mods = static_cast<int>(mods);
	if((input.mods & commandKey) != 0) input.mods = (input.mods & ~commandKey) | detail::commandModifier;
	constexpr double longest = inputBytesAtMost;
	input.start = static_cast<int>(std::clamp(start, -1.0, longest));
	input.end = static_cast<int>(std::clamp(end, -1.0, longest));
	return true;
}

} // namespace

std::optional<Input> decodeInput(std::string_view text) {
	if(text.size() > inputBytesAtMost) return std::nullopt;
	const json object = json::parse(text, nullptr, false);
	if(!object.is_object()) return std::nullopt;
	const auto name = object.find("kind"), id = object.find("id");
	if(name == object.end() || !name->is_string()) return std::nullopt;
	const std::optional<Input::Kind> kind = kindOf(name->get_ref<const std::string&>());
	if(!kind || (id != object.end() && !id->is_number_unsigned())) return std::nullopt;
	Input input{.kind = *kind, .id = id != object.end() ? id->get<std::uint64_t>() : 0};
	if(!readNumbers(object, input) || !readText(object, "key", input.key) || !readText(object, "text", input.text))
		return std::nullopt;
	const auto repeated = object.find("repeated");
	input.repeated = repeated != object.end() && repeated->is_boolean() && repeated->get<bool>();
	return input;
}

/// What a view keeps.
struct View::State {
	/// What a view of a window starts with.
	/// @param shown The window.
	explicit State(Window& shown) : window(shown), reader(shown) {}

	Window& window;            ///< The window.
	PageReader reader;         ///< Reads it.
	Page page;                 ///< See page().
	std::uint64_t pressed = 0; ///< The element a button of the pointer is down on; 0 for none.

	/// Notes what the page already shows, so that only what the window makes of it differently is sent back.
	/// @param id The element.
	/// @param key The attribute.
	/// @param value Its value there.
	void shows(std::uint64_t id, Attribute key, std::string value) {
		if(Element* element = find(page.root, id); element && element->attributes.find(key))
			element->attributes.set(key, std::move(value));
	}
	/// The place of an input in the window.
	/// @param target What it is on.
	/// @param input The input.
	/// @param inside Whether to keep it inside the target.
	/// @return It, in window units.
	[[nodiscard]] static Vec2 placeOf(const Target& target, const Input& input, bool inside);
	/// Gives the window a press or a release of the pointer.
	/// @param target What it is on.
	/// @param input The input.
	void button(const Target& target, const Input& input);
	/// Presses a target that was pressed without a place.
	/// @param target The target.
	/// @return Whether it could be.
	bool activate(const Target& target);
	/// Gives a field its new text.
	/// @param target The field.
	/// @param input The input.
	/// @return Whether it is one that can be typed in.
	bool write(const Target& target, const Input& input);
	/// Switches a checkbox or a switch to what the page shows.
	/// @param target The control.
	/// @param input The input.
	/// @return Whether it is one.
	bool check(const Target& target, const Input& input);
	/// Asks for the menu of a target: a press of the second button.
	/// @param target The target.
	/// @param input The input.
	void menu(const Target& target, const Input& input);
	/// Moves a slider.
	/// @param target The slider.
	/// @param input The input.
	/// @return Whether it is one.
	bool slide(const Target& target, const Input& input);
	/// Scrolls a panel to where the page is scrolled.
	/// @param target The panel.
	/// @param input The input.
	void scroll(const Target& target, const Input& input);
	/// Gives the window a key.
	/// @param input The input.
	/// @return Whether the browser should leave it alone.
	bool key(const Input& input);
	/// Gives the window what is about an element.
	/// @param target The element.
	/// @param input The input.
	/// @return Whether it reached something.
	bool onTarget(const Target& target, const Input& input);
};

Vec2 View::State::placeOf(const Target& target, const Input& input, bool inside) {
	const Rect rect = rectOf(target);
	Vec2 at{input.x, input.y};
	const bool run = target.kind == Target::Kind::Run; // its lines break elsewhere in the browser: its first one, then
	if(run) at = {rect.width() / 2.0f, rect.height() / 2.0f};
	const auto within = [](float value, float size) {
		return std::clamp(value, std::min(0.5f, size / 2.0f), std::max(size - 0.5f, size / 2.0f));
	};
	if(inside) at = {within(at.x, rect.width()), within(at.y, rect.height())};
	return target.panel->worldTransform().apply({rect.left + at.x, rect.top + at.y});
}

void View::State::button(const Target& target, const Input& input) {
	constexpr std::array<MouseButton, 3> buttons{MouseButton::Left, MouseButton::Right, MouseButton::Middle};
	const bool down = input.kind == Input::Kind::Press;
	const Vec2 at = placeOf(target, input, down);
	pressed = down ? input.id : 0;
	window.routeMouseMove(at);
	window.routeMouseButton({buttons.at(static_cast<std::size_t>(std::clamp(input.button, 0, 2))),
	                         down ? Action::Press : Action::Release, Mods{input.mods}, at});
}

bool View::State::activate(const Target& target) {
	Panel& panel = *target.panel;
	const auto* list = dynamic_cast<const ListView*>(&panel);
	if(target.kind == Target::Kind::Panel) {
		if(performAccessibleAction(window, panel, AccessibleAction::Press)) return true;
	} else if(list && target.kind == Target::Kind::Row && target.index < list->rowCount()) {
		const AccessiblePart part{.item = list->model()->item(list->itemAt(target.index)).id};
		return performAccessibleAction(window, panel, part, AccessibleAction::Press);
	}
	// What says no role is pressed where it is, as with the pointer
	Input press = middleOf(target);
	button(target, press);
	press.kind = Input::Kind::Release;
	button(target, press);
	return true;
}

bool View::State::write(const Target& target, const Input& input) {
	auto* field = dynamic_cast<TextArea*>(target.panel);
	auto* editor = dynamic_cast<TextEditor*>(target.panel);
	if(editor && editor->readOnly()) return false;
	if(window.focusedPanel() != target.panel) window.setFocus(target.panel);
	if(window.focusedPanel() != target.panel) return false; // it takes none, or sent it elsewhere
	if(!field && !editor) {
		window.routePaste(input.text);
		return true;
	}
	shows(input.id, Attribute::Value,
	      field && field->secret() ? std::string(detail::fromUtf8(input.text).size(), '*') : input.text);
	if(field) edit(window, *field, input.text);
	else edit(window, *editor, input.text);
	return true;
}

bool View::State::slide(const Target& target, const Input& input) {
	const auto* slider = dynamic_cast<const Slider*>(target.panel);
	if(!slider || !std::isfinite(input.number)) return false;
	shows(input.id, Attribute::Value, css::number(input.number));
	const double span = slider->maximum() - slider->minimum();
	const double at = span > 0.0 ? std::clamp((input.number - slider->minimum()) / span, 0.0, 1.0) : 0.0;
	// A press where that value is: what the app hears is what it hears from the pointer
	const Rect& frame = slider->frame();
	Input press{.kind = Input::Kind::Press,
	            .id = input.id,
	            .x = static_cast<float>(at) * frame.width(),
	            .y = frame.height() / 2.0f,
	            .mods = input.mods};
	button(target, press);
	press.kind = Input::Kind::Release;
	button(target, press);
	return true;
}

void View::State::scroll(const Target& target, const Input& input) {
	Panel& panel = *target.panel;
	const auto offset = [&panel](ScrollBar::Axis axis) -> std::optional<float> {
		const std::optional<ScrollBar> bar = panel.scrollBar(axis);
		return bar ? std::optional(bar->offset) : std::nullopt;
	};
	const std::optional<float> x = offset(ScrollBar::Axis::Horizontal), y = offset(ScrollBar::Axis::Vertical);
	if(x) shows(input.id, Attribute::ScrollLeft, css::number(input.x));
	if(y) shows(input.id, Attribute::ScrollTop, css::number(input.y));
	const Vec2 by{x ? input.x - *x : 0.0f, y ? input.y - *y : 0.0f};
	if(by.x == 0.0f && by.y == 0.0f) return;
	if(panel.isScrollable()) panel.scrollBy(by);
	else // a widget that scrolls what it draws itself takes the wheel
		window.routeScroll({{-by.x / wheelStep, -by.y / wheelStep}, placeOf(target, middleOf(target), true)});
}

bool View::State::key(const Input& input) {
	const Key key = keyOf(input.key);
	if(key == Key::Unknown) return false;
	const Target target = input.start >= 0 ? reader.target(input.id) : Target{};
	if(auto* editor = dynamic_cast<TextEditor*>(target.panel)) { // the engine edits where the page's caret is
		const std::u32string text = detail::fromUtf8(editor->text());
		const auto place = [&text](int at) {
			return positionAfter(text, std::min(static_cast<std::size_t>(std::max(at, 0)), text.size()));
		};
		editor->selectRange(place(input.start), place(input.end));
	}
	const Panel* focused = window.focusedPanel();
	strike(window, {.key = key, .action = input.repeated ? Action::Repeat : Action::Press, .mods = Mods{input.mods}});
	return key != Key::Tab || window.focusedPanel() != focused;
}

bool View::State::check(const Target& target, const Input& input) {
	const auto* toggle = dynamic_cast<const Toggle*>(target.panel);
	if(!toggle) return false;
	shows(input.id, Attribute::Checked, input.number != 0.0 ? "true" : "false");
	return toggle->isChecked() == (input.number != 0.0) || activate(target);
}

void View::State::menu(const Target& target, const Input& input) {
	Input press = input;
	press.button = 1;
	press.kind = Input::Kind::Press;
	button(target, press);
	press.kind = Input::Kind::Release;
	button(target, press);
}

bool View::State::onTarget(const Target& target, const Input& input) {
	switch(input.kind) {
	case Input::Kind::Press:
	case Input::Kind::Release:
		button(target, input);
		return true;
	case Input::Kind::Move:
		window.routeMouseMove(placeOf(target, input, pressed == 0));
		return true;
	case Input::Kind::Activate:
		return activate(target);
	case Input::Kind::Text:
		return write(target, input);
	case Input::Kind::Check:
		return check(target, input);
	case Input::Kind::Slide:
		return slide(target, input);
	case Input::Kind::Scroll:
		scroll(target, input);
		return true;
	case Input::Kind::Wheel:
		window.routeScroll({{-input.x / wheelStep, -input.y / wheelStep}, placeOf(target, middleOf(target), true)});
		return true;
	case Input::Kind::Focus:
		page.focus = input.id;
		if(window.focusedPanel() != target.panel) window.setFocus(target.panel);
		return true;
	case Input::Kind::Menu:
		menu(target, input);
		return true;
	default: // a key, a character and a size are the page's, not a part's: View::input
		return false;
	}
}

View::View(Window& window) : state_(std::make_unique<State>(window)) {}

View::~View() = default;

const Page& View::page() const noexcept { return state_->page; }

std::vector<Patch> View::changes() {
	Page now = state_->reader.read();
	if(state_->page.root.id == 0) state_->page.root.id = now.root.id; // the first time: everything is new
	std::vector<Patch> patches = difference(state_->page, now);
	state_->page = std::move(now);
	return patches;
}

bool View::input(const Input& input) {
	State& state = *state_;
	Window& window = state.window;
	if(input.kind == Input::Kind::Key) return state.key(input);
	if(input.kind == Input::Kind::Character) {
		for(const char32_t character : detail::fromUtf8(input.text)) window.routeChar({character});
		return !input.text.empty();
	}
	if(input.kind == Input::Kind::Resize) {
		constexpr float smallest = 1.0f, largest = 16384.0f;
		window.setSize(static_cast<int>(std::clamp(input.x, smallest, largest)),
		               static_cast<int>(std::clamp(input.y, smallest, largest)));
		return true;
	}
	const Target target = state.reader.target(input.id);
	return target.panel && state.onTarget(target, input);
}

} // namespace affresco::html
