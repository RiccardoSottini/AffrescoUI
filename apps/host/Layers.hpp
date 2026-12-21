#pragma once

/// @file
/// The host's layers: the person's view of an app's history as a stack (affresco/core/Layers.hpp), kept per app in
/// their data (`layers.json`), applied before the first frame, and changed only by their own hand in the Layers panel
/// (LayersWindow) and the exploded view (Exploded). Never a commit, a step or a message to a peer, but for "Keep it
/// this way" and a proposal's Accept and Reject, which go through version control as any change does.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace host {

class LayersWindow;
class Exploded;

/// The largest layers file read (16 KiB): a larger one is ignored.
inline constexpr std::size_t maxLayersFileBytes = std::size_t{16} * 1024;
/// The most keys a layers file keeps, hidden and shown together; the rest are left out.
inline constexpr std::size_t maxLayerKeys = 64;
/// The most open proposals a view shows on top at once (the most a channel may have open).
inline constexpr std::size_t maxShownProposals = 16;
/// The line the Toolbox's strip shows while the tools that edit by place pause (affresco::LayerMarks::toolbox).
inline constexpr std::string_view pausedToolsLine = "Show every layer to change the app";

/// Where an app keeps the person's view of its layers.
/// @param dataDirectory The data folder.
/// @param appId The app's id; empty for a document opened alone.
/// @param entry The app's screen file.
/// @return `<data>/apps/<id>/layers.json`, or the document's own (personFile()).
[[nodiscard]] std::filesystem::path layersFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                               const std::filesystem::path& entry);

/// Reads a layers file, untrusted: `{"version": 1, "hidden": [keys], "shown": [proposal heads]}`. A key that names no
/// layer that can be hidden now, a head that is no open proposal's, a duplicate, anything but a string, and every
/// key past maxLayerKeys (or past maxShownProposals shown) is left out; any other file gives the empty view.
/// @param text The file's text.
/// @param layers The app's layers now (affresco::Screen::layers()).
/// @param proposals Its open proposals now (affresco::Screen::proposals()), whose heads name them in the file.
/// @return The view it keeps; the empty one for main's head.
[[nodiscard]] affresco::LayerView readLayersFile(std::string_view text, std::span<const affresco::LayerInfo> layers,
                                                 std::span<const affresco::ProposalInfo> proposals);

/// The text of a layers file that keeps a view (readLayersFile() reads it back).
/// @param view The view; its fade is never kept.
/// @param proposals The open proposals, whose heads name the shown ones.
/// @return The file's text.
[[nodiscard]] std::string layersFileText(const affresco::LayerView& view,
                                         std::span<const affresco::ProposalInfo> proposals);

/// A view without what no longer is: the keys of layers that went or can no longer be hidden, and the proposals
/// that closed. A hidden author's new commits stay hidden, as the key is the author.
/// @param view The view.
/// @param layers The app's layers now.
/// @return The view, its fade kept only while its layer is still there.
[[nodiscard]] affresco::LayerView keptView(affresco::LayerView view, std::span<const affresco::LayerInfo> layers);

/// The corner mark's words for a view: "2 layers hidden", "1 pending layer shown", or both.
/// @param view The view.
/// @return Them; empty for a view that hides and shows nothing.
[[nodiscard]] std::string cornerWords(const affresco::LayerView& view);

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

	/// Makes the panel and the exploded view, both closed, and follows the app's layers (a hidden layer that goes, a
	/// proposal that closes) and the press on the window's corner mark, which opens the panel.
	/// @param link What it works with.
	explicit Layers(Link link);
	/// Stops following, clears the window's marks, and closes the exploded view, then the panel.
	~Layers();
	Layers(const Layers&) = delete;            ///< It owns windows.
	Layers& operator=(const Layers&) = delete; ///< It owns windows.

	/// Reads the file and shows its view, before the app's first frame; keys that name no layer now are left out
	/// (readLayersFile()). A view the screen refuses leaves main's head shown.
	void restore();
	/// Opens the panel beside the app's window, or brings it forward.
	void open();
	/// Closes the exploded view and the panel.
	void close();
	/// Tells whether the panel is open.
	/// @return true if it is.
	[[nodiscard]] bool isOpen() const noexcept;

	/// Hides or shows a layer (its eye), and keeps the view in the file. An open proposal's eye shows it on top or
	/// not (setShown()).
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
	/// "Keep it this way": one revision by the person that leaves the hidden landed layers out of main, through
	/// commit() and its rules, shown in the Changes window and undone as any other. Its patch is the difference from
	/// main's head to the document without them (affresco::VersionControl::composeLayers()), its message "Leave out
	/// <their labels>". Those layers then show again, the app looking the same; hidden features and shown proposals
	/// stay as they are.
	/// @return Why it can't (nothing landed is hidden, a hidden layer can't be, a rule denies it), or std::nullopt.
	std::optional<std::string> keep();
	/// Accepts an open proposal shown as a layer, as the review does (affresco::Screen::acceptProposal()), under the
	/// same permissions: refused if it moved since the person saw it.
	/// @param proposal The proposal's id.
	/// @param head Its head as the panel listed it (affresco::ProposalInfo::head).
	/// @return Why it can't, or std::nullopt.
	std::optional<std::string> accept(int proposal, std::string_view head);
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
	/// Outlines the overlaps over the app (affresco::LayerMarks::overlaps), the corner mark kept: the panel's, while
	/// it is open.
	/// @param overlaps The parts, in the app window's coordinates; empty for none.
	void outline(std::vector<affresco::Rect> overlaps);
	/// Tells whether main's head shows: nothing hidden, shown or fading. The tools that edit by place pause while it
	/// doesn't (Toolbox), as they work from the drawn tree.
	/// @return true if it does.
	[[nodiscard]] bool atHead() const { return view().empty(); }

	/// The view shown (affresco::Screen::layerView()).
	/// @return It; empty for main's head.
	[[nodiscard]] const affresco::LayerView& view() const;
	/// The panel; for tests.
	/// @return It.
	[[nodiscard]] LayersWindow& panel() const noexcept;
	/// The exploded view; for tests.
	/// @return It.
	[[nodiscard]] Exploded& exploded() const noexcept;

	/// The view changed (by the person, a fade settling, a layer that went), after the file and the marks did.
	affresco::Signal<> onViewChanged;

private:
	/// Shows a view, then tells changed(); nothing if it is the one shown.
	/// @param next The view.
	/// @return Why the screen refused it (nothing changed then), or std::nullopt.
	std::optional<std::string> show(affresco::LayerView next);
	/// After the view changed: keeps it in the file, marks it, refreshes the open panel and tells onViewChanged.
	void changed();
	/// Leaves out of the view what no longer is (keptView()), after the app's layers changed.
	void follow();
	/// Keeps the view in the file: removed for main's head; nothing without a file.
	void save() const;
	/// Gives the window the marks of the view: the corner mark's words, the overlaps, the strip's line.
	void mark();

	Link link_;                              ///< What it works with.
	std::unique_ptr<LayersWindow> panel_;    ///< The panel.
	std::unique_ptr<Exploded> exploded_;     ///< The exploded view.
	std::vector<affresco::Rect> overlaps_{}; ///< The overlaps outlined (outline()).
	affresco::Connection pressed_ = 0;       ///< Listening for the corner mark's press.
	/// Lets the screen's layer listener, which can't be disconnected, know this is still there.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace host
