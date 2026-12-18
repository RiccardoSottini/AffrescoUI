/// @file
/// affresco::Screen::tileForm() (Screen.hpp, "Tiles"): the app's `tile` form, written in the document or derived
/// from its shapes (format/src/forms/TileForm.hpp).

#include "ScreenImpl.hpp"
#include "TileForm.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace affresco {

namespace {

/// A text the `window` section writes, if it is plain: an expression can't be shown without the screen's state.
/// @param document The document.
/// @param key The key of `window` ("title", "icon").
/// @return The text, or "" if there is none or it is an expression.
std::string plainWindowText(const json& document, std::string_view key) {
	const auto window = document.find("window");
	if(window == document.end() || !window->is_object()) return {};
	const auto value = window->find(key);
	if(value == window->end() || !value->is_string()) return {};
	const std::string& text = value->get_ref<const std::string&>();
	return text.contains("{{") ? std::string() : text;
}

} // namespace

json Screen::tileForm(bool written) const {
	const json& document = impl_->repository.document();
	if(const json* tile = written ? format::writtenTile(document) : nullptr) return *tile;
	const format::AppManifest* manifest = app();
	format::TileSource source;
	source.title = manifest && !manifest->name.empty() ? manifest->name : plainWindowText(document, "title");
	source.icon = manifest && !manifest->icon.empty() ? manifest->icon : plainWindowText(document, "icon");
	const std::vector<format::Collection> found = collections();
	source.collections = found;
	source.state = &impl_->repository.state();
	return format::derivedTile(source);
}

} // namespace affresco
