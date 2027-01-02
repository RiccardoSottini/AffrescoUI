/// @file
/// ScenarioFile: reads a scenarios file, in Lisp or in JSON, and checks every scenario and step before anything is
/// played, so a typo is reported with its place instead of half-way through a run; and finds the files.

#include "affresco/automation/Scenarios.hpp"

#include "Internal.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/format/Migrate.hpp"
#include "affresco/notation/Notation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace affresco::automation {

namespace {

using detail::fail;

/// Refuses keys a value doesn't take.
/// @param value An object.
/// @param allowed The keys it may have.
/// @param place Its place.
/// @throws DocumentError If it has another.
void onlyKeys(const json& value, std::initializer_list<std::string_view> allowed, const std::string& place) {
	for(const auto& [key, member] : value.items())
		if(std::ranges::find(allowed, key) == allowed.end())
			fail(place.empty() ? key : std::format("{}.{}", place, key), "unknown key here");
}

/// Checks a node found by what it is to a person: an object of "role" and an optional "name".
/// @param target The object.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkByRole(const json& target, const std::string& place) {
	onlyKeys(target, {"role", "name"}, place);
	if(!target.contains("role") || !target["role"].is_string() || target["role"].get<std::string>().empty())
		fail(place + ".role", R"(expected a role: "button", "checkbox", "textbox", ...)");
	if(target.contains("name") && !target["name"].is_string()) fail(place + ".name", "expected a string");
}

/// Checks a target: [x, y] in window units, "#id", or an object of "role" and an optional "name".
/// @param target The target.
/// @param place Its place.
/// @throws DocumentError If it is none of them.
void checkTarget(const json& target, const std::string& place) {
	if(target.is_array() && target.size() == 2 && target[0].is_number() && target[1].is_number()) return;
	if(target.is_string() && target.get<std::string>().size() > 1 && target.get<std::string>().front() == '#') return;
	if(target.is_object()) return checkByRole(target, place);
	fail(place, R"(expected [x, y] in window units, "#id", or {"role": ..., "name": ...})");
}

/// Checks "nth", the match a "#id" picks among several (0, the first, by default).
/// @param step The step or expectation.
/// @param place Its place.
/// @throws DocumentError If it isn't a whole number from 0.
void checkNth(const json& step, const std::string& place) {
	if(step.contains("nth") && (!step["nth"].is_number_integer() || step["nth"].get<long long>() < 0 ||
	                            step["nth"].get<long long>() > 1000000))
		fail(place + ".nth", "expected a whole number from 0");
}

/// Checks a name that becomes part of a file's name (a capture, an image).
/// @param value The name.
/// @param place Its place.
/// @throws DocumentError If it can't be part of a file's name.
void checkFileName(const json& value, const std::string& place) {
	if(!value.is_string() || !detail::isSafeFileName(value.get<std::string>()))
		fail(place, "expected a name of letters, digits, '-', '_' and '.'");
}

/// Checks which node an expectation is about.
/// @param node "#id", or {"role": ..., "name": ...}.
/// @param place Its place.
/// @throws DocumentError If it is neither.
void checkNodeName(const json& node, const std::string& place) {
	if(node.is_object()) checkByRole(node, place);
	else if(!node.is_string() || node.get<std::string>().size() < 2 || node.get<std::string>().front() != '#')
		fail(place, R"(expected "#id", or {"role": ..., "name": ...})");
}

/// Checks what an expectation of a node expects: `exists`, `text`, or `property` with `is`.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it expects none of them, two, or a malformed one.
void checkNodeClaim(const json& expect, const std::string& place) {
	const int what = static_cast<int>(expect.contains("exists")) + static_cast<int>(expect.contains("text")) +
	                 static_cast<int>(expect.contains("property"));
	if(what != 1) fail(place, R"(expected one of "exists", "text", or "property" with "is")");
	if(expect.contains("exists") && !expect["exists"].is_boolean()) fail(place + ".exists", "expected true or false");
	if(expect.contains("text") && !expect["text"].is_string()) fail(place + ".text", "expected a string");
	if(!expect.contains("property")) {
		if(expect.contains("is")) fail(place + ".is", R"(only "state" and "property" take "is")");
		return;
	}
	if(!expect["property"].is_string() || !detail::isReadableProperty(expect["property"].get<std::string>()))
		fail(place + ".property", "expected one of " + detail::readableProperties());
	if(!expect.contains("is")) fail(place, R"("property" needs "is": the value expected)");
}

/// Checks the node part of an expectation: `node`, `nth`, then `exists`, `text`, or `property` with `is`.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkNodeExpectation(const json& expect, const std::string& place) {
	onlyKeys(expect, {"node", "nth", "exists", "text", "property", "is", "note"}, place);
	checkNodeName(expect["node"], place + ".node");
	checkNth(expect, place);
	checkNodeClaim(expect, place);
}

/// Checks an expectation of a value in the data's records: { "data": path, "is": value }.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkDataExpectation(const json& expect, const std::string& place) {
	onlyKeys(expect, {"data", "is", "note"}, place);
	const std::string path = expect["data"].is_string() ? expect["data"].get<std::string>() : "";
	if(path.starts_with("data.") || !detail::parseStatePath(path))
		fail(place + ".data", R"(expected a path into the records, without 'data.': "notes[0].title", "notes.length")");
	if(!expect.contains("is")) fail(place, R"("data" needs "is": the value expected)");
}

/// Checks an expectation of a picture: { "image": file }.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkImageExpectation(const json& expect, const std::string& place) {
	onlyKeys(expect, {"image", "note"}, place);
	checkFileName(expect["image"], place + ".image");
}

/// Checks an expectation of a state value: { "state": path, "is": value }.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkStateExpectation(const json& expect, const std::string& place) {
	onlyKeys(expect, {"state", "is", "note"}, place);
	const std::string path = expect["state"].is_string() ? expect["state"].get<std::string>() : "";
	if(path.starts_with("state.") || path.starts_with("computed."))
		fail(place + ".state", R"(a path into the live state, without 'state.' ("cards.length"); computed values )"
		                       "aren't read: expect the text of a node that shows one");
	if(!detail::parseStatePath(path))
		fail(place + ".state", "expected a path into the state, as expressions write it without 'state.': "
		                       R"("cards[0].title", "cards.length")");
	if(!expect.contains("is")) fail(place, R"("state" needs "is": the value expected)");
}

/// Checks an expectation: of a state value, of a node, or of a picture.
/// @param expect The expectation.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkExpectation(const json& expect, const std::string& place) {
	if(!expect.is_object()) fail(place, R"(expected an object: {"state": ...}, {"node": ...} or {"image": ...})");
	const int subjects = static_cast<int>(expect.contains("state")) + static_cast<int>(expect.contains("node")) +
	                     static_cast<int>(expect.contains("image")) + static_cast<int>(expect.contains("data"));
	if(subjects != 1) fail(place, R"(expected exactly one of "state", "data", "node" or "image")");
	if(expect.contains("data")) {
		checkDataExpectation(expect, place);
	} else if(expect.contains("node")) {
		checkNodeExpectation(expect, place);
	} else if(expect.contains("image")) {
		checkImageExpectation(expect, place);
	} else {
		checkStateExpectation(expect, place);
	}
}

/// Checks the modifier keys a pointer step holds, if it names some: "shift", "alt+shift".
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If they are malformed.
void checkModifiers(const json& step, const std::string& place) {
	if(!step.contains("mods")) return;
	if(!step["mods"].is_string() || !detail::parseModifiers(step["mods"].get<std::string>()))
		fail(place + ".mods", R"(expected modifier keys joined by '+': shift, ctrl, alt, cmd, mod ("alt+shift"))");
}

/// Checks a pointer step: move, click, press or release, with a target.
/// @param step The step.
/// @param kind Its kind.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkPointer(const json& step, std::string_view kind, const std::string& place) {
	onlyKeys(step, {kind, "nth", "mods", "note"}, place);
	checkTarget(step[std::string(kind)], place + "." + std::string(kind));
	checkModifiers(step, place);
}

/// Checks a drag: from a target to another, in a number of moves, over "ms" and still for "hold" before the release.
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkDrag(const json& step, const std::string& place) {
	onlyKeys(step, {"drag", "to", "nth", "toNth", "moves", "ms", "hold", "mods", "note"}, place);
	checkTarget(step["drag"], place + ".drag");
	checkModifiers(step, place);
	if(!step.contains("to")) fail(place, R"("drag" needs "to": where to drop)");
	checkTarget(step["to"], place + ".to");
	if(step.contains("toNth") && (!step["toNth"].is_number_integer() || step["toNth"].get<long long>() < 0 ||
	                              step["toNth"].get<long long>() > 1000000))
		fail(place + ".toNth", "expected a whole number from 0");
	if(step.contains("moves") && (!step["moves"].is_number_integer() || step["moves"].get<long long>() < 1 ||
	                              step["moves"].get<long long>() > detail::maxDragMoves))
		fail(place + ".moves", "expected a whole number from 1 to " + std::to_string(detail::maxDragMoves));
	for(const char* timing : {"ms", "hold"})
		if(step.contains(timing) && (!step[timing].is_number() || !(step[timing].get<double>() >= 0.0) ||
		                             step[timing].get<double>() > detail::maxDragMs))
			fail(place + "." + timing,
			     "expected milliseconds from 0 to " + std::to_string(static_cast<int>(detail::maxDragMs)));
}

/// Checks the numbers a step may have, each in a range.
/// @param step The step.
/// @param names Their keys.
/// @param least The least each may be.
/// @param most The most.
/// @param place The step's place.
/// @throws DocumentError If one isn't a number in the range.
void checkRange(const json& step, std::initializer_list<const char*> names, double least, double most,
                const std::string& place) {
	for(const char* name : names)
		if(step.contains(name) &&
		   (!step[name].is_number() || !(step[name].get<double>() >= least) || !(step[name].get<double>() <= most)))
			fail(place + "." + name, std::format("expected a number from {} to {}", least, most));
}

/// Checks the step of a finger: tap, longPress, swipe or pinch, with a target.
/// @param step The step.
/// @param kind Its kind.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkTouch(const json& step, std::string_view kind, const std::string& place) {
	if(kind == "swipe") onlyKeys(step, {kind, "dx", "dy", "ms", "rest", "hold", "nth", "note"}, place);
	else if(kind == "pinch") onlyKeys(step, {kind, "factor", "dx", "dy", "ms", "nth", "note"}, place);
	else onlyKeys(step, {kind, "nth", "note"}, place);
	checkTarget(step[std::string(kind)], place + "." + std::string(kind));
	checkRange(step, {"dx", "dy"}, -detail::maxWindowSide, detail::maxWindowSide, place);
	checkRange(step, {"ms", "rest", "hold"}, 0.0, detail::maxDragMs, place);
	checkRange(step, {"factor"}, 1.0 / static_cast<double>(detail::maxPinchFactor), detail::maxPinchFactor, place);
}

/// Checks the device a step says the window is on.
/// @param value { "pointer", "kind", "browser", "safeArea" }, at least one.
/// @param at Its place.
/// @throws DocumentError If it is malformed.
void checkDevice(const json& value, const std::string& at) {
	if(!value.is_object() || value.empty())
		fail(at, R"(expected {"pointer": "touch", "kind": "phone", "browser": true, "safeArea": {"bottom": 34}}, )"
		         "or some of them");
	onlyKeys(value, {"pointer", "kind", "browser", "safeArea"}, at);
	if(value.contains("browser") && !value["browser"].is_boolean()) fail(at + ".browser", "expected true or false");
	if(value.contains("pointer") && value["pointer"] != "mouse" && value["pointer"] != "touch")
		fail(at + ".pointer", R"(expected "mouse" or "touch")");
	if(value.contains("kind") && value["kind"] != "desktop" && value["kind"] != "tablet" && value["kind"] != "phone")
		fail(at + ".kind", R"(expected "desktop", "tablet" or "phone")");
	if(!value.contains("safeArea")) return;
	if(!value["safeArea"].is_object()) fail(at + ".safeArea", "expected top, right, bottom and left, in window units");
	onlyKeys(value["safeArea"], {"top", "right", "bottom", "left"}, at + ".safeArea");
	checkRange(value["safeArea"], {"top", "right", "bottom", "left"}, 0.0, detail::maxWindowSide, at + ".safeArea");
}

/// Checks a stroke: the points the pointer goes through with the left button down, [x, y] each in window units.
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkStroke(const json& step, const std::string& place) {
	onlyKeys(step, {"stroke", "mods", "note"}, place);
	checkModifiers(step, place);
	const json& points = step["stroke"];
	if(!points.is_array() || points.size() < 2 || points.size() > detail::maxStrokePoints)
		fail(place + ".stroke",
		     "expected 2 to " + std::to_string(detail::maxStrokePoints) + " points, [[x, y], ...] in window units");
	const auto coordinate = [](const json& value) {
		return value.is_number() && std::isfinite(value.get<double>()) &&
		       std::abs(value.get<double>()) <= detail::maxWindowSide;
	};
	for(std::size_t index = 0; index < points.size(); ++index)
		if(!points[index].is_array() || points[index].size() != 2 || !std::ranges::all_of(points[index], coordinate))
			fail(std::format("{}.stroke[{}]", place, index),
			     "expected [x, y], numbers from -" + std::to_string(detail::maxWindowSide) + " to " +
			         std::to_string(detail::maxWindowSide) + " (window units)");
}

/// Checks a scroll: a target, and dx and dy.
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkScroll(const json& step, const std::string& place) {
	onlyKeys(step, {"scroll", "dx", "dy", "nth", "mods", "note"}, place);
	checkTarget(step["scroll"], place + ".scroll");
	checkModifiers(step, place);
	for(const char* axis : {"dx", "dy"})
		if(step.contains(axis) && !step[axis].is_number()) fail(place + "." + axis, "expected a number");
}

/// Checks a resize: [width, height].
/// @param value The size.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkSize(const json& value, const std::string& place) {
	const auto side = [](const json& length) {
		return length.is_number_integer() && length.get<long long>() >= 1 &&
		       length.get<long long>() <= detail::maxWindowSide;
	};
	if(!value.is_array() || value.size() != 2 || !std::ranges::all_of(value, side))
		fail(place, "expected [width, height], whole numbers from 1 to " + std::to_string(detail::maxWindowSide));
}

/// Checks an action step: its name, and the event it runs with.
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkAction(const json& step, const std::string& place) {
	onlyKeys(step, {"action", "event", "note"}, place);
	if(!step["action"].is_string() || step["action"].get<std::string>().empty())
		fail(place + ".action", "expected the name of an action");
	if(step.contains("event") && !step["event"].is_object()) fail(place + ".event", "expected an object");
}

/// Checks a command step: the command, the arguments it runs with, the author it runs as, and the verdict it
/// expects instead of running.
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkCommand(const json& step, const std::string& place) {
	onlyKeys(step, {"command", "with", "as", "verdict", "note"}, place);
	const json& name = step["command"];
	if(!name.is_string() || name.get_ref<const std::string&>().empty() ||
	   name.get_ref<const std::string&>().size() > detail::maxCommandNameBytes)
		fail(place + ".command",
		     "expected the name of a command, at most " + std::to_string(detail::maxCommandNameBytes) + " bytes");
	if(step.contains("with") && !step["with"].is_object()) fail(place + ".with", "expected an object of arguments");
	if(step.contains("as") && !detail::isAuthorName(step["as"]))
		fail(place + ".as", R"(expected an author, like "agent" or "agent/helper": 1 to )" +
		                        std::to_string(detail::maxAuthorBytes) + " printable bytes");
	if(step.contains("verdict")) {
		const json& verdict = step["verdict"];
		if(!verdict.is_string() || !std::ranges::contains(std::array<std::string_view, 4>{"allow", "ask", "person", "deny"},
		                                                     verdict.get_ref<const std::string&>()))
			fail(place + ".verdict", R"(expected "allow", "ask", "person" or "deny")");
	}
}

/// Checks the text a `type` step types.
/// @param value The text.
/// @param at Its place.
/// @throws DocumentError If it isn't text, or is too long.
void checkTyped(const json& value, const std::string& at) {
	if(!value.is_string() || value.get<std::string>().size() > detail::maxTypedBytes)
		fail(at, "expected text, at most " + std::to_string(detail::maxTypedBytes) + " bytes");
}

/// Checks the key a `key` step presses.
/// @param value The key's name, with modifiers.
/// @param at Its place.
/// @throws DocumentError If it isn't a key.
void checkKeyName(const json& value, const std::string& at) {
	if(!value.is_string() || !detail::parseKey(value.get<std::string>()))
		fail(at, "expected a key: " + detail::keyNames());
}

/// Checks how long a `wait` step waits.
/// @param value The milliseconds.
/// @param at Its place.
/// @throws DocumentError If it isn't a number of milliseconds within the limit.
void checkWait(const json& value, const std::string& at) {
	if(!value.is_number() || value.get<double>() < 0.0 || value.get<double>() > detail::maxWaitMs)
		fail(at, "expected milliseconds, from 0 to " + std::to_string(static_cast<int>(detail::maxWaitMs)));
}

/// Checks the file a `choose` step answers dialogs with.
/// @param value A file name in the run's own folder, or null to cancel.
/// @param at Its place.
/// @throws DocumentError If it is neither.
void checkChosen(const json& value, const std::string& at) {
	if(!value.is_null() && (!value.is_string() || !detail::isSafeFileName(value.get<std::string>())))
		fail(at, "expected a file name of letters, digits, '-', '_' and '.', or null to cancel");
}

/// Checks a `choose` step's "from": a file inside the scenario's screens folder, copied into the run's own
/// folder under the chosen name (a fixture, such as a picture to open).
/// @param step The step.
/// @param place Its place.
/// @throws DocumentError If it isn't a relative path that stays inside that folder, or there is nothing to name.
void checkChosenFrom(const json& step, const std::string& place) {
	if(!step.contains("from")) return;
	const json& from = step["from"];
	const std::string at = place + ".from";
	if(step["choose"].is_null()) fail(at, "needs a file name to copy it to");
	if(!from.is_string() || from.get_ref<const std::string&>().empty() ||
	   from.get_ref<const std::string&>().size() > 256)
		fail(at, "expected a path of 1 to 256 bytes");
	const std::filesystem::path path(from.get<std::string>());
	if(path.is_absolute() || path.has_root_name() || path.has_root_directory())
		fail(at, "expected a path relative to the scenario's screens folder");
	for(const std::filesystem::path& part : path)
		if(part == "..") fail(at, "must stay inside the scenario's screens folder (no '..')");
}

/// Checks the steps whose one value says it all: type, key, revision, propose, resize, device, wait, capture,
/// choose, expect.
/// @param step The step.
/// @param kind Its kind.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkValueStep(const json& step, std::string_view kind, const std::string& place) {
	if(kind == "choose") onlyKeys(step, {kind, "from", "note"}, place);
	else onlyKeys(step, {kind, "note"}, place);
	const json& value = step[std::string(kind)];
	const std::string at = place + "." + std::string(kind);
	if(kind == "type") {
		checkTyped(value, at);
	} else if(kind == "key") {
		checkKeyName(value, at);
	} else if(kind == "revision" || kind == "propose") {
		if(!value.is_object()) fail(at, R"(expected a revision: {"message": ..., "set": {...}})");
	} else if(kind == "resize") {
		checkSize(value, at);
	} else if(kind == "device") {
		checkDevice(value, at);
	} else if(kind == "wait") {
		checkWait(value, at);
	} else if(kind == "capture") {
		checkFileName(value, at);
	} else if(kind == "choose") {
		checkChosen(value, at);
		checkChosenFrom(step, place);
	} else {
		checkExpectation(value, at);
	}
}

/// The step kinds: the key that says what a step does. Every step has exactly one, or is only a "note".
constexpr std::array<std::string_view, 24> stepKinds = {
    "capture", "move",   "click",  "rightClick", "press",     "release", "drag",    "stroke",
    "scroll",  "type",   "key",    "revision",   "propose",   "action",  "command", "resize",
    "wait",    "choose", "expect", "tap",        "longPress", "swipe",   "pinch",   "device"};

/// Finds what a step does: the one key of stepKinds it has.
/// @param step The step.
/// @param place Its place.
/// @return The kind, or std::nullopt for a step that is only a "note".
/// @throws DocumentError If it isn't an object, or has no kind or two.
std::optional<std::string_view> kindOf(const json& step, const std::string& place) {
	if(!step.is_object()) fail(place, R"(expected a step: {"click": "#id"}, {"type": "text"}, ...)");
	std::vector<std::string_view> kinds;
	for(const std::string_view kind : stepKinds)
		if(step.contains(std::string(kind))) kinds.push_back(kind);
	if(kinds.empty()) {
		if(step.size() == 1 && step.contains("note")) return std::nullopt;
		fail(place,
		     "unknown step " + toText(step).substr(0, 80) +
		         ": expected one of capture, move, click, rightClick, press, release, drag, stroke, scroll, "
		         "type, key, tap, longPress, swipe, pinch, revision, propose, action, command, resize, device, wait, "
		         "choose, expect");
	}
	if(kinds.size() > 1)
		fail(place, "one step does one thing: '" + std::string(kinds[0]) + "' and '" + std::string(kinds[1]) + "'");
	return kinds[0];
}

/// Checks what a step of a kind gives, by its kind.
/// @param step The step, without its "error".
/// @param kind Its kind.
/// @param place Its place.
/// @throws DocumentError If it is malformed.
void checkKind(const json& step, std::string_view kind, const std::string& place) {
	if(kind == "move" || kind == "click" || kind == "rightClick" || kind == "press" || kind == "release")
		checkPointer(step, kind, place);
	else if(kind == "tap" || kind == "longPress" || kind == "swipe" || kind == "pinch") checkTouch(step, kind, place);
	else if(kind == "drag") checkDrag(step, place);
	else if(kind == "stroke") checkStroke(step, place);
	else if(kind == "scroll") checkScroll(step, place);
	else if(kind == "action") checkAction(step, place);
	else if(kind == "command") checkCommand(step, place);
	else checkValueStep(step, kind, place);
}

/// Checks one step, and tells whether it draws.
/// @param written The step, as written (with its "error", if any).
/// @param place Its place.
/// @return Whether it needs a picture (capture, expect image).
/// @throws DocumentError If it is malformed.
bool checkStep(const json& written, const std::string& place) {
	// "error": the step's handlers fail, with a message holding it (a host without the sign-in a screen asks for)
	json step = written;
	if(const auto error = written.find("error"); error != written.end()) {
		if(!error->is_string() || error->get_ref<const std::string&>().empty())
			fail(place + ".error", "expected a part of the error's message the step's handlers raise");
		step.erase("error");
	}
	const std::optional<std::string_view> found = kindOf(step, place);
	if(!found) {
		if(step.size() != written.size()) fail(place + ".error", "a comment raises no error");
		return false; // a comment
	}
	const std::string_view kind = *found;
	if(step.size() != written.size() && (kind == "expect" || kind == "capture"))
		fail(place + ".error", "only a step that runs handlers raises an error, not '" + std::string(kind) + "'");
	checkNth(step, place);
	checkKind(step, kind, place);
	return kind == "capture" || (kind == "expect" && step["expect"].contains("image"));
}

/// Reads a scenario's scale: a whole number of quarters, so a display set to 125% or 150% has its pictures and
/// the text raster (rounded to a quarter) matches them exactly.
/// @param value The scale.
/// @param place Its place.
/// @return The scale, from 1 to the limit.
/// @throws DocumentError If it isn't a number of quarters in that range.
float readScale(const json& value, const std::string& place) {
	const std::string expected =
	    "expected 1 to " + std::to_string(detail::maxScale) + ", in quarters (1, 1.25, 1.5, ...)";
	if(!value.is_number()) fail(place, expected);
	const double scale = value.get<double>();
	const double quarters = scale * 4.0;
	if(!std::isfinite(scale) || scale < 1.0 || scale > detail::maxScale || quarters != std::floor(quarters))
		fail(place, expected);
	return static_cast<float>(scale);
}

/// Checks a scenario's steps and adds them to it.
/// @param item The scenario's JSON.
/// @param place Its place.
/// @param scenario The scenario, which gets the steps, and whether they need pictures.
/// @throws DocumentError If there are too many steps, or one is malformed.
void readSteps(const json& item, const std::string& place, Scenario& scenario) {
	const json& steps = item.contains("steps") ? item["steps"] : json();
	if(!steps.is_array() || steps.size() > detail::maxSteps)
		fail(place + ".steps", "expected a list of at most " + std::to_string(detail::maxSteps) + " steps");
	for(std::size_t s = 0; s < steps.size(); ++s) {
		if(checkStep(steps[s], place + ".steps[" + std::to_string(s) + "]")) scenario.needsPictures = true;
		scenario.steps.push_back(steps[s]);
	}
}

/// Reads one scenario.
/// @param item The scenario's JSON.
/// @param place Its place.
/// @param screens The folder its screen is in.
/// @param defaultScreen The file's screen, if it names one.
/// @return The scenario.
/// @throws DocumentError If it is malformed.
Scenario readScenario(const json& item, const std::string& place, const std::filesystem::path& screens,
                      const std::optional<std::string>& defaultScreen) {
	if(!item.is_object()) fail(place, R"(expected a scenario: {"name": ..., "steps": [...]})");
	onlyKeys(item, {"name", "screen", "scale", "morph", "note", "steps"}, place);
	Scenario scenario;
	scenario.name = item.contains("name") ? expect::string(item["name"], place + ".name") : "";
	if(!detail::isSafeFileName(scenario.name))
		fail(place + ".name", "expected a name of letters, digits, '-', '_' and '.'");
	const std::optional<std::string> screen =
	    item.contains("screen") ? std::optional(expect::string(item["screen"], place + ".screen")) : defaultScreen;
	if(!screen) fail(place, R"(no "screen": give one here or for the whole file)");
	scenario.screen = screens / *screen;
	if(item.contains("scale")) scenario.scale = readScale(item["scale"], place + ".scale");
	if(item.contains("morph")) scenario.morph = expect::boolean(item["morph"], place + ".morph");
	readSteps(item, place, scenario);
	return scenario;
}

/// Reads the scenarios of a file.
/// @param document The file's JSON.
/// @param folder Where the file is.
/// @return The scenarios.
/// @throws DocumentError If one is malformed.
std::vector<Scenario> readScenarios(const json& document, const std::filesystem::path& folder) {
	const std::filesystem::path screens =
	    folder / (document.contains("screens") ? expect::string(document["screens"], "screens") : std::string("."));
	const std::optional<std::string> defaultScreen =
	    document.contains("screen") ? std::optional(expect::string(document["screen"], "screen")) : std::nullopt;

	const json& list = document.contains("scenarios") ? document["scenarios"] : json();
	if(!list.is_array() || list.empty() || list.size() > detail::maxScenarios)
		fail("scenarios", "expected a list of 1 to " + std::to_string(detail::maxScenarios) + " scenarios");
	std::vector<Scenario> scenarios;
	std::set<std::string, std::less<>> names;
	for(std::size_t i = 0; i < list.size(); ++i) {
		const std::string place = "scenarios[" + std::to_string(i) + "]";
		Scenario scenario = readScenario(list[i], place, screens, defaultScreen);
		if(!names.insert(scenario.name).second)
			fail(place + ".name", "'" + scenario.name + "' is the name of another scenario");
		scenarios.push_back(std::move(scenario));
	}
	return scenarios;
}

/// Puts the file's name in front of an error's place, as the screen loader does.
/// @param path The file.
/// @param message The error, with or without the module's prefix.
/// @return "AffrescoUI scenarios: <file>: <place>: <message>".
std::string inFile(const std::filesystem::path& path, std::string message) {
	for(const std::string_view prefix : {"AffrescoUI scenarios: ", "AffrescoUI screen: "})
		if(message.starts_with(prefix)) message.erase(0, prefix.size());
	return "AffrescoUI scenarios: " + path.filename().string() + ": " + message;
}

} // namespace

ScenarioFile ScenarioFile::parse(std::string_view text, const std::filesystem::path& path) {
	try {
		const notation::Notation written = notation::notationOf(path);
		json document = notation::read(text, written);
		if(!document.is_object()) fail("", R"(expected an object with "scenarios")");
		onlyKeys(document, {"$schema", "format", "version", "note", "screen", "screens", "scenarios"}, "");
		if(document.contains("format") && document["format"] != "affrescoui-scenarios")
			fail("format", R"(expected "affrescoui-scenarios")");
		// No Lisp file was ever version 1, and its name says what it is: it needs neither "format" nor "version"
		if(written == notation::Notation::Lisp && !document.contains("version"))
			document["version"] = format::formatVersion;
		if(!document.contains("version") || (document["version"] != 1 && document["version"] != format::formatVersion))
			fail("version", "expected 1 or 2");
		if(!format::migrate(document).empty())
			log(LogLevel::Info, path.filename().string() +
			                        ": version 1, read as version 2 (affrescoui_convert migrate --write "
			                        "rewrites the file)");
		return {path, readScenarios(document, path.parent_path())};
	} catch(const json::exception& error) { // not JSON, or what parseUntrusted didn't turn into a DocumentError
		throw DocumentError(inFile(path, error.what()));
	} catch(const DocumentError& error) {
		throw DocumentError(inFile(path, error.what()));
	}
}

ScenarioFile ScenarioFile::load(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	if(!file) throw DocumentError("AffrescoUI scenarios: could not read " + path.string());
	return parse(detail::readRest(file, path), path);
}

namespace {

/// How a scenarios file's name ends, in each notation; the Lisp one first, which is preferred.
constexpr std::array<std::string_view, 2> scenarioEndings = {".scenario.lisp", ".scenarios.json"};

} // namespace

std::optional<std::filesystem::path> scenariosBeside(const std::filesystem::path& screen) {
	const std::string name = screen.filename().string();
	for(const std::string_view ending : {".screen.lisp", ".screen.json"}) {
		if(!name.ends_with(ending)) continue;
		const std::string stem = name.substr(0, name.size() - ending.size());
		for(const std::string_view written : scenarioEndings) {
			std::filesystem::path file = screen.parent_path() / (stem + std::string(written));
			std::error_code error;
			if(std::filesystem::is_regular_file(file, error)) return file;
		}
	}
	return std::nullopt;
}

std::vector<std::filesystem::path> scenariosIn(const std::filesystem::path& folder) {
	std::map<std::string, std::filesystem::path> found; // by name, without its ending
	std::error_code error;
	for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder, error)) {
		const std::string name = entry.path().filename().string();
		for(const std::string_view ending : scenarioEndings) {
			if(!name.ends_with(ending) || !entry.is_regular_file(error)) continue;
			std::filesystem::path& file = found[name.substr(0, name.size() - ending.size())];
			if(file.empty() || ending == scenarioEndings.front()) file = entry.path();
		}
	}
	std::vector<std::filesystem::path> files;
	files.reserve(found.size());
	for(const auto& [name, file] : found) files.push_back(file);
	return files;
}

std::string detail::readRest(std::istream& file, const std::filesystem::path& path) {
	std::error_code failed;
	const std::uintmax_t size = std::filesystem::file_size(path, failed);
	std::string text;
	if(!failed && size < text.max_size()) {
		text.resize(static_cast<std::size_t>(size));
		file.read(text.data(), static_cast<std::streamsize>(size));
		text.resize(static_cast<std::size_t>(file.gcount()));
	}
	if(file) text.append(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()); // grown, or no size
	return text;
}

} // namespace affresco::automation
