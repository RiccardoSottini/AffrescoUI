/// @file
/// The other steps: log, stop, note, and those of the clipboard, whose work is the interface's (ClipboardSteps.cpp).

#include "Engine.hpp"
#include "InterfaceParts.hpp"

#include "affresco/core/Log.hpp"

#include <string>

namespace affresco::format {

namespace {

/// Runs copy (to the clipboard), paste (from it), log (a debug message), stop (ends the action) or note (a
/// comment).
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runOtherStep(const Running& s) {
	const json& step = s.step;
	for(const char* key : {"copy", "paste", "copyImage"}) {
		if(!step.contains(key)) continue;
		if(const StepGroupRunner clipboard = interfaceRunner("clipboard")) return clipboard(s);
		fail(s.where, "\"" + std::string(key) + "\" needs the interface, which this program doesn't hold");
	}
	if(step.contains("log")) {
		log(LogLevel::Debug, "AffrescoUI screen log: " + text(s.value("log")));
		return true;
	}
	if(step.contains("stop")) return false;
	if(step.contains("note")) return true; // a comment
	return std::nullopt;
}

} // namespace

void registerOtherSteps(StepRegistry& registry) {
	registry.add(
	    {.name = "other",
		 .steps =
		     {{.name = "copy", .about = "Puts a text on the clipboard.", .kind = StepKind::Free},
		      {.name = "paste",
		       .keys = {"into", "onDone", "as"},
		       .about = "Reads the clipboard's text or picture, on the person's own press.",
		       .control = true},
		      {.name = "copyImage", .about = "Puts a picture of the screen on the clipboard."},
		      {.name = "log", .about = "Writes a message in the debug log.", .kind = StepKind::Free, .stays = true},
		      {.name = "stop", .about = "Ends the action.", .kind = StepKind::Free, .stays = true},
		      {.name = "note",
		       .about = "Says something about the steps; it does nothing.",
		       .kind = StepKind::Free,
		       .stays = true}},
		 .run = runOtherStep});
}

} // namespace affresco::format
