#pragma once

/// @file
/// The host's portals: parts of an app the person cut out (Sculpt's Cut out, or Alt-drag) into small borderless
/// windows that float over the desktop and stay live, each a second root of the app's own runtime
/// (format::Runtime::openPortal()). They are the person's: kept per app in their data (`portals.json`), reopened at
/// their places when the app opens, and never opened by a peer, an agent or a document. While portals live, closing
/// the app's main window hides it and the app keeps running; the last portal closed then ends it.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// The most portals one app has open.
inline constexpr std::size_t maxPortalsPerApp = 8;
/// The most portals the process has open, across its apps.
inline constexpr std::size_t maxPortalsPerProcess = 24;
/// The smallest portal, in window units: a smaller part opens at this size.
inline constexpr affresco::Vec2 minimumPortalSize{48.0f, 32.0f};
/// The largest share of the display a portal takes, on either side.
inline constexpr float maximumPortalShare = 0.8f;
/// The most bytes of a portal's address ("#id" or "/program/<file>/<name>").
inline constexpr std::size_t maxPortalAddressBytes = 256;
/// The most bytes of a row's item identity, as text.
inline constexpr std::size_t maxPortalItemBytes = 128;
/// The largest portals file read, in bytes; a larger one is refused.
inline constexpr std::size_t maxPortalsFileBytes = std::size_t{16} * 1024;

/// One portal as the portals file keeps it: the part, and where the person put it.
struct PortalPlace {
	affresco::format::PortalSpec spec{}; ///< The part (its frame unused: the size is @ref size).
	affresco::Vec2 position{};           ///< Its window's top-left corner on the desktop, in screen units.
	affresco::Vec2 size{};               ///< Its window's size, in window units.
	bool pinned = true;                  ///< Whether it stays above other apps' windows.
};

/// The portals the whole process has open, shared by its apps' Portals (maxPortalsPerProcess). Main thread only.
struct PortalCount {
	std::size_t open = 0; ///< How many are open.
};

/// Whether a portal's part is one the host may open: an "#id" or a definition's program address ("/program/...") of
/// at most maxPortalAddressBytes, and an item identity that is null, a number, or a text of at most maxPortalItemBytes.
/// @param spec The part.
/// @return true if it is.
[[nodiscard]] bool validPortalSpec(const affresco::format::PortalSpec& spec) noexcept;

/// What a portal's part is called: its part's id, and its row's item.
/// @param spec The part.
/// @return It, as "transport" or "track (42)".
[[nodiscard]] std::string portalTitle(const affresco::format::PortalSpec& spec);

/// The size a portal's window opens at: the part's own, at least minimumPortalSize and at most maximumPortalShare of
/// the display on either side.
/// @param part The part's size, in window units.
/// @param display The display's size, in window units.
/// @return The size, in whole units.
[[nodiscard]] affresco::Vec2 portalSize(affresco::Vec2 part, affresco::Vec2 display) noexcept;

/// Where an app keeps the person's portals: beside its data, its grants, its lenses and its form
/// (affresco::Screen::appDataDirectory()), for an app and a document opened alone alike.
/// @param dataDirectory The data folder; empty to keep nothing.
/// @param id The app's id, or the one the host names a document opened alone by.
/// @param location The app's folder, or the document opened alone.
/// @return `portals.json` there; empty when nothing is kept.
[[nodiscard]] std::filesystem::path portalsFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                                const std::filesystem::path& location);

/// Reads the person's portals: untrusted, so a file over maxPortalsFileBytes or that isn't JSON gives none, and an
/// entry that isn't a valid place (validPortalSpec(), finite numbers) is skipped. At most maxPortalsPerApp.
/// @param file The portals file; empty or missing gives none.
/// @return The places, in the order they were opened.
[[nodiscard]] std::vector<PortalPlace> loadPortals(const std::filesystem::path& file);

/// Writes the person's portals (writePersonFile()); none removes the file.
/// @param file The portals file; empty writes nothing.
/// @param places The places, in the order they were opened.
/// @return false if it couldn't be written.
bool savePortals(const std::filesystem::path& file, const std::vector<PortalPlace>& places);

/// One app's portals: the windows it opened for the person, sharing the main window's context, and the main
/// window's lifetime while they live. Main thread only; the callbacks it leaves (the frame's, the posted closes,
/// the signals it listens to) hold it weakly or are disconnected when it goes.
class Portals {
public:
	/// What a Portals works with; each must outlive it.
	struct Link {
		affresco::Application& application; ///< The application, which opens and destroys the windows.
		affresco::Screen& screen;           ///< The app's screen.
		affresco::Window& main;             ///< The app's main window.
		PortalCount& count;                 ///< The process's count.
		std::filesystem::path file{};       ///< The portals file (portalsFile()); empty keeps nothing.
		std::string name{};                 ///< The app's name, shown on each portal's frame.
	};

	/// Listens to the main window (Alt-drag, and its close while portals live) and to the app's own portal steps,
	/// run from the person's press (Screen::onPortalRequested(), Screen::onPortalCloseRequested()).
	/// @param link What it works with.
	explicit Portals(Link link);
	/// Keeps the portals open now in the file, so they reopen with the app, and closes them: their portals first, then
	/// their windows.
	~Portals();
	Portals(const Portals&) = delete;            ///< It owns windows.
	Portals& operator=(const Portals&) = delete; ///< It owns windows.

	/// Opens a portal of a part exactly over it, as Sculpt's Cut out does, or where a drag past the window's edge let
	/// it go; a part that has one already brings that one forward instead.
	/// @param part The part (Screen::portalPartAt()), shown in the main window.
	/// @param at Where the portal's top-left corner goes, in the main window's units (outside it, say); std::nullopt:
	/// over the part.
	/// @return false if it couldn't be opened, with the reason in error().
	bool cut(const affresco::format::PortalPart& part, std::optional<affresco::Vec2> at = std::nullopt);
	/// Reopens the portals the file keeps, each at its place; those whose part is gone, or that the limits refuse, are
	/// left out (and out of the file).
	void restore();
	/// Closes one portal: its portal, then its window, and takes it out of the file. When it was the last and the
	/// main window is hidden, the main window closes, and with it the app.
	/// @param id Its portal's id; one this doesn't have is ignored.
	void close(affresco::format::PortalId id);
	/// Closes the portal of a part, once the event under way is over: the part went to another device.
	/// @param spec The part: its address and item; one without a portal is ignored.
	void closePart(const affresco::format::PortalSpec& spec);

	/// The portals open, in the order they were opened.
	/// @return Their places now.
	[[nodiscard]] std::vector<PortalPlace> places() const;
	/// The window of a portal.
	/// @param id Its portal's id.
	/// @return The window, or nullptr for an id this doesn't have.
	[[nodiscard]] affresco::Window* window(affresco::format::PortalId id) const noexcept;
	/// Whether the main window is hidden because it was closed while portals lived.
	[[nodiscard]] bool mainHidden() const noexcept;
	/// Shows the main window again and gives it the focus ("Open the app", the Dock, the Launcher).
	void showMain();
	/// Why the latest cut() or restore() left a portal out; empty if none did.
	[[nodiscard]] const std::string& error() const noexcept;

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the callbacks it leaves hold it weakly.
};

} // namespace host
