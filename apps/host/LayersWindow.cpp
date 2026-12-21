/// @file
/// host::LayersWindow: the Layers panel's window and its rows. Not built yet: it opens no window, and its rows are
/// only listed.

#include "LayersWindow.hpp"

#include <algorithm>

namespace host {

LayersWindow::LayersWindow(Layers& layers, const Layers::Link& link) : layers_(layers), link_(link) {}

LayersWindow::~LayersWindow() { close(); }

bool LayersWindow::open() {
	refresh();
	return opened_ != nullptr;
}

void LayersWindow::close() { opened_ = nullptr; }

bool LayersWindow::isOpen() const noexcept { return opened_ != nullptr; }

affresco::Screen* LayersWindow::opened() const noexcept { return opened_; }

void LayersWindow::refresh() { rows_ = link_.screen.layers(); }

std::optional<std::string> LayersWindow::toggle(std::string_view key) {
	const std::vector<std::string>& hidden = layers_.view().hidden;
	return layers_.setHidden(key, std::ranges::find(hidden, key) == hidden.end());
}

void LayersWindow::select(std::string_view key) { selected_ = key; }

} // namespace host
