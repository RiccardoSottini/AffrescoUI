#pragma once

/// @file
/// The host's layers: the person's view of an app's history as a stack (affresco/core/Layers.hpp), kept per app in
/// their data (`layers.json`), applied before the first frame, and changed only by their own hand in the Layers panel
/// (LayersWindow) and the exploded view (Exploded). Never a commit, a step or a message to a peer, but for "Keep it
/// this way" and a proposal's Accept and Reject, which go through version control as any change does. Not built yet:
/// the view stays main's head.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace host {

class LayersWindow;
class Exploded;

/// The largest layers file read (16 KiB): a larger one is ignored.
inline constexpr std::size_t maxLayersFileBytes = std::size_t{16} * 1024;
/// The most keys a layers file keeps, hidden and shown together; the rest are left out.
inline constexpr std::size_t maxLayerKeys = 64;

/// Where an app keeps the person's view of its layers.
/// @param dataDirectory The data folder.
/// @param appId The app's id; empty for a document opened alone.
/// @param entry The app's screen file.
/// @return `<data>/apps/<id>/layers.json`, or the document's own (personFile()).
[[nodiscard]] std::filesystem::path layersFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                               const std::filesystem::path& entry);

/// One app's layers: its view, its file, its panel and its exploded view. One per app's session; main thread only.
class Layers {
public:
	/// What a Layers works with; each must outlive it.
	struct Link {
		affresco::Application& application; ///< The application, which opens and destroys the windows.
		affresco::Screen& screen;           ///< The app's screen.
		affresco::Window& main;             ///< The app's main window.
		std::filesystem::path file{};       ///< The layers file (layersFile()); empty keeps nothing.
		std::filesystem::path panel{};      ///< The panel's screen file (hostScreenFile(), layersScreen).
		std::filesystem::path exploded{};   ///< The exploded view's screen file (hostScreenFile(), explodedScreen).
	};

	/// Makes the panel and the exploded view, both closed. Not built yet: it listens to nothing.
	/// @param link What it works with.
	explicit Layers(Link link);
	/// Closes the exploded view, then the panel.
	~Layers();
	Layers(const Layers&) = delete;            ///< It owns windows.
	Layers& operator=(const Layers&) = delete; ///< It owns windows.

	/// Reads the file and shows its view, before the app's first frame; keys that name no layer now are left out.
	/// Not built yet: it reads nothing.
	void restore();
	/// Opens the panel beside the app's window, or brings it forward.
	void open();
	/// Closes the exploded view and the panel.
	void close();
	/// Tells whether the panel is open.
	/// @return true if it is.
	[[nodiscard]] bool isOpen() const noexcept;

	/// Hides or shows a layer (its eye), and keeps the view in the file.
	/// @param key The layer (affresco::LayerInfo::key).
	/// @param hidden true to hide it.
	/// @return Why it can't (it can't be hidden, the view is refused), or std::nullopt.
	std::optional<std::string> setHidden(std::string_view key, bool hidden);
	/// Shows or hides an open proposal on top of main, and keeps the view in the file.
	/// @param proposal The proposal's id.
	/// @param shown true to show it.
	/// @return Why it can't, or std::nullopt.
	std::optional<std::string> setShown(int proposal, bool shown);
	/// Shows only one layer over the base (its row's solo).
	/// @param key The layer.
	/// @return Why it can't, or std::nullopt.
	std::optional<std::string> solo(std::string_view key);
	/// Shows every layer again: main's head, and nothing in the file.
	void showAll();
	/// Fades a layer by the slider (affresco::Screen::fadeLayer()).
	/// @param key The layer.
	/// @param progress 0 without it to 1 with it.
	/// @return false if it can't be faded.
	bool fade(std::string_view key, float progress);
	/// Ends the slider's fade; the layer settles shown or hidden (affresco::Screen::endFade()).
	void endFade();
	/// "Keep it this way": one revision by the person that leaves the hidden layers out of main, through commit()
	/// and its rules, shown in the Changes window and undone as any other. Not built yet: it is refused.
	/// @return Why it can't (a hidden run changed a model, a rule denies it), or std::nullopt.
	std::optional<std::string> keep();
	/// Accepts an open proposal shown as a layer, as the review does, under the same permissions.
	/// @param proposal The proposal's id.
	/// @return Why it can't, or std::nullopt.
	std::optional<std::string> accept(int proposal);
	/// Rejects an open proposal shown as a layer, as the review does.
	/// @param proposal The proposal's id.
	/// @return Why it can't, or std::nullopt.
	std::optional<std::string> reject(int proposal);
	/// Explodes the app's layers into planes over its window (Exploded), or closes them when they show.
	/// @return false if they couldn't be shown.
	bool explode();
	/// Selects a layer's row in the panel (a click on its plane).
	/// @param key The layer.
	void select(std::string_view key);

	/// The view shown (affresco::Screen::layerView()).
	/// @return It; empty for main's head.
	[[nodiscard]] const affresco::LayerView& view() const;
	/// The panel; for tests.
	/// @return It.
	[[nodiscard]] LayersWindow& panel() const noexcept;
	/// The exploded view; for tests.
	/// @return It.
	[[nodiscard]] Exploded& exploded() const noexcept;

private:
	Link link_;                           ///< What it works with.
	std::unique_ptr<LayersWindow> panel_; ///< The panel.
	std::unique_ptr<Exploded> exploded_;  ///< The exploded view.
};

} // namespace host
