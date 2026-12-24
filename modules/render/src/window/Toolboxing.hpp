#pragma once

/// @file
/// Window::Toolboxing: the Toolbox's state (Window::setToolboxOpen()), and detail::ToolStrip, the strip it draws
/// above everything a screen draws but the question confirm() asks.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace detail {

/// The platform's command modifier, "Mod", as a bit of Mods::bits: Super (Cmd) on macOS, Control elsewhere. The
/// Toolbox's keys are it and a letter: Mod+T, then Mod+L.
#ifdef __APPLE__
inline constexpr int commandModifier = 0x0008;
#else
inline constexpr int commandModifier = 0x0002;
#endif

/// The room between the strip, where it goes by default, and the window's bottom edge.
inline constexpr float stripBottomGap = 12.0f;

/// A key pressed with the command modifier, as the Toolbox shows it and a screen reader says it (chordOf()).
struct Chord {
	std::string_view glyph{}; ///< The modifier's glyph, an icon in the window's fonts drawn before text ("command",
	                          ///< ⌘), or empty when text names the modifier.
	std::string text{};       ///< What is shown as text: "L" after ⌘, "Ctrl+L" with no glyph.
	std::string spoken{};     ///< What a screen reader says: "Command L", "Control L".
};

/// How a key pressed with the command modifier is shown and said: "⌘L" and "Command L" for Super (macOS), "Ctrl+L"
/// and "Control L" for Control. The strip, the corner mark and their accessibility labels all use it.
/// @param letter The key, as the strip shows it ("L").
/// @param command The modifier, a bit of Mods::bits: 0x0008 (Super) for macOS's, any other for Control.
/// @return Its chord.
Chord chordOf(std::string_view letter, int command = commandModifier);

/// A tool the strip knows: its name, its glyph and the key that chooses it, with the command modifier.
struct ToolKind {
	Tool tool = Tool::Use;     ///< The tool.
	std::string_view name{};   ///< What the strip calls it.
	std::string_view icon{};   ///< Its glyph's name in the window's fonts (Label::setIcon()).
	Key key = Key::Unknown;    ///< The key that chooses it with Mod while the strip shows.
	std::string_view letter{}; ///< That key, as the strip shows it after the modifier (chordOf()).
	std::string_view about{};  ///< One line on what it does, for the hover card on its button.
	bool offered = true;       ///< Whether it is offered until a host says otherwise (Window::setToolOffered()).
};

/// Every tool, in the strip's order.
inline constexpr std::array<ToolKind, 8> toolKinds{
    {{Tool::Use, "Use", "mouse-pointer-2", Key::V, "V", "The app as it is: your pointer and keys go to it."},
	 {Tool::Ask, "Ask", "sparkles", Key::A, "A", "Point at a part to ask the assistant about it; Shift adds more."},
	 {Tool::Sculpt, "Sculpt", "move", Key::S, "S", "Move, resize or remove a part: each change is one revision."},
	 {Tool::Lens, "Lens", "eye", Key::L, "L", "Point at a collection to see it another way, for you alone."},
	 {Tool::Forms, "Forms", "monitor-smartphone", Key::F, "F", "Show the app in another of its forms, for you alone.",
	  false},
	 {Tool::Cut, "Cut out", "scissors", Key::C, "C", "Point at a part to open it in a window of its own.", false},
	 {Tool::Draw, "Draw", "pencil-line", Key::D, "D", "Draw marks over the app to show the assistant what you mean.",
	  false},
	 {Tool::Style, "Style", "palette", Key::P, "P", "Point at a part to change its look: one revision.", false}}};
static_assert(toolKinds.size() <= 16, "the hidden tools are a 16-bit mask (toolBit())");

/// The bit of a tool in Window::Toolboxing::hidden.
/// @param tool The tool.
/// @return It.
constexpr std::uint16_t toolBit(Tool tool) noexcept {
	return static_cast<std::uint16_t>(1U << static_cast<unsigned>(std::to_underlying(tool)));
}

/// The tools not offered until a host offers them (ToolKind::offered), a bit each.
/// @return Their bits.
constexpr std::uint16_t hiddenByDefault() noexcept {
	std::uint16_t bits = 0;
	for(const ToolKind& kind : toolKinds)
		if(!kind.offered) bits = static_cast<std::uint16_t>(bits | toolBit(kind.tool));
	return bits;
}

/// What the Toolbox draws when it is open: a row of buttons, one per tool offered, each with its chord, the tool on
/// marked. It knows the tools, nothing of what they do. The window lays it out after the tree and draws it; only the
/// window's own input handling hits it. Main thread only.
class ToolStrip final : public Panel {
public:
	/// Makes the strip and its buttons.
	/// @param tools The tools offered, in order.
	explicit ToolStrip(const std::vector<Tool>& tools);

	/// Sizes the strip and places its buttons, for the bottom of a window, in the middle, or where the person put it;
	/// the window lays it out next.
	/// @param window The window's size.
	/// @param at Where the person put it (Window::setToolboxPlace()): 0 to 1 across the room left on each axis; none:
	/// the bottom's middle.
	/// @return Where the strip goes, in window coordinates.
	Rect place(Vec2 window, std::optional<Vec2> at);
	/// Shows which tool is on.
	/// @param on The tool.
	void mark(Tool on);
	/// The tool a panel's button is, or holds the panel.
	/// @param panel The panel, or nullptr.
	/// @return The tool, or nothing.
	[[nodiscard]] std::optional<Tool> toolOf(const Panel* panel) const noexcept;
	/// The button of a tool.
	/// @param tool The tool.
	/// @return It, or nullptr if the strip doesn't offer the tool.
	[[nodiscard]] const Label* buttonOf(Tool tool) const noexcept;

private:
	std::vector<Label*> buttons_; ///< The buttons, in order; children.
	std::vector<Tool> tools_;     ///< Each button's tool.
};

} // namespace detail

/// The Toolbox: which tools are offered, whether the strip shows, the press and the key on their way, the pick a
/// pointing tool runs, and what it draws. Made when first needed. Main thread only.
struct Window::Toolboxing {
	std::uint16_t hidden = detail::hiddenByDefault(); ///< A bit per tool not offered (detail::toolBit()).
	bool open = false;                                ///< See Window::toolboxOpen().
	std::optional<Key> heldKey{};                     ///< A key the Toolbox took on its press, until let go.
	bool pressed = false;                             ///< A left press began on the strip or the mark, not let go yet.
	std::optional<Tool> pressedOn{};                  ///< The tool's button that press began on, if any.
	bool pressedOnMark = false;                       ///< Whether that press began on the corner mark.
	bool overMark = false;                            ///< The pointer is over the corner mark: its hint shows.
	bool keyTaken = false;  ///< The app (or a text field) took Mod+T: the hints name Mod+Shift+T until the strip opens.
	bool keysShown = false; ///< The line of every chord shows above the strip (Mod+/ while it is open).
	std::optional<Tool> overTool{}; ///< The tool's button under the pointer: its hover card shows.
	std::optional<Vec2> place{};    ///< Where the person put the strip (Window::setToolboxPlace()); none: the default.
	std::optional<Vec2> dragFrom{}; ///< Where a press on the strip began, while it may become a drag.
	Vec2 dragStart{};               ///< The strip's top-left when that press began.
	bool dragged = false;           ///< That press moved the strip: its release chooses nothing.
	std::string note{};             ///< What the corner mark says with Tool::Use on (Window::setToolNote()).
	std::uint64_t pick = 0;         ///< The pick (or drawing) a pointing tool points with, or 0.
	Rect stripArea{};               ///< Where the strip was laid out; empty while closed.
	Rect markArea{};                ///< Where the corner mark and its hover area were laid out.
	std::unique_ptr<detail::ToolStrip> strip{}; ///< The strip, while open.
	std::unique_ptr<Panel> dot{};               ///< The corner mark, while a tool other than Use is on.
	std::unique_ptr<Label> hint{};              ///< "⌘T: tools" (chordOf()), while the pointer is over the mark.
	std::unique_ptr<Label> card{};              ///< The hover card of the button under the pointer.
	std::unique_ptr<Label> keys{};              ///< The line of every chord (keysShown).
};

} // namespace affresco
