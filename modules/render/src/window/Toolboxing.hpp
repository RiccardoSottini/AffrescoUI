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
	bool offered = true;       ///< Whether it is offered until a host says otherwise (Window::setToolOffered()).
};

/// Every tool, in the strip's order.
inline constexpr std::array<ToolKind, 10> toolKinds{{{Tool::Use, "Use", "mouse-pointer-2", Key::V, "V"},
                                                     {Tool::Ask, "Ask", "sparkles", Key::A, "A"},
                                                     {Tool::Sculpt, "Sculpt", "move", Key::S, "S"},
                                                     {Tool::Wire, "Wire", "spline", Key::W, "W"},
                                                     {Tool::Lens, "Lens", "eye", Key::L, "L"},
                                                     {Tool::Forms, "Forms", "monitor-smartphone", Key::F, "F", false},
                                                     {Tool::Cut, "Cut out", "scissors", Key::C, "C", false},
                                                     {Tool::Layers, "Layers", "layers", Key::Y, "Y", false},
                                                     {Tool::Draw, "Draw", "pencil-line", Key::D, "D", false},
                                                     {Tool::Style, "Style", "palette", Key::P, "P", false}}};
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

	/// Sizes the strip and places its buttons, for the bottom of a window, in the middle; the window lays it out next.
	/// @param window The window's size.
	/// @return Where the strip goes, in window coordinates.
	Rect place(Vec2 window);
	/// Shows which tool is on.
	/// @param on The tool.
	void mark(Tool on);
	/// The tool a panel's button is, or holds the panel.
	/// @param panel The panel, or nullptr.
	/// @return The tool, or nothing.
	[[nodiscard]] std::optional<Tool> toolOf(const Panel* panel) const noexcept;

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
	std::uint64_t pick = 0;                           ///< The pick (or drawing) a pointing tool points with, or 0.
	Rect stripArea{};                                 ///< Where the strip was laid out; empty while closed.
	Rect markArea{};                                  ///< Where the corner mark and its hover area were laid out.
	std::unique_ptr<detail::ToolStrip> strip{};       ///< The strip, while open.
	std::unique_ptr<Panel> dot{};                     ///< The corner mark, while a tool other than Use is on.
	std::unique_ptr<Label> hint{};                    ///< "⌘T: tools" (chordOf()), while the pointer is over the mark.
};

} // namespace affresco
