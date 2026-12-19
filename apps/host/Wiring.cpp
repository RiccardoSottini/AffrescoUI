/// @file
/// Wiring (Wiring.hpp): the window's Wire tool fed from the screen.

#include "Wiring.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

/// The app's assistant's action that takes a request in words, as `{"text"}`.
constexpr std::string_view assistantAction = "assistant.start";

/// Tells the person what became of a wire that didn't land, in a note by the part it ends at: why it was refused, or
/// what the source can't take as written. That can be handed to the app's assistant, when it has one, by the
/// person's own choice.
/// @param screen The app's screen.
/// @param window Its window.
/// @param area Where the note shows: the wire's ending part, in window coordinates.
/// @param result What Screen::sculpt() gave; nothing is shown for one that landed.
void tell(affresco::Screen& screen, affresco::Window& window, affresco::Rect area,
          const affresco::SculptResult& result) {
	if(result.outcome == affresco::SculptOutcome::Landed) return;
	const bool asking = result.outcome == affresco::SculptOutcome::Ask;
	const affresco::json& document = screen.versions().document();
	const auto actions = document.find("actions");
	const bool canAsk =
	    asking && actions != document.end() && actions->is_object() && actions->contains(assistantAction);
	affresco::ChooseOptions note{
	    .area = area, .options = {}, .selected = 0, .chips = {}, .caption = asking ? result.request : result.reason};
	if(canAsk) note.options.push_back({.id = "ask", .label = "Ask the assistant", .icon = {}, .note = {}});
	note.options.push_back({.id = "ok", .label = canAsk ? "Not now" : "OK", .icon = {}, .note = {}});
	(void)window.choose(std::move(note),
	                    [&screen, &window, canAsk, request = result.request](const affresco::ChooseResult& chosen) {
		                    if(!canAsk || chosen.closed || chosen.option != 0) return;
		                    screen.runAction(assistantAction, window.root(), affresco::json{{"text", request}}.dump());
	                    }); // if a choice is open already, it shows nothing: the screen is unchanged either way
}

/// What a wire from one part to another can do, as a menu by the part it ends at, choosing one lands it as the
/// person's gesture.
/// @param screen The app's screen.
/// @param window Its window, where what became of the wire is shown if it didn't land (tell()).
/// @param from The panel the wire starts at.
/// @param to The panel it ends at.
/// @return The menu; with no option when the wire can do nothing.
affresco::WireMenu offersFor(affresco::Screen& screen, affresco::Window& window, const affresco::Panel& from,
                             const affresco::Panel& to) {
	const std::optional<affresco::format::WireAt> wire = screen.wireAt(from, to);
	if(!wire || wire->offers.empty()) return {};
	affresco::WireMenu menu;
	menu.options.caption = "Wire";
	std::vector<std::string> behaviours;
	for(const affresco::format::WireOffer& offer : wire->offers) {
		menu.options.options.push_back({.id = offer.behaviour, .label = offer.label, .icon = {}});
		behaviours.push_back(offer.behaviour);
	}
	menu.chosen = [&screen, &window, area = to.bounds(), ends = *wire,
	               behaviours = std::move(behaviours)](std::size_t option) {
		if(option >= behaviours.size()) return;
		affresco::Gesture gesture{.kind = affresco::GestureKind::Wire, .addresses = {}, .toIndex = 0, .wire = {}};
		gesture.wire = {.from = ends.from, .to = ends.to, .behaviour = behaviours[option]};
		tell(screen, window, area, screen.sculpt(gesture)); // landed, the person sees it on the screen
	};
	return menu;
}

} // namespace

Wiring::Wiring(affresco::Screen& screen, affresco::Window& window) : window_(window) {
	window.setWiring({
	    .offers = [&screen, &window](const affresco::Panel& from,
		                             const affresco::Panel& to) { return offersFor(screen, window, from, to); },
	    .wires =
	        [&screen] {
		        std::vector<affresco::WireEnds> ends;
		        for(const affresco::format::WireLink& link : screen.wireLinks())
			        ends.push_back({.from = link.from, .to = link.to});
		        return ends;
	        },
	});
}

Wiring::~Wiring() { window_.setWiring({}); }
