#pragma once

/// @file
/// The Layers panel: a host screen (layers.screen.json or .lisp) in a window of its own beside the app's, with a row
/// per layer, top first (its eye, name, who, count, overlaps, and why it can't hide), solo, the fade slider, Accept
/// and Reject for a proposal, "Keep it this way", Show all and Explode. Every row is a list item with its actions,
/// for the keyboard and screen readers. It also keeps the marks the app's window draws (affresco::LayerMarks): the
/// corner mark while the view isn't main's head, and an outline over each overlap while the panel is open.

#include "Layers.hpp"

#include <affresco/affresco.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace host {

/// The space left between the app's window and the panel's, in window units.
inline constexpr float layersPanelGap = 8.0f;

/// Where the panel's window goes: to the right of the app's, or to its left when the display has no room there.
/// @param main Where the app's window is, in screen units.
/// @param mainSize The app's window's size.
/// @param panelSize The panel's window's size.
/// @param workArea The display's work area (affresco::Window::workArea()); std::nullopt: to the right.
/// @return Where the panel's window goes, in screen units.
[[nodiscard]] affresco::Vec2 layersPanelPlace(affresco::Vec2 main, affresco::Vec2 mainSize, affresco::Vec2 panelSize,
                                              std::optional<affresco::Vec2> workArea) noexcept;

/// What the corner mark says of a view: how many layers it hides and how many proposals it shows.
/// @param view The view.
/// @return "2 layers hidden", "1 proposal shown", both, "A layer fades"; empty for main's head.
[[nodiscard]] std::string layersCornerWords(const affresco::LayerView& view);

/// One app's Layers panel; made and owned by its Layers.
class LayersWindow {
public:
	/// Makes the panel, closed, and shows the corner mark if the view already isn't main's head; a press on the mark
	/// opens the panel.
	/// @param layers The app's layers, which its rows change; must outlive this.
	/// @param link What the layers work with; must outlive this.
	LayersWindow(Layers& layers, const Layers::Link& link);
	/// Closes the panel, destroys its window and takes the marks away.
	~LayersWindow();
	LayersWindow(const LayersWindow&) = delete;            ///< It owns a window.
	LayersWindow& operator=(const LayersWindow&) = delete; ///< It owns a window.

	/// Opens the panel beside the app's window (layersPanelPlace()), sharing its context, or brings it forward.
	/// @return false if it couldn't be opened (no screen file, or one that can't be read or built).
	bool open();
	/// Closes the panel: its window hides, kept for the next open(), and the overlaps' outlines go.
	void close();
	/// Tells whether the panel is open.
	/// @return true if it is.
	[[nodiscard]] bool isOpen() const noexcept;
	/// The panel's screen, once it has been opened; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Screen* opened() const noexcept;
	/// The panel's window, once it has been opened; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Window* window() const noexcept { return window_; }
	/// Lists the app's layers again (affresco::Screen::layers()), after they or the view changed: the rows, the
	/// overlaps while the panel is open, the marks on the app's window, and the panel shows them once the event
	/// being delivered ends.
	void refresh();
	/// Turns a row's eye (Space on the row): hides the layer if it shows, else shows it; a proposal is shown on top
	/// or not (Layers::setShown()).
	/// @param key The layer (affresco::LayerInfo::key).
	/// @return Why it can't (Layers::setHidden()), or std::nullopt.
	std::optional<std::string> toggle(std::string_view key);
	/// Selects a layer's row (a click on its plane in the exploded view).
	/// @param key The layer.
	void select(std::string_view key);
	/// The rows, top first, as last listed (refresh()).
	/// @return Their layers.
	[[nodiscard]] const std::vector<affresco::LayerInfo>& rows() const noexcept { return rows_; }
	/// The row selected (select()).
	/// @return Its layer's key; empty for none.
	[[nodiscard]] const std::string& selected() const noexcept { return selected_; }
	/// Sets the line the Toolbox's strip shows while some tools are paused (affresco::LayerMarks::toolbox), kept with
	/// the other marks this sets on the app's window.
	/// @param line The line; empty for none.
	void setToolboxLine(std::string line);
	/// What the panel's `layers.list` answers: the rows, top first, with what the view does to each, and the view.
	/// @return It.
	[[nodiscard]] affresco::json listing() const;

private:
	/// Registers the panel's calls on its screen.
	void registerCalls();
	/// Works out the overlaps of the view shown, while the panel is open and the view isn't main's head, and sets the
	/// marks on the app's window.
	void mark();
	/// Has the panel show the rows again once the event being delivered ends, once however often it is asked.
	void push();
	/// The layer a key names, among the rows.
	/// @param key The key.
	/// @return It, or nullptr.
	[[nodiscard]] const affresco::LayerInfo* row(std::string_view key) const noexcept;

	/// A proposal's id and its head, as the panel's rows were last listed.
	using ListedHead = std::pair<int, std::string>;

	Layers& layers_;                                         ///< The app's layers.
	const Layers::Link& link_;                               ///< What they work with.
	std::vector<affresco::LayerInfo> rows_{};                ///< See rows().
	std::vector<affresco::LayerOverlap> overlaps_{};         ///< The view's overlaps, while the panel is open.
	std::string selected_{};                                 ///< See selected().
	std::string toolboxLine_{};                              ///< See setToolboxLine().
	std::optional<affresco::Screen> own_{};                  ///< The panel's screen, once opened.
	affresco::Screen* opened_ = nullptr;                     ///< See opened().
	affresco::Window* window_ = nullptr;                     ///< The panel's window, once opened.
	bool pushing_ = false;                                   ///< A push() waits for the event to end.
	std::vector<ListedHead> listedHeads_{};                  ///< Each open proposal's head as the panel last listed it.
	std::shared_ptr<char> alive_ = std::make_shared<char>(); ///< Held weakly by what the app's screen calls back.
	affresco::Connection closed_ = 0;                        ///< On the application's onWindowClosed.
	affresco::Connection resized_ = 0;                       ///< On the app's window's onResize: the outlines move.
	affresco::Connection pressed_ = 0;                       ///< On the app's window's onLayerMarkPressed: it opens.
};

} // namespace host
