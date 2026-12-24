#pragma once

/// @file
/// The host's side of the Toolbox the window draws (Window::setToolboxOpen()): what Ask, Draw, Lens and Cut out point
/// at, the chooser Forms opens, Style's start, and which tools the strip offers. Sculpt is another part of the host's;
/// Use needs nothing.

#include "Forms.hpp"
#include "Lenses.hpp"
#include "Style.hpp"
#include "Portals.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

namespace host {

/// The action an app's assistant takes a part to ask about with: it lets the person point at one (a "pick" step) and
/// opens the assistant with it (examples/shared/addons/assistant).
inline constexpr std::string_view assistantPointAction = "assistant.point";

/// The action an app's assistant takes a drawing with: it lets the person draw on the window (a "pick" step of
/// "sketch") and opens the assistant with it (examples/shared/addons/assistant).
inline constexpr std::string_view assistantDrawAction = "assistant.draw";

/// Whether an app's document has an action.
/// @param screen The app's screen.
/// @param action The action's name.
/// @return true if it has.
[[nodiscard]] bool hasAction(affresco::Screen& screen, std::string_view action);

/// Whether an app has an assistant to ask about a part: an action assistantPointAction in its document.
/// @param screen The app's screen.
/// @return true if it has.
[[nodiscard]] bool canAskAbout(affresco::Screen& screen);

/// Where an app keeps where the person put the Toolbox's strip: beside its lenses and its forms, in the folder bound
/// to its place (affresco::Screen::appDataDirectory()).
/// @param dataDirectory The data folder; empty to keep nothing.
/// @param id The app's id, or the one the host names a document opened alone by.
/// @param location The app's folder, or the document opened alone.
/// @return `<data folder of the place>/toolbox.json`; empty to keep nothing.
[[nodiscard]] std::filesystem::path toolboxFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                                const std::filesystem::path& location);

/// Keeps where the person put the strip: `{ "strip": [x, y] }`, each 0 to 1 across the room the window leaves it
/// (affresco::Window::setToolboxPlace()), written atomically, readable by them alone.
/// @param file The file (toolboxFile()).
/// @param place Where.
/// @return Whether it was written.
bool saveToolboxPlace(const std::filesystem::path& file, affresco::Vec2 place);

/// Reads where the person put the strip (saveToolboxPlace()).
/// @param file The file.
/// @return Where; none if the file is missing, unreadable or not one.
[[nodiscard]] std::optional<affresco::Vec2> loadToolboxPlace(const std::filesystem::path& file);

/// The Toolbox's Ask, Draw and Lens for one app's window. Ask runs the app's assistantPointAction, from the person's
/// own press: the person points at a part, which goes to the assistant as a pick; it is offered only while the app
/// has one (checked each time the strip opens). Draw runs the app's assistantDrawAction the same way, offered while
/// the app has one: the person draws on the window, and the drawing goes to the assistant. Lens lets the person point
/// at a collection, and opens the lens chooser over it; it is offered only with a chooser. Each is Use again once the
/// pointing or the drawing ends (Window::setTool()). Forms opens the form chooser; it is offered only while the app
/// has forms (checked each time the strip opens). Cut out lets the person point at a part, and lifts it out into a
/// portal over it (Portals::cut()); it is offered only with the app's portals. Style lets the person point at a part
/// and change its look (Style::start()); it is offered with the host's Style tool, in every app. Where the person drags
/// the strip is kept in a file of theirs (toolboxFile()), and the strip goes there again when the app opens.
class Toolbox {
public:
	/// Listens for the tool and the strip.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	/// @param lenses The app's lens chooser, or nullptr for none (Lens isn't offered); must outlive this.
	/// @param forms The app's form chooser, or nullptr for none (Forms isn't offered); must outlive this.
	/// @param portals The app's portals, or nullptr for none (Cut out isn't offered); must outlive this.
	/// @param style The app's Style tool, or nullptr for none (Style isn't offered); must outlive this.
	/// @param file Where the strip's place is kept (toolboxFile()); empty to keep nothing.
	Toolbox(affresco::Screen& screen, affresco::Window& window, Lenses* lenses, Forms* forms = nullptr,
	        Portals* portals = nullptr, Style* style = nullptr, std::filesystem::path file = {});
	/// Stops listening, and returns the window to Use.
	~Toolbox();
	Toolbox(const Toolbox&) = delete;            ///< It holds connections to the window.
	Toolbox& operator=(const Toolbox&) = delete; ///< It holds connections to the window.

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the pick's callback holds it weakly.
};

} // namespace host
