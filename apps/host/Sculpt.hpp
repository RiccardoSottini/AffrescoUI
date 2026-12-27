#pragma once

/// @file
/// The host's sculpting: while the person's tool is Sculpt (Window::setTool()), the window's halo (Window::sculpt())
/// shows on the parts of the app with an address of their own, and each move, placement, resize, tuck or removal the
/// person makes by hand becomes one revision (Screen::sculpt()); a cut out opens a portal (Portals::cut()). A gesture
/// refused shows why in a small note; one the source can't take as a plain edit goes to the app's assistant as a
/// request.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace host {

class Portals;

/// What gestureFor() makes of a window's gesture.
struct MadeGesture {
	std::optional<affresco::Gesture> gesture; ///< The gesture for Screen::sculpt(), when there is one.
	std::string reason; ///< Otherwise why not, for the person to read; empty when there is nothing to say.
};

/// What a window's gesture becomes for the screen: the parts' addresses, and a move's place among the siblings as the
/// document holds them. A move whose place the document can't tell (its neighbour has no record, or is written in
/// another list, as when a container between them has no id) is refused, never guessed.
/// @param screen The window's screen.
/// @param gesture What the person did (Window::sculpt()).
/// @return The gesture for Screen::sculpt(); or else why not, for the person to read, or an empty reason if a part
/// has no record (its node went) and there is nothing to say.
[[nodiscard]] MadeGesture gestureFor(const affresco::Screen& screen, const affresco::SculptGesture& gesture);

/// What the halo's bar and handles offer on a part: its name and kind, whether a move can go into it, whether its
/// size and spot are the document's to write (Screen::sculptReach()), and whether it can be cut out
/// (Screen::portalPartAt()).
/// @param screen The window's screen.
/// @param part A part (Screen::partOf()).
/// @return Its traits; none for a part with no record.
[[nodiscard]] affresco::SculptTraits traitsOf(const affresco::Screen& screen, affresco::Panel& part);

/// The place a move goes among the siblings as the document holds them, counted without the part: before one
/// sibling, or else right after another.
/// @param moved Where the part is written (a JSON Pointer).
/// @param next Where the sibling it goes before is written; empty to place it after @p last.
/// @param last Where the sibling it goes right after is written, when @p next is empty.
/// @return The place, or std::nullopt if they aren't written in one list.
[[nodiscard]] std::optional<std::size_t> placeAmong(const std::string& moved, const std::string& next,
                                                    const std::string& last);

/// The words a request the source can't take is handed to the assistant in, as the person's: every address in it
/// reads "the part picked" instead, since an id is free text anyone may have written; the parts go beside the words
/// as pick records.
/// @param text The request (SculptResult::request).
/// @param addresses The parts' addresses (Gesture::addresses).
/// @return The words.
[[nodiscard]] std::string spokenAbout(std::string text, std::vector<std::string> addresses);

/// Sculpting in one app's window: it follows the window's tool, and turns each gesture into a revision.
class Sculpt {
public:
	/// Follows the window's tool from now on.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	/// @param portals The app's portals, which Cut out opens; nullptr: nothing is cut out. Must outlive this.
	/// @param onCut Told of each part the person cut out here, once its portal is open; none for nobody.
	Sculpt(affresco::Screen& screen, affresco::Window& window, Portals* portals = nullptr,
	       std::function<void(const affresco::format::PortalPart& part)> onCut = {});
	/// Ends sculpting, and stops following.
	~Sculpt();

	Sculpt(const Sculpt&) = delete;            ///< It holds a connection to the window.
	Sculpt& operator=(const Sculpt&) = delete; ///< It holds a connection to the window.

	/// Starts sculpting for Tool::Sculpt, and ends it for any other: what a change of tool does.
	/// @param tool The tool now.
	void follow(affresco::Tool tool);

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds.
};

} // namespace host
