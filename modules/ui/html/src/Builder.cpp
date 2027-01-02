/// @file
/// html::Builder: ids, fonts, the look and the meaning of a panel, and where its children go.

#include "Builder.hpp"

#include "affresco/core/Sha256.hpp"
#include "affresco/render/Accessibility.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Controls.hpp"
#include "affresco/render/ImageView.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/ListView.hpp"
#include "affresco/render/PathView.hpp"
#include "affresco/render/Stack.hpp"
#include "affresco/render/Tabs.hpp"
#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"

#include "Css.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace affresco::html {

namespace {

/// The name of a font's family in a page: the same wherever the font is the same, so that a page made by one program
/// can be carried on by another.
/// @param file The font's file.
/// @return "affresco-" and twelve digits, from the file's size and its start, where a font keeps the checksums of the
/// rest.
std::string familyOf(std::span<const unsigned char> file) {
	constexpr std::size_t start = 4096, digits = 12;
	sha256::Hasher hasher;
	hasher.update(std::to_string(file.size()) + ":");
	hasher.update({reinterpret_cast<const char*>(file.data()), std::min(file.size(), start)});
	return "affresco-" + hasher.hex().substr(0, digits);
}

/// How a container's children are placed.
enum class Flow : std::uint8_t {
	Free,   ///< Each at its place in the container.
	Row,    ///< Side by side, each at its distance from the one before.
	Column, ///< One below the other, each at its distance from the one before.
};

/// ARIA's roles a page may have: a role of an app is one of these, or left out.
constexpr std::array<std::string_view, 48> knownRoles{
    "alert",    "alertdialog",   "application", "article", "banner",     "button",   "cell",    "checkbox",
    "combobox", "complementary", "contentinfo", "dialog",  "document",   "feed",     "figure",  "form",
    "grid",     "gridcell",      "group",       "heading", "img",        "link",     "list",    "listbox",
    "listitem", "log",           "main",        "menu",    "menubar",    "menuitem", "meter",   "navigation",
    "note",     "option",        "progressbar", "radio",   "radiogroup", "region",   "search",  "separator",
    "status",   "switch",        "tab",         "tablist", "tabpanel",   "toolbar",  "tooltip", "treeitem"};

/// The roles whose elements are pressed.
constexpr std::array<std::string_view, 9> pressedRoles{"button", "checkbox", "link", "menuitem", "option",
                                                       "radio",  "switch",   "tab",  "treeitem"};

/// The font units per em of a font file's first font.
/// @param file The file.
/// @return They, or 1000 when the file can't be read.
unsigned unitsPerEm(std::span<const unsigned char> file) {
	const auto read = [file](std::size_t at, std::size_t bytes) {
		std::size_t value = 0;
		for(std::size_t i = 0; i < bytes; ++i) value = value << 8U | (at + i < file.size() ? file[at + i] : 0U);
		return value;
	};
	constexpr std::size_t collection = 0x74746366; // "ttcf"
	constexpr std::size_t head = 0x68656164;       // "head"
	const std::size_t start = read(0, 4) == collection ? read(12, 4) : 0;
	const std::size_t tables = read(start + 4, 2);
	for(std::size_t i = 0; i < tables; ++i) {
		const std::size_t entry = start + 12 + 16 * i;
		if(read(entry, 4) != head) continue;
		const std::size_t units = read(read(entry + 8, 4) + 18, 2);
		return units ? static_cast<unsigned>(units) : 1000U;
	}
	return 1000U;
}

/// Whether anything inside a panel is pressed or typed in, so that a button can't hold it.
/// @param panel The panel.
/// @return true if so.
bool holdsControls(const Panel& panel) { // NOLINT(misc-no-recursion): the panel tree
	return std::ranges::any_of(panel.children(), [](const auto& child) {
		if(!child->isVisible() || child->isOverlay()) return false;
		return std::ranges::contains(pressedRoles, accessibleRole(*child)) || child->textEntry() != TextEntry::None ||
		       dynamic_cast<const Slider*>(child.get()) || dynamic_cast<const ListView*>(child.get()) ||
		       holdsControls(*child);
	});
}

/// Whether a panel is one of the page's own controls: a field, a box to tick, a slider.
/// @param panel The panel.
/// @return true if so.
bool isInput(const Panel& panel) {
	return dynamic_cast<const TextArea*>(&panel) || dynamic_cast<const Toggle*>(&panel) ||
	       dynamic_cast<const Slider*>(&panel);
}

/// The tag of a panel by its role.
/// @param panel The panel.
/// @param inside Whether only spans may be here.
/// @return It.
Tag tagOf(const Panel& panel, bool inside) {
	if(inside) return Tag::Span;
	if(isInput(panel)) return Tag::Input;
	if(isTextField(panel)) return Tag::TextArea;
	const std::string& role = panel.accessibleRole();
	if(role == "button") return holdsControls(panel) ? Tag::Division : Tag::Button;
	if(role == "listitem")
		return panel.parent() && panel.parent()->accessibleRole() == "list" ? Tag::ListItem : Tag::Division;
	static constexpr std::array<std::pair<std::string_view, Tag>, 5> tags{{{"heading", Tag::Heading},
	                                                                       {"list", Tag::List},
	                                                                       {"navigation", Tag::Navigation},
	                                                                       {"main", Tag::Main},
	                                                                       {"dialog", Tag::Dialog}}};
	for(const auto& [name, tag] : tags)
		if(name == role) return tag;
	return Tag::Division;
}

/// Whether the tag says the role by itself.
/// @param tag The tag.
/// @param role The role.
/// @return true if so.
bool saysRole(Tag tag, std::string_view role) {
	switch(tag) {
	case Tag::Button:
		return role == "button";
	case Tag::Heading:
		return role == "heading";
	case Tag::ListItem:
		return role == "listitem";
	case Tag::Navigation:
		return role == "navigation";
	case Tag::Main:
		return role == "main";
	case Tag::Dialog:
		return role == "dialog";
	case Tag::Input:
	case Tag::TextArea:
		return role == "textbox" || role == "checkbox" || role == "slider";
	default:
		return false; // a list too: without its marks, one browser forgets that it is one
	}
}

/// A cursor's name in CSS.
/// @param cursor The cursor.
/// @return It, or nothing for the arrow.
std::string_view cursorName(Cursor cursor) {
	switch(cursor) {
	case Cursor::Hand:
		return "pointer";
	case Cursor::IBeam:
		return "text";
	case Cursor::ResizeHorizontal:
		return "ew-resize";
	case Cursor::ResizeVertical:
		return "ns-resize";
	case Cursor::Crosshair:
		return "crosshair";
	case Cursor::Arrow:
		break;
	}
	return {};
}

/// The children of a panel the page shows in it: visible ones, in its flow.
/// @param panel The panel.
/// @return They.
std::vector<const Panel*> shownChildren(const Panel& panel) {
	std::vector<const Panel*> shown;
	for(const auto& child : panel.children())
		if(child->isVisible() && !child->isOverlay() && !child->isTucked()) shown.push_back(child.get());
	return shown;
}

/// How a panel's children are placed: in the flow for a row or a column whose children follow each other from its
/// start, so that a text that turns out wider or longer in the browser pushes what follows it; else each at its place.
/// @param panel The panel.
/// @param shown Its children.
/// @return The flow.
Flow flowOf(const Panel& panel, const std::vector<const Panel*>& shown) {
	const auto* stack = dynamic_cast<const Stack*>(&panel);
	if(!stack || shown.empty()) return Flow::Free;
	const bool row = stack->direction() == Direction::Row;
	float reached = -std::numeric_limits<float>::infinity();
	for(const Panel* child : shown) {
		const float start = row ? child->frame().left : child->frame().top;
		if(start < reached - 0.5f || child->isTransformed()) return Flow::Free; // wrapped, or right to left
		reached = start + (row ? child->frame().width() : child->frame().height());
	}
	return row ? Flow::Row : Flow::Column;
}

/// Sets a length unless it is nothing.
/// @param element The element.
/// @param style Which.
/// @param value The length.
void setLength(Element& element, Style style, float value) {
	if(std::abs(value) >= 0.005f) element.styles.set(style, css::px(value));
}

/// Where a panel's content starts: a scrolled panel's children are placed as when it isn't scrolled.
/// @param panel The panel.
/// @return The place, in window units.
Vec2 contentStart(const Panel& panel) {
	const Vec2 corner{panel.frame().left, panel.frame().top};
	if(!panel.isScrollable()) return corner;
	const std::optional<ScrollBar> down = panel.scrollBar(ScrollBar::Axis::Vertical);
	const std::optional<ScrollBar> across = panel.scrollBar(ScrollBar::Axis::Horizontal);
	return {corner.x - (across ? across->offset : 0.0f), corner.y - (down ? down->offset : 0.0f)};
}

/// Whether an element can hold others: a field of the page can't, and a text is all there is in its element.
/// @param element The element, filled.
/// @return true if so.
bool holdsOthers(const Element& element) {
	return element.text.empty() && element.tag != Tag::Input && element.tag != Tag::TextArea;
}

/// Places a child in the flow, by its distance from the one before.
/// @param element Its element.
/// @param at Where it is in its parent.
/// @param flow How the children flow: a row or a column.
/// @param reached Where the one before ends.
/// @return Where it ends.
float placeAfter(Element& element, const Rect& at, Flow flow, float reached) {
	const bool row = flow == Flow::Row;
	setLength(element, Style::MarginLeft, row ? at.left - reached : at.left);
	setLength(element, Style::MarginTop, row ? at.top : at.top - reached);
	return row ? at.right : at.bottom;
}

/// Whether a child is inside its parent, give or take half a pixel.
/// @param size The parent's size.
/// @param child The child, from the parent's corner.
/// @return true if so.
bool holds(Vec2 size, const Rect& child) {
	constexpr float give = 0.5f;
	return child.left >= -give && child.top >= -give && child.right <= size.x + give && child.bottom <= size.y + give;
}

} // namespace

Builder::Builder(Window& window, Ids& ids, Page& page) : window_(window), ids_(ids), page_(page) {}

std::uint64_t Builder::id(PartKey key, const Target& target) {
	while(true) {
		const auto [at, isNew] = ids_.given.try_emplace(key, ids_.next);
		if(isNew) ++ids_.next;
		if(targets_.try_emplace(at->second, target).second) return at->second;
		key.cell += std::uint64_t{1} << 32U;
	}
}

std::uint64_t Builder::idOf(const Panel* panel) const {
	const auto at = ids_.given.find(PartKey{.panel = panel});
	return panel && at != ids_.given.end() && targets_.contains(at->second) ? at->second : 0;
}

Element Builder::part(Tag tag, const Panel& panel, Target::Kind kind, std::size_t index, std::size_t cell) {
	const Target target{changeable(panel), kind, index, cell};
	return {.id = id({&panel, kind, index, cell}, target), .tag = tag};
}

const FontStyles& Builder::styles(const Font& font) {
	const auto [at, isNew] = fonts_.try_emplace(font.id());
	FontStyles& made = at->second;
	if(!isNew) return made;
	float size = 0.0f;
	for(const Font::FaceSource& face : font.faceSources()) {
		if(face.color) continue; // the system's own emoji
		if(size == 0.0f) size = face.scale * static_cast<float>(unitsPerEm(face.bytes));
		std::string& name = ids_.faces[face.bytes.data()];
		if(name.empty()) name = familyOf(face.bytes);
		if(!std::ranges::contains(page_.fonts, name, &FontFace::name)) page_.fonts.push_back({name, face.bytes, {}});
		made.families += name + ", ";
	}
	made.families += "system-ui, sans-serif";
	made.size = css::px(size > 0.0f ? size : font.pixelHeight());
	made.line = css::px(font.lineHeight());
	return made;
}

const FontStyles& Builder::setFont(Element& element, const Font& font, const Font* base) {
	const FontStyles& made = styles(font);
	if(base && base->id() == font.id()) return made;
	element.styles.set(Style::Font, made.families);
	element.styles.set(Style::FontSize, made.size);
	element.styles.set(Style::LineHeight, made.line);
	const FontStyle style = font.style();
	if(style.bold || (base && base->style().bold)) {
		element.styles.set(Style::FontWeight, style.bold ? "700" : "400");
		// The browser's own bold is thinner than the window's, and as narrow as the text that isn't
		element.styles.set(Style::Stroke, style.bold ? std::string(css::boldShare) : "0");
		element.styles.set(Style::LetterSpacing, style.bold ? std::string(css::boldShare) : "normal");
	}
	if(style.italic || (base && base->style().italic))
		element.styles.set(Style::FontStyle, style.italic ? "italic" : "normal");
	return made;
}

void Builder::write(const Font& font, std::u32string_view text) {
	if(!ids_.characters) return;
	written_[styles(font).families].insert(text.begin(), text.end());
}

std::unordered_map<std::uint64_t, Target> Builder::finish() {
	for(FontFace& face : page_.fonts) {
		std::unordered_set<char32_t>
		    written; // in any font that has the file: it isn't known which file has a character
		for(const auto& [families, characters] : written_)
			if(families.contains(face.name + ",")) written.insert(characters.begin(), characters.end());
		face.characters.assign(written.begin(), written.end());
		std::ranges::sort(face.characters);
	}
	return std::move(targets_);
}

std::string Builder::picture(const std::shared_ptr<const Bitmap>& bitmap) {
	if(pictures_.insert(bitmap->id()).second) page_.images.push_back(bitmap);
	return std::to_string(bitmap->id());
}

void Builder::look(const Panel& panel, Element& element) {
	Values<Style>& styles = element.styles;
	if(panel.color().a > 0.0f) styles.set(Style::Background, css::color(panel.color()));
	if(panel.gradient()) styles.set(Style::BackgroundImage, css::gradient(*panel.gradient()));
	if(!panel.cornerRadii().isSquare()) styles.set(Style::Radius, css::radius(panel.cornerRadii()));
	std::string shadows;
	if(panel.borderWidth() > 0.0f) shadows = css::innerBorder(panel.borderWidth(), panel.borderColor());
	if(panel.shadow().isVisible()) shadows += (shadows.empty() ? "" : ", ") + css::shadow(panel.shadow());
	if(!shadows.empty()) styles.set(Style::Shadow, std::move(shadows));
	if(const Backdrop* backdrop = panel.backdrop())
		styles.set(Style::Backdrop,
		           "blur(" + css::px(backdrop->blur / 2.0f) + ") saturate(" + css::number(backdrop->saturation) + ")");
	if(panel.drawnOpacity() < 1.0f) styles.set(Style::Opacity, css::number(panel.drawnOpacity()));
	if(const std::string_view cursor = cursorName(panel.cursor()); !cursor.empty())
		styles.set(Style::Cursor, std::string(cursor));
}

void Builder::meaning(const Panel& panel, Element& element) {
	Values<Attribute>& attributes = element.attributes;
	const std::string role = accessibleRole(panel);
	if(role != "text" && !saysRole(element.tag, role) && std::ranges::contains(knownRoles, role))
		attributes.set(Attribute::Role, role);
	const bool pressed = std::ranges::contains(pressedRoles, role);
	if(pressed && element.tag != Tag::Button && element.tag != Tag::Input) attributes.set(Attribute::TabIndex, "0");
	if(!panel.accessibleLabel().empty()) attributes.set(Attribute::Name, panel.accessibleLabel());
	else if(pressed && !panel.tooltip().empty()) attributes.set(Attribute::Name, accessibleName(panel));
	if(!panel.accessibleDescription().empty()) attributes.set(Attribute::Description, panel.accessibleDescription());
	if(!panel.tooltip().empty()) attributes.set(Attribute::Title, panel.tooltip());
	states(panel.accessibleState(), role, attributes);
}

void Builder::states(const AccessibleState& state, std::string_view role, Values<Attribute>& attributes) {
	const auto word = [](bool yes) { return std::string(yes ? "true" : "false"); };
	if(state.expanded) attributes.set(Attribute::Expanded, word(*state.expanded));
	if(state.selected)
		attributes.set(role == "button" ? Attribute::Pressed : Attribute::Selected, word(*state.selected));
	if(state.disabled) attributes.set(Attribute::Disabled, "true");
	if(state.live != LiveRegion::Off)
		attributes.set(Attribute::Live, state.live == LiveRegion::Polite ? "polite" : "assertive");
}

void Builder::placeAt(Element& element, const Rect& frame) {
	element.styles.set(Style::Position, "absolute");
	// Even at the start: without a place, an element is where the flow would have it, which a button centres
	element.styles.set(Style::Left, css::px(frame.left));
	element.styles.set(Style::Top, css::px(frame.top));
}

Element Builder::panel(const Panel& panel, bool inside) { // NOLINT(misc-no-recursion): the panel tree
	Element element = part(tagOf(panel, inside), panel, Target::Kind::Panel, 0);
	if(element.tag == Tag::Dialog) element.attributes.set(Attribute::Open, "");
	meaning(panel, element);
	look(panel, element);
	if(panel.isTransformed())
		element.styles.set(Style::Transform,
		                   css::matrix(panel.localTransform(), {panel.frame().left, panel.frame().top}));
	// As wide and as tall as the engine made it; a container that fits its children may grow with them
	const auto* stack = dynamic_cast<const Stack*>(&panel);
	const bool wide = stack && stack->fitsWidth(), tall = stack && stack->fitsHeight();
	element.styles.set(wide ? Style::MinimumWidth : Style::Width, css::px(panel.frame().width()));
	element.styles.set(tall ? Style::MinimumHeight : Style::Height, css::px(panel.frame().height()));

	const bool spans = inside || element.tag == Tag::Button || element.tag == Tag::Heading;
	const bool drawn = contents(panel, element);
	if(holdsOthers(element)) children(panel, element, spans);
	if(drawn) drawOver(panel, element);
	return element;
}

bool Builder::contents(const Panel& panel, Element& element) {
	const PartReport how = report(panel);
	if(how.fidelity == Fidelity::Drawn || how.fidelity == Fidelity::Boxed) return fillDrawn(panel, element, how);
	if(const auto* field = dynamic_cast<const TextArea*>(&panel)) fill(*field, element);
	else if(const auto* label = dynamic_cast<const Label*>(&panel)) fill(*label, element);
	else if(const auto* toggle = dynamic_cast<const Toggle*>(&panel)) fill(*toggle, element);
	else if(const auto* slider = dynamic_cast<const Slider*>(&panel)) fill(*slider, element);
	else if(const auto* image = dynamic_cast<const ImageView*>(&panel)) fill(*image, element);
	else if(const auto* path = dynamic_cast<const PathView*>(&panel)) fill(*path, element);
	else if(const auto* editor = dynamic_cast<const TextEditor*>(&panel)) fill(*editor, element);
	else if(const auto* tabs = dynamic_cast<const Tabs*>(&panel)) fill(*tabs, element);
	else if(const auto* list = dynamic_cast<const ListView*>(&panel)) fill(*list, element);
	else if(!dynamic_cast<const Stack*>(&panel) && typeid(panel) != typeid(Panel) && typeid(panel) != typeid(Grid))
		draw(panel, element);
	return false;
}

void Builder::children(const Panel& panel, Element& element, bool inside) { // NOLINT(misc-no-recursion): the panel tree
	const std::vector<const Panel*> shown = shownChildren(panel);
	const Flow flow = element.children.empty() ? flowOf(panel, shown) : Flow::Free;
	if(flow != Flow::Free) {
		element.styles.set(Style::Display, "flex");
		if(flow == Flow::Column) element.styles.set(Style::Direction, "column");
	}
	const Vec2 start = contentStart(panel);
	const Vec2 size{panel.frame().width(), panel.frame().height()};
	Vec2 end{};
	float reached = 0.0f;
	bool spills = false;
	for(const Panel* child : shown) {
		Element made = this->panel(*child, inside);
		const Rect at{child->frame().left - start.x, child->frame().top - start.y, child->frame().right - start.x,
		              child->frame().bottom - start.y};
		if(flow == Flow::Free) placeAt(made, at);
		else reached = placeAfter(made, at, flow, reached);
		end = {std::max(end.x, at.right), std::max(end.y, at.bottom)};
		spills = spills || !holds(size, at);
		const bool alone = !holdsOthers(made);
		element.children.push_back(std::move(made));
		if(alone) over(*child, element, start, inside);
	}
	if(panel.isScrollable()) return scrolling(panel, element, end, flow != Flow::Free);
	if(!spills || panel.overflows()) return;
	element.styles.set(Style::OverflowX, "hidden");
	element.styles.set(Style::OverflowY, "hidden");
}

void Builder::over(const Panel& panel, Element& element, Vec2 start, bool inside) { // NOLINT(misc-no-recursion)
	for(const Panel* child : shownChildren(panel)) {
		Element part = this->panel(*child, inside);
		placeAt(part, {child->frame().left - start.x, child->frame().top - start.y, 0.0f, 0.0f});
		const bool alone = !holdsOthers(part);
		element.children.push_back(std::move(part));
		if(alone) over(*child, element, start, inside);
	}
}

void Builder::scrolling(const Panel& panel, Element& element, Vec2 end, bool flows) {
	const std::optional<ScrollBar> down = panel.scrollBar(ScrollBar::Axis::Vertical);
	const std::optional<ScrollBar> across = panel.scrollBar(ScrollBar::Axis::Horizontal);
	element.styles.set(Style::OverflowX, across ? "auto" : "hidden");
	element.styles.set(Style::OverflowY, down ? "auto" : "hidden");
	if(across) element.attributes.set(Attribute::ScrollLeft, css::number(across->offset));
	if(down) element.attributes.set(Attribute::ScrollTop, css::number(down->offset));
	// The room after the last child: a padding in the flow, else an empty box at the content's end
	const Vec2 content{across ? across->content : 0.0f, down ? down->content : 0.0f};
	const Vec2 room{content.x - end.x, content.y - end.y};
	if(room.x < 0.5f && room.y < 0.5f) return;
	if(flows) {
		if(room.x >= 0.5f) setLength(element, Style::PaddingRight, room.x);
		if(room.y >= 0.5f) setLength(element, Style::PaddingBottom, room.y);
		return;
	}
	element.children.push_back(contentEnd(panel, element.tag == Tag::List ? Tag::ListItem : Tag::Span, content));
}

Element Builder::contentEnd(const Panel& panel, Tag tag, Vec2 end) {
	constexpr std::size_t which = 1'000'000; // no part of a panel is numbered so
	Element last = part(tag, panel, Target::Kind::Other, which);
	last.attributes.set(Attribute::Hidden, "true");
	placeAt(last, {std::max(0.0f, end.x - 1.0f), std::max(0.0f, end.y - 1.0f), 0.0f, 0.0f});
	last.styles.set(Style::Width, "1px");
	last.styles.set(Style::Height, "1px");
	return last;
}

} // namespace affresco::html
