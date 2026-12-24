#pragma once

/// @file
/// Window::Choosing: the choice Window::choose() runs, and detail::ChooseStrip, what it draws above everything a
/// screen draws but the question confirm() asks; Window::Marking, the mark Window::showMark() draws.

#include "affresco/render/Label.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace affresco {

namespace detail {

/// What a choice draws: a highlight over the part of the window it is about, and a strip by it holding the options,
/// the chips and the caption. It knows texts and icons, nothing of what they choose. The window lays it out after
/// the tree and draws it; only the choice's own input handling hits it. Main thread only.
class ChooseStrip final : public Panel {
public:
	/// Which of the strip's parts holds the keyboard.
	static constexpr int onOptions = -1;

	/// Makes the layer and its parts.
	/// @param options What the choice offers.
	explicit ChooseStrip(ChooseOptions options);

	/// Places the parts over a window; the window lays the layer out next (Window::layoutChoice()).
	/// @param area The part of the window the choice is about.
	/// @param window The window's size.
	void place(const Rect& area, Vec2 window);
	/// Shows what is chosen, and where the keyboard is; under it all, the chosen option's note, else the caption.
	/// @param option The option chosen.
	/// @param chips Each chip's choice.
	/// @param focus onOptions, or the chip holding the keyboard.
	void mark(std::size_t option, const std::vector<std::size_t>& chips, int focus);

	/// The option a panel is or is inside.
	/// @param panel The panel, or nullptr.
	/// @return Its index, or nothing.
	[[nodiscard]] std::optional<std::size_t> optionOf(const Panel* panel) const noexcept;
	/// The chip a panel is or is inside.
	/// @param panel The panel, or nullptr.
	/// @return Its index, or nothing.
	[[nodiscard]] std::optional<std::size_t> chipOf(const Panel* panel) const noexcept;
	/// What a click on a panel is on: an option or a chip, the outside of the strip (the layer itself), or nothing
	/// (the strip between its items).
	/// @param panel The panel hit, or nullptr.
	/// @return The option's or chip's panel, the layer, or nullptr.
	[[nodiscard]] const Panel* target(const Panel* panel) const noexcept;

	/// The highlight, for tests.
	[[nodiscard]] const Panel& highlight() const noexcept { return *highlight_; }
	/// The strip, for tests.
	[[nodiscard]] const Panel& strip() const noexcept { return *strip_; }

private:
	/// Places a row of labels from a point, each sized to its text.
	/// @param labels The labels.
	/// @param left Where the first starts.
	/// @param top Where they start.
	/// @param window The window's size, to measure them in.
	/// @return The row's width and height.
	static Vec2 placeRow(const std::vector<Label*>& labels, float left, float top, Vec2 window);

	ChooseOptions options_;           ///< What it shows (the area aside).
	Panel* highlight_ = nullptr;      ///< The tint and outline over the area; a child, never null.
	Panel* strip_ = nullptr;          ///< The strip; a child, never null.
	Panel* row_ = nullptr;            ///< The options' list; a child of the strip, never null.
	std::vector<Label*> optionItems_; ///< The options, in order; children of row_.
	std::vector<Label*> chipItems_;   ///< The chips, in order; children of the strip.
	Label* caption_ = nullptr;        ///< The caption; a child of the strip, never null.
};

} // namespace detail

/// The choice open: what it offers, what is chosen so far, where the keyboard is, the press on its way and what it
/// draws. Main thread only.
struct Window::Choosing {
	std::uint64_t id = 0;                       ///< See Window::choose().
	Rect area{};                                ///< See ChooseOptions::area.
	std::size_t count = 0;                      ///< The number of options.
	std::vector<std::size_t> choices{};         ///< Each chip's number of choices.
	std::function<void(ChooseResult)> done{};   ///< Gets what was chosen.
	std::function<void(std::size_t)> marked{};  ///< See ChooseOptions::marked.
	std::size_t option = 0;                     ///< The option chosen now.
	std::vector<std::size_t> chips{};           ///< Each chip's choice now.
	int focus = detail::ChooseStrip::onOptions; ///< Where the keyboard is: the options, or a chip.
	std::optional<Key> pressedKey{};            ///< Enter or Escape, pressed while it is open, until let go.
	const Panel* pressedOn = nullptr;           ///< The option or chip a left press began on, or the layer itself.
	std::unique_ptr<detail::ChooseStrip> layer; ///< What it draws.
};

/// The mark shown: where, what it calls, and the press on its way. Main thread only.
struct Window::Marking {
	std::uint64_t id = 0;                             ///< See Window::showMark().
	Rect area{};                                      ///< See AreaMark::area.
	std::shared_ptr<std::function<void()>> clicked{}; ///< See Window::showMark(); shared with deferred calls.
	bool pressed = false;                             ///< A left press began on it, and was not let go yet.
	std::unique_ptr<Label> label;                     ///< What it draws.
};

} // namespace affresco
