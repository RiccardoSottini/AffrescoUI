#pragma once

/// @file
/// html::Element, html::Page and html::Patch: a window as the elements of a web page, and what changed between two
/// of them. Data, never HTML text: names come from the enums here, styles from numbers, and an app's own strings only
/// ever fill a text or an attribute that holds plain text.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {
class Bitmap;
} // namespace affresco

namespace affresco::html {

/// The tags an element can have.
enum class Tag : std::uint8_t {
	Division,   ///< div: a box.
	Span,       ///< span: a box inside a button or a line of text.
	Button,     ///< button.
	Input,      ///< input: a line of text, a checkbox, a slider (Attribute::Type).
	TextArea,   ///< textarea: text of several lines.
	Heading,    ///< h2.
	List,       ///< ul.
	ListItem,   ///< li.
	Navigation, ///< nav.
	Main,       ///< main.
	Table,      ///< table.
	Row,        ///< tr.
	HeaderCell, ///< th.
	Cell,       ///< td.
	Dialog,     ///< dialog, open.
	Canvas,     ///< canvas: a picture (Attribute::Image).
	Drawing,    ///< svg: what a part draws, as shapes.
	Path,       ///< path, in a Drawing.
	Rectangle,  ///< rect, in a Drawing.
	Text,       ///< text, in a Drawing.
};

/// The attributes an element can have.
enum class Attribute : std::uint8_t {
	Role,            ///< role: one of ARIA's.
	Type,            ///< type of an input.
	Name,            ///< aria-label.
	Description,     ///< aria-description.
	Title,           ///< title: the tooltip.
	Placeholder,     ///< placeholder.
	Value,           ///< The value of an input or a textarea, now.
	Checked,         ///< Whether a checkbox is on, now: "true" or "false".
	Minimum,         ///< min of a slider.
	Maximum,         ///< max of a slider.
	Step,            ///< step of a slider.
	MaximumLength,   ///< maxlength.
	ReadOnly,        ///< readonly.
	InputMode,       ///< inputmode: which on-screen keyboard.
	SpellCheck,      ///< spellcheck.
	Direction,       ///< dir.
	TabIndex,        ///< tabindex.
	Hidden,          ///< aria-hidden.
	Expanded,        ///< aria-expanded.
	Selected,        ///< aria-selected.
	Pressed,         ///< aria-pressed.
	Disabled,        ///< aria-disabled.
	Live,            ///< aria-live.
	Level,           ///< aria-level.
	Sort,            ///< aria-sort.
	Multiselectable, ///< aria-multiselectable.
	Position,        ///< aria-posinset.
	SetSize,         ///< aria-setsize.
	Open,            ///< open, of a dialog.
	Address,         ///< href: only a static file's, of a web address (webAddress()).
	Image,           ///< The picture a canvas shows: Bitmap::id() (Page::images).
	ScrollLeft,      ///< How far it is scrolled, now.
	ScrollTop,       ///< How far it is scrolled, now.
	Link,            ///< Which link of a label it is: its run's number, for the event (never an address).
	Part,            ///< What part of the engine it stands for, for the applier: "text", "island", "item" or "press".
	PathData,        ///< d of a path.
	X,               ///< x of a shape.
	Y,               ///< y of a shape.
	Width,           ///< width of a shape.
	Height,          ///< height of a shape.
	RadiusX,         ///< rx of a rect.
	Fill,            ///< fill of a shape.
	FillRule,        ///< fill-rule of a path.
	Stroke,          ///< stroke of a shape.
	StrokeWidth,     ///< stroke-width.
	StrokeJoin,      ///< stroke-linejoin.
	StrokeCap,       ///< stroke-linecap.
	StrokeDash,      ///< stroke-dasharray.
	StrokeMiter,     ///< stroke-miterlimit.
	Transform,       ///< transform of a shape.
};

/// The CSS properties an element can have. Their values are written by this module from numbers, colours and its own
/// words.
enum class Style : std::uint8_t {
	Position,        ///< position.
	Left,            ///< left.
	Top,             ///< top.
	Width,           ///< width.
	Height,          ///< height.
	MinimumWidth,    ///< min-width.
	MinimumHeight,   ///< min-height.
	Display,         ///< display.
	Direction,       ///< flex-direction.
	MarginLeft,      ///< margin-left.
	MarginTop,       ///< margin-top.
	MarginRight,     ///< margin-right.
	PaddingLeft,     ///< padding-left.
	PaddingTop,      ///< padding-top.
	PaddingRight,    ///< padding-right.
	PaddingBottom,   ///< padding-bottom.
	OverflowX,       ///< overflow-x.
	OverflowY,       ///< overflow-y.
	Background,      ///< background-color.
	BackgroundImage, ///< background-image: a gradient, never a url().
	Radius,          ///< border-radius.
	Shadow,          ///< box-shadow: the border and the shadow.
	Backdrop,        ///< backdrop-filter.
	Opacity,         ///< opacity.
	Transform,       ///< transform.
	Color,           ///< color.
	Font,            ///< font-family: names this module made (FontFace::name).
	FontSize,        ///< font-size.
	FontWeight,      ///< font-weight.
	Stroke,          ///< -webkit-text-stroke-width: what makes a bold text thicker.
	FontStyle,       ///< font-style.
	LineHeight,      ///< line-height.
	LetterSpacing,   ///< letter-spacing.
	TextAlign,       ///< text-align.
	TextShadow,      ///< text-shadow.
	Decoration,      ///< text-decoration-line.
	WhiteSpace,      ///< white-space.
	Cursor,          ///< cursor.
	Clip,            ///< clip-path: a path() of numbers.
	UserSelect,      ///< user-select.
	On,              ///< --on: a checkbox's or a slider's colour when on, or before the knob.
	Off,             ///< --off: when off, or after the knob.
	Knob,            ///< --knob: its knob's colour.
	Mark,            ///< --mark: the colour of what is selected in a field, or of the placeholder.
};

/// An element's name for a tag.
/// @param tag The tag.
/// @return Its name in HTML or SVG.
[[nodiscard]] std::string_view name(Tag tag) noexcept;
/// An attribute's name.
/// @param attribute The attribute.
/// @return Its name in HTML, ARIA or SVG; for those a page can't hold (Image, Link, Part, ScrollLeft, ScrollTop), a
/// name that only the applier reads.
[[nodiscard]] std::string_view name(Attribute attribute) noexcept;
/// A property's name.
/// @param style The property.
/// @return Its name in CSS.
[[nodiscard]] std::string_view name(Style style) noexcept;

/// The values an element has, by key: few, so a sorted list.
/// @tparam Key Attribute or Style.
template <typename Key> class Values {
public:
	/// A key and its value.
	using Entry = std::pair<Key, std::string>;

	/// Gives a key a value, over the one it had.
	/// @param key The key.
	/// @param value The value.
	void set(Key key, std::string value) {
		const auto at = std::ranges::lower_bound(entries_, key, {}, &Entry::first);
		if(at != entries_.end() && at->first == key) at->second = std::move(value);
		else entries_.insert(at, {key, std::move(value)});
	}
	/// Takes a key out; nothing if it has no value.
	/// @param key The key.
	void erase(Key key) {
		std::erase_if(entries_, [key](const Entry& entry) { return entry.first == key; });
	}
	/// A key's value.
	/// @param key The key.
	/// @return It, or nullptr.
	[[nodiscard]] const std::string* find(Key key) const noexcept {
		const auto at = std::ranges::lower_bound(entries_, key, {}, &Entry::first);
		return at != entries_.end() && at->first == key ? &at->second : nullptr;
	}
	/// Every key with a value, in the order of the enum.
	/// @return They.
	[[nodiscard]] const std::vector<Entry>& entries() const noexcept { return entries_; }

	/// Equal when they have the same keys and values.
	bool operator==(const Values&) const = default;

private:
	std::vector<Entry> entries_; ///< See entries().
};

/// One element of a page.
struct Element {
	std::uint64_t id = 0;            ///< Stays the same while the part it shows lives; no two of a page are the same.
	Tag tag = Tag::Division;         ///< Its tag.
	std::string text{};              ///< Its text, UTF-8; an element with a text has no children.
	Values<Attribute> attributes{};  ///< Its attributes.
	Values<Style> styles{};          ///< Its styles.
	std::vector<Element> children{}; ///< The elements inside it, back to front.

	/// Equal when every field is, children included.
	bool operator==(const Element&) const = default;
};

/// A font file a page's text is drawn with.
struct FontFace {
	std::string name; ///< The name styles give it, made from the file: the same font has it in every page.
	std::span<const unsigned char> bytes;    ///< The file; it lives as long as the window's fonts do.
	std::vector<std::uint32_t> characters{}; ///< The characters the page writes in it, sorted (a static file's subset).
};

/// A window, as elements.
struct Page {
	Element root;                                      ///< The window: the tree, then what is drawn over it.
	std::uint64_t focus = 0;                           ///< The element with the keyboard focus; 0 for none.
	std::vector<FontFace> fonts;                       ///< The fonts its styles name.
	std::vector<std::shared_ptr<const Bitmap>> images; ///< The pictures its canvases show.
};

/// One change that turns a page into another.
struct Patch {
	/// What it does.
	enum class Kind : std::uint8_t {
		Remove,    ///< Take @ref id out, with what is in it.
		Add,       ///< Put @ref element in @ref parent, before @ref before (0: last).
		Move,      ///< Put @ref id, already in @ref parent, before @ref before (0: last).
		Text,      ///< Give @ref id the text @ref value.
		Attribute, ///< Give @ref id the attribute @ref attribute, or take it away (@ref gone).
		Style,     ///< Give @ref id the style @ref style, or take it away (@ref gone).
		Focus,     ///< Give the keyboard focus to @ref id (0: to nothing).
	};

	Kind kind = Kind::Text;                            ///< What it does.
	std::uint64_t id = 0;                              ///< The element.
	std::uint64_t parent = 0;                          ///< See Kind::Add.
	std::uint64_t before = 0;                          ///< See Kind::Add.
	html::Attribute attribute = html::Attribute::Role; ///< See Kind::Attribute.
	html::Style style = html::Style::Position;         ///< See Kind::Style.
	bool gone = false;                                 ///< The attribute or the style is taken away.
	std::string value{};                               ///< The text, or the new value.
	Element element{};                                 ///< See Kind::Add.

	/// Equal when every field is.
	bool operator==(const Patch&) const = default;
};

/// The changes that turn a page into another, to apply in order: removals first, then each element's own changes and
/// its children's. A row taken out of a list is one patch, whatever comes after it.
/// @param before The page shown.
/// @param after The page wanted; its root has the same id.
/// @return The changes; empty when they are the same.
[[nodiscard]] std::vector<Patch> difference(const Page& before, const Page& after);

/// Applies changes to a page, as the applier in the browser does (tests).
/// @param page The page, changed in place; its fonts and images stay.
/// @param patches The changes.
/// @throws std::invalid_argument If one names an element the page doesn't have, or adds one it has.
void apply(Page& page, const std::vector<Patch>& patches);

/// Writes changes as a JSON text for the applier (web/view.js): an array of arrays, each a word and what it needs.
/// - ["remove", id], ["move", parent, id, before], ["text", id, text], ["focus", id];
/// - ["attribute", id, name, value or null], ["style", id, name, value or null];
/// - ["add", parent, before, [id, tag, attributes, styles, text or children]].
/// @param patches The changes.
/// @return The JSON.
[[nodiscard]] std::string encode(const std::vector<Patch>& patches);
/// Writes an element with what is in it, as "add" holds it: a whole page, for an applier that starts or starts again.
/// @param element The element.
/// @return The JSON.
[[nodiscard]] std::string encode(const Element& element);

/// Whether an address may be a link of a page: http or https with a host, no user name before it, no spaces or control
/// characters, at most 2,048 bytes; as the format's `openUrl` step accepts.
/// @param address The address.
/// @return true if so.
[[nodiscard]] bool isWebAddress(std::string_view address);

} // namespace affresco::html
