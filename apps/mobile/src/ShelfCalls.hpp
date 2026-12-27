#pragma once

/// @file
/// What the player's first screen asks of the program (examples/player/README.md): its natives, taken only from the
/// person's own press, and the view they answer with.

#include "Joining.hpp"

#include <affresco/affresco.hpp>

#include <functional>
#include <string>
#include <vector>

namespace player {

/// What the first screen's natives do. Each throws a std::exception that says why, for the person, if it can't.
struct ShelfActions {
	std::function<void(const std::string& app)> open{};       ///< Opens an app in the screen's place.
	std::function<void(const std::string& app)> deleteData{}; ///< Deletes what an app keeps.
	std::function<void()> scan{};                             ///< Opens the camera.
	std::function<void()> paste{};                            ///< Joins with the clipboard's link.
	std::function<void()> again{};                            ///< Connects to the computer joined before.
	std::function<void()> forget{};                           ///< Forgets it.
	std::function<void()> stop{};                             ///< Ends a connection under way.
	std::function<affresco::json()> view{};                   ///< What the screen shows (shelfView()).
};

/// What the first screen shows of the device: `{"scan", "kept", "again", "joining", "detail"}`. It has no address, code
/// or ticket.
/// @param canScan Whether a camera can read a code.
/// @param kept The apps that keep something here.
/// @param joining What became of joining.
/// @return It.
[[nodiscard]] affresco::json shelfView(bool canScan, const std::vector<std::string>& kept, const Joining& joining);

/// The apps the first screen lists (`state.apps`), the only ones the program opens.
/// @param shelf The screen, as its file has it.
/// @return Their names, in order; those that aren't an app's name are left out.
[[nodiscard]] std::vector<std::string> shelfApps(const affresco::Screen& shelf);

/// Gives the first screen its natives. All but `player.view` are refused unless the person's own press asked.
/// @param shelf The screen, not yet built.
/// @param apps The apps it may name (shelfApps()).
/// @param actions What they do.
void giveShelfCalls(affresco::Screen& shelf, std::vector<std::string> apps, ShelfActions actions);

} // namespace player
