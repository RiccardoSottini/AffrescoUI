#pragma once

/// @file
/// The host's lens chooser: the person hovers over a list and presses Mod+Shift+L, and picks another way to see it (a
/// table, a board, a calendar, a gallery) in Window::choose(). The choice is the person's: it is kept beside the app,
/// in its data, never in the document, and no peer, agent or document step can make it.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace host {

/// The most lens choices a lenses file may hold; a file with more is refused.
inline constexpr std::size_t maxLensEntries = 64;
/// The largest lenses file read, in bytes; a larger one is refused.
inline constexpr std::size_t maxLensFileBytes = std::size_t{64} * 1024;

/// What the chooser offers for one collection, and how to read its answer back.
struct LensOffer {
	affresco::ChooseOptions options{};              ///< The options and chips shown, the current lens selected.
	std::string address{};                          ///< The collection's address.
	std::vector<std::string> lenses{};              ///< Each option's lens; empty for the app as written.
	std::vector<std::vector<std::string>> uses{};   ///< Each option's roles, which its chips map.
	std::vector<std::string> roles{};               ///< Each chip's role.
	std::vector<std::vector<std::string>> fields{}; ///< Each chip's fields, per choice; empty for the app's own.
	std::vector<std::string> own{};                 ///< Each chip's field in the shape; empty for none.
};

/// The options for a collection: the app as written first, then the lenses its shape fits (a table for records; a
/// board for a status, priority or tags, or a group; a calendar for a date or a start; a gallery for an image), the
/// current one selected; and a chip per role those lenses use, offering the fields that can play it, the shape's own
/// first ("as the app shows it" for a role read from what the rows draw). The pictures' chip comes last and, for rows
/// a repeat writes, also offers the app's own row (rowViewField), which a board's cards show only when chosen. The
/// caption says how many items there are and what they were read from.
/// @param collection The collection.
/// @param chosen The lenses chosen now (Screen::lenses()).
/// @return The offer; its area is left for the caller.
[[nodiscard]] LensOffer offerFor(const affresco::format::Collection& collection,
                                 const std::vector<affresco::format::LensChoice>& chosen);

/// The lens the person chose in an offer.
/// @param offer The offer.
/// @param result What Window::choose() gave (not closed).
/// @return The choice: an empty lens for the app as written; its mapping holds only the roles the lens uses whose
/// field differs from the shape's.
[[nodiscard]] affresco::format::LensChoice choiceOf(const LensOffer& offer, const affresco::ChooseResult& result);

/// Where an app keeps the person's lenses: beside its data and its grants, in the folder bound to its place
/// (affresco::Screen::appDataDirectory()), for an app and for a document opened alone alike.
/// @param dataDirectory The data folder; empty to keep nothing.
/// @param id The app's id, or the one the host names a document opened alone by.
/// @param location The app's folder, or the document opened alone.
/// @return `<data folder of the place>/lenses.json`; empty to keep nothing (no data folder, or none can be the
/// place's).
[[nodiscard]] std::filesystem::path lensesFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                               const std::filesystem::path& location);

/// Writes one window's change to the lens choices: what it chose since `was` goes over what the file holds now, per
/// address, so a change another window or process wrote meanwhile stays. The file is replaced atomically (a file of
/// this write's own, renamed over it), readable by the person alone, in folders of their own.
/// @param file The file; empty writes nothing.
/// @param was The choices the window held when it last read or wrote the file.
/// @param lenses The choices it holds now.
/// @return false if it couldn't be written; the old file is then left as it was.
bool saveLenses(const std::filesystem::path& file, const std::vector<affresco::format::LensChoice>& was,
                const std::vector<affresco::format::LensChoice>& lenses);

/// Reads lens choices back. The file is untrusted: one that isn't a plain file, is larger than maxLensFileBytes,
/// isn't JSON, or holds more than maxLensEntries or a malformed entry is refused whole.
/// @param file The file.
/// @return The choices; nullopt if the file is refused, empty if there is none.
[[nodiscard]] std::optional<std::vector<affresco::format::LensChoice>> loadLenses(const std::filesystem::path& file);

/// The lens chooser of one app's window. Ctrl+Shift+L (Cmd+Shift+L on macOS) opens it when no binding of the app takes
/// the chord (the app's binding wins), over the collection under the pointer or else the focused one; a bare L is never
/// its, so typing never opens it. With no collection
/// there, nothing happens. After the pointer rests over a collection for markDelayMs, a small mark at its top-right
/// corner opens it too: only a press on the mark itself is the mark's, every other reaches the app, and a scroll, a
/// resize or a key hides it until the pointer rests again. Each change of the choices is written to the lenses file
/// (saveLenses()), and the file's are restored when it opens.
class Lenses {
public:
	/// Finds the collection a panel shows (format::Runtime::collectionAt()).
	using CollectionAt = std::function<std::optional<affresco::format::Collection>(const affresco::Panel& panel)>;

	/// How long the pointer rests over a collection before the mark shows, in milliseconds.
	static constexpr double markDelayMs = 600.0;

	/// Restores the app's lenses and listens for the keys, the pointer and the lenses changing.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	/// @param collectionAt Finds the collection a panel shows.
	/// @param file The lenses file (lensesFile()); empty to keep nothing.
	/// @param hoverMark Whether the mark shows (not in scenarios or hidden runs).
	Lenses(affresco::Screen& screen, affresco::Window& window, CollectionAt collectionAt, std::filesystem::path file,
	       bool hoverMark);
	/// Closes the chooser and the mark, and stops listening.
	~Lenses();

	Lenses(const Lenses&) = delete;            ///< It holds connections to the window.
	Lenses& operator=(const Lenses&) = delete; ///< It holds connections to the window.

	/// Opens the chooser over the collection a panel is in, as the person sees it (Screen::collectionAt()).
	/// @param over The panel; nullptr for none.
	/// @return Whether it opened: false with no collection there, a choice already open, or nothing to choose but
	/// the app as written (no lens fits, and none is chosen to leave).
	bool open(const affresco::Panel* over);

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the screen's listener holds it weakly.
};

} // namespace host
