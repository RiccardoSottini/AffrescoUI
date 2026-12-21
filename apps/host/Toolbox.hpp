#pragma once

/// @file
/// The host's side of the Toolbox the window draws (Window::setToolboxOpen()): what Ask, Lens and Cut out point at,
/// the chooser Forms opens, Pigments' start, and which tools the strip offers. Sculpt and Wire are other parts of the
/// host's; Use needs nothing.

#include "Forms.hpp"
#include "Layers.hpp"
#include "Lenses.hpp"
#include "Pigments.hpp"
#include "Portals.hpp"

#include <affresco/affresco.hpp>

#include <memory>
#include <string_view>

namespace host {

/// The action an app's assistant takes a part to ask about with: it lets the person point at one (a "pick" step) and
/// opens the assistant with it (examples/shared/addons/assistant).
inline constexpr std::string_view assistantPointAction = "assistant.point";

/// Whether an app has an assistant to ask about a part: an action assistantPointAction in its document.
/// @param screen The app's screen.
/// @return true if it has.
[[nodiscard]] bool canAskAbout(affresco::Screen& screen);

/// The Toolbox's Ask and Lens for one app's window. Ask runs the app's assistantPointAction, from the person's own
/// press: the person points at a part, which goes to the assistant as a pick; it is offered only while the app has
/// one (checked each time the strip opens). Lens lets the person point at a collection, and opens the lens chooser
/// over it; it is offered only with a chooser. Either is Use again once the pointing ends (Window::setTool()). Forms
/// opens the form chooser; it is offered only while the app has forms (checked each time the strip opens). Cut out
/// lets the person point at a part, and lifts it out into a portal over it (Portals::cut()); it is offered only with
/// the app's portals. Pigments lets the person point at a part and choose what it is made of (Pigments::start()); it
/// is offered with the host's Pigments, in every app. Layers opens the layers panel; it is offered only with the app's
/// layers. While the layers show anything but main's head, Sculpt, Wire, Cut out, Ask and Pigments pause, as they work
/// from the drawn tree (the strip says why: Layers::atHead()).
class Toolbox {
public:
	/// Listens for the tool and the strip.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	/// @param lenses The app's lens chooser, or nullptr for none (Lens isn't offered); must outlive this.
	/// @param forms The app's form chooser, or nullptr for none (Forms isn't offered); must outlive this.
	/// @param portals The app's portals, or nullptr for none (Cut out isn't offered); must outlive this.
	/// @param pigments The app's Pigments tool, or nullptr for none (Pigments isn't offered); must outlive this.
	/// @param layers The app's layers, or nullptr for none (Layers isn't offered, nothing pauses); must outlive this.
	Toolbox(affresco::Screen& screen, affresco::Window& window, Lenses* lenses, Forms* forms = nullptr,
	        Portals* portals = nullptr, Pigments* pigments = nullptr, Layers* layers = nullptr);
	/// Stops listening, and returns the window to Use.
	~Toolbox();
	Toolbox(const Toolbox&) = delete;            ///< It holds connections to the window.
	Toolbox& operator=(const Toolbox&) = delete; ///< It holds connections to the window.

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the pick's callback holds it weakly.
};

} // namespace host
