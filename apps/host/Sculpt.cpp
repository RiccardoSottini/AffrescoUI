/// @file
/// The host's sculpting (Sculpt.hpp): the window's gestures turned into revisions, and what a refused or asked one
/// tells the person.

#include "Sculpt.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>
#include <vector>

namespace host {

namespace {

/// The action an app's assistant starts a request with (examples/shared/addons/assistant), as the Changes window.
constexpr const char* assistantAction = "assistant.start";

/// The most parts a question to the assistant keeps: a request carries at most four picks.
constexpr std::size_t maxAskedParts = 4;

/// What an address in a request reads to the assistant (spokenAbout()).
constexpr std::string_view partPicked = "the part picked";

/// What a move whose place the document can't tell says to the person.
constexpr std::string_view movedElsewhere =
    "That place is in another list in the document: drop the part between its own siblings.";

/// A JSON Pointer's list and place in it: "/root/children/2" is "/root/children" and 2.
struct Place {
	std::string_view list; ///< Where the list is written.
	std::size_t index = 0; ///< The place in it.
};

/// Splits a pointer to an entry of a list.
/// @param pointer The pointer.
/// @return The list and the place, or std::nullopt if it doesn't end in an index.
std::optional<Place> placeOf(std::string_view pointer) {
	const std::size_t slash = pointer.rfind('/');
	if(slash == std::string_view::npos || slash + 1U >= pointer.size()) return std::nullopt;
	const std::string_view last = pointer.substr(slash + 1U);
	Place place{pointer.substr(0, slash), 0};
	const auto [end, error] = std::from_chars(last.data(), last.data() + last.size(), place.index);
	if(error != std::errc{} || end != last.data() + last.size()) return std::nullopt;
	return place;
}

/// Where a part is written: its record's address for the gesture ("#id", or the pointer for a node without one) and
/// its pointer.
struct Written {
	std::string address; ///< As Gesture::addresses.
	std::string pointer; ///< Where it is written in the document.
};

/// Where a part is written, from its pick record.
/// @param screen The screen.
/// @param part The part.
/// @return It, or std::nullopt if the part has no record.
std::optional<Written> writtenOf(const affresco::Screen& screen, const affresco::Panel& part) {
	const affresco::json record = screen.describePart(part);
	if(!record.is_object() || !record.contains("pointer") || !record["pointer"].is_string()) return std::nullopt;
	Written written{{}, record["pointer"].get<std::string>()};
	const auto node = record.find("node");
	const bool named = node != record.end() && node->is_string() && node->get<std::string>().starts_with('#');
	written.address = named ? node->get<std::string>() : written.pointer;
	return written;
}

} // namespace

std::optional<std::size_t> placeAmong(const std::string& moved, const std::string& next, const std::string& last) {
	const std::optional<Place> from = placeOf(moved);
	const std::optional<Place> to = placeOf(next.empty() ? last : next);
	if(!from || !to || from->list != to->list) return std::nullopt;
	if(!next.empty()) return to->index > from->index ? to->index - 1U : to->index;
	return to->index > from->index ? to->index : to->index + 1U; // right after it, counted without the part
}

MadeGesture gestureFor(const affresco::Screen& screen, const affresco::SculptGesture& gesture) {
	affresco::Gesture made;
	switch(gesture.action) {
	case affresco::SculptAction::Move:
		made.kind = affresco::GestureKind::Move;
		break;
	case affresco::SculptAction::Tuck:
		made.kind = affresco::GestureKind::Tuck;
		break;
	case affresco::SculptAction::Untuck:
		made.kind = affresco::GestureKind::Untuck;
		break;
	}
	std::vector<Written> parts;
	for(const affresco::Panel* part : gesture.parts) {
		std::optional<Written> written = part != nullptr ? writtenOf(screen, *part) : std::nullopt;
		if(!written) return {.gesture = std::nullopt, .reason = {}};
		made.addresses.push_back(written->address);
		parts.push_back(std::move(*written));
	}
	if(parts.empty()) return {.gesture = std::nullopt, .reason = {}};
	made.toIndex = gesture.toIndex; // alone in its list, it has no other place
	if(made.kind != affresco::GestureKind::Move) return {.gesture = std::move(made), .reason = {}};
	// Before the sibling it goes before, or else after the one it goes after, as the document holds them
	const affresco::Panel* const neighbour = gesture.before != nullptr ? gesture.before : gesture.after;
	if(neighbour == nullptr) return {.gesture = std::move(made), .reason = {}};
	const std::optional<Written> written = writtenOf(screen, *neighbour);
	const std::string& moved = parts.front().pointer;
	std::optional<std::size_t> place;
	if(written)
		place = gesture.before != nullptr ? placeAmong(moved, written->pointer, {})
		                                  : placeAmong(moved, {}, written->pointer);
	if(!place) return {.gesture = std::nullopt, .reason = std::string(movedElsewhere)};
	made.toIndex = *place;
	return {.gesture = std::move(made), .reason = {}};
}

std::string spokenAbout(std::string text, std::vector<std::string> addresses) {
	std::ranges::sort(addresses, [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
	for(const std::string& address : addresses) {
		if(address.empty()) continue;
		for(std::size_t at = text.find(address); at != std::string::npos;
		    at = text.find(address, at + partPicked.size()))
			text.replace(at, address.size(), partPicked);
	}
	return text;
}

/// What Sculpt holds while it follows the tool.
struct Sculpt::State {
	affresco::Screen& screen;       ///< The app's screen.
	affresco::Window& window;       ///< Its window.
	affresco::Connection tools = 0; ///< The window's onToolChanged.
	std::uint64_t sculpting = 0;    ///< Window::sculpt()'s id while on, or 0.

	/// Holds the screen and the window.
	/// @param screenIn The app's screen.
	/// @param windowIn Its window.
	State(affresco::Screen& screenIn, affresco::Window& windowIn) : screen(screenIn), window(windowIn) {}

	/// Whether the app has an assistant to ask: the document's actions hold its start.
	/// @return Whether it does.
	[[nodiscard]] bool canAsk() {
		const affresco::json& document = screen.versions().document();
		const auto actions = document.find("actions");
		return actions != document.end() && actions->is_object() && actions->contains(assistantAction);
	}

	/// Makes a gesture a revision, and tells the person what became of it.
	/// @param gesture What the person did.
	void gestured(const affresco::SculptGesture& gesture) {
		const MadeGesture made = gestureFor(screen, gesture);
		if(!made.gesture) { // refused here, or a part went since and there is nothing to do
			if(!made.reason.empty()) window.noteSculpt(made.reason);
			return;
		}
		const affresco::SculptResult result = screen.sculpt(*made.gesture);
		if(result.outcome == affresco::SculptOutcome::Refused) {
			window.noteSculpt(result.reason);
		} else if(result.outcome == affresco::SculptOutcome::Ask) {
			ask(result, *made.gesture, gesture.parts);
		}
	}

	/// Keeps the parts a question is about as the engine's picks (Screen::keepPick()), so the request carries them as
	/// it carries what the person pointed at: the engine sends its own records, never one a document wrote.
	/// @param parts The gesture's parts, the first four.
	/// @return The engine's records of the parts kept, each with its pick id.
	[[nodiscard]] affresco::json keep(const std::vector<affresco::Panel*>& parts) {
		std::vector<std::string> ids;
		for(const affresco::Panel* part : parts) {
			if(ids.size() == maxAskedParts) break;
			if(part == nullptr) continue;
			if(std::optional<std::string> id = screen.keepPick(*part)) ids.push_back(std::move(*id));
		}
		affresco::json kept = affresco::json::array();
		const affresco::json picks = screen.picks();
		for(const affresco::json& record : picks) {
			if(!record.is_object()) continue;
			const auto id = record.find("id");
			if(id != record.end() && id->is_string() &&
			   std::ranges::find(ids, id->get_ref<const std::string&>()) != ids.end())
				kept.push_back(record);
		}
		return kept;
	}

	/// Hands a gesture the source can't take to the app's assistant: the request as the person's text, and the parts
	/// it is about kept as the engine's picks beside it (keep()), which the assistant shows as chips and sends with
	/// the request. An id is anyone's free text (an agent may have written it), so none is ever put in the person's
	/// words: each address in the request reads "the part picked" instead.
	/// @param result What Screen::sculpt() gave.
	/// @param gesture The gesture.
	/// @param parts The window's parts the gesture is about.
	void ask(const affresco::SculptResult& result, const affresco::Gesture& gesture,
	         const std::vector<affresco::Panel*>& parts) {
		if(!canAsk()) {
			window.noteSculpt(result.request);
			return;
		}
		const affresco::json picks = keep(parts);
		screen.runAction(
		    assistantAction, window.root(),
		    affresco::json{{"text", spokenAbout(result.request, gesture.addresses)}, {"picks", picks}}.dump());
	}

	/// Starts sculpting, or ends it.
	/// @param on Whether it is on.
	void set(bool on) {
		if(on == (sculpting != 0)) return;
		if(!on) {
			window.endSculpt(std::exchange(sculpting, 0));
			return;
		}
		affresco::SculptOptions options;
		options.part = [this](affresco::Panel* panel) { return screen.partOf(panel); };
		sculpting =
		    window.sculpt(std::move(options), [this](const affresco::SculptGesture& gesture) { gestured(gesture); });
	}
};

Sculpt::Sculpt(affresco::Screen& screen, affresco::Window& window) : state_(std::make_shared<State>(screen, window)) {
	state_->tools = window.onToolChanged.connect(
	    [state = state_.get()](affresco::Tool tool) { state->set(tool == affresco::Tool::Sculpt); });
	follow(window.tool());
}

Sculpt::~Sculpt() {
	state_->window.onToolChanged.disconnect(state_->tools);
	state_->set(false);
}

void Sculpt::follow(affresco::Tool tool) { state_->set(tool == affresco::Tool::Sculpt); }

} // namespace host
