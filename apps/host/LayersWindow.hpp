#pragma once

/// @file
/// The Layers panel: a host screen (layers.screen.json or .lisp) in a window of its own beside the app's, with a row
/// per layer, top first (its eye, name, kind, count, overlaps, and why it can't hide), solo, the fade slider, Accept
/// and Reject for a proposal, "Keep it this way", Show all and Explode. Every row is a list item with its actions,
/// for the keyboard and screen readers. Not built yet: it opens no window.

#include "Layers.hpp"

#include <affresco/affresco.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// One app's Layers panel; made and owned by its Layers.
class LayersWindow {
public:
	/// Makes the panel, closed.
	/// @param layers The app's layers, which its rows change; must outlive this.
	/// @param link What the layers work with; must outlive this.
	LayersWindow(Layers& layers, const Layers::Link& link);
	/// Closes the panel.
	~LayersWindow();
	LayersWindow(const LayersWindow&) = delete;            ///< It owns a window.
	LayersWindow& operator=(const LayersWindow&) = delete; ///< It owns a window.

	/// Opens the panel beside the app's window, sharing its context, or brings it forward. Not built yet: it opens
	/// none.
	/// @return false if it couldn't be opened.
	bool open();
	/// Closes the panel.
	void close();
	/// Tells whether the panel is open.
	/// @return true if it is.
	[[nodiscard]] bool isOpen() const noexcept;
	/// The panel's screen, once it has been opened; for tests.
	/// @return It, or nullptr.
	[[nodiscard]] affresco::Screen* opened() const noexcept;
	/// Lists the app's layers again (affresco::Screen::layers()), after they or the view changed.
	void refresh();
	/// Turns a row's eye (Space on the row): hides the layer if it shows, else shows it.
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

private:
	Layers& layers_;                          ///< The app's layers.
	const Layers::Link& link_;                ///< What they work with.
	std::vector<affresco::LayerInfo> rows_{}; ///< See rows().
	std::string selected_{};                  ///< See selected().
	affresco::Screen* opened_ = nullptr;      ///< See opened().
};

} // namespace host
