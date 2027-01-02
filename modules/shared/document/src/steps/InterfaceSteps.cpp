/// @file
/// The words of the steps the interface runs: they need a window, a person or what it draws with. They are registered
/// here and not beside their runners, which the interface's modules give (InterfaceParts.hpp): the rules and the
/// checker judge a document by them in a program that holds no interface too, where such a step is refused by name.

#include "InterfaceParts.hpp"
#include "StepRegistry.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The words of the steps that change what the screen shows, and where its person is in it.
/// @return Their groups, without their runners.
std::vector<StepGroup> whatShows() {
	return {
	    {.name = "navigation",
		 .steps = {{.name = "focus", .about = "Gives a node the keyboard.", .kind = StepKind::Free, .stays = true},
		           {.name = "scrollTo", .about = "Scrolls until a node shows.", .kind = StepKind::Free, .stays = true},
		           {.name = "navigate",
		            .about = "Shows another of the screens, or the one before.",
		            .kind = StepKind::Free,
		            .stays = true},
		           {.name = "dismiss", .about = "Closes the open overlays.", .kind = StepKind::Free, .stays = true}},
		 .fromInterface = true},
	    {.name = "view",
		 .steps = {{.name = "form", .about = "Chooses which form of the screen shows.", .kind = StepKind::Free}},
		 .fromInterface = true},
	    {.name = "editor",
		 .steps = {{.name = "edit",
		            .keys = {"in", "line", "column", "toLine", "toColumn", "prefix", "text", "span", "into", "append",
		                     "keep"},
		            .about = "Runs an editor's command.",
		            .kind = StepKind::Free,
		            .stays = true}},
		 .fromInterface = true},
	    {.name = "keys",
		 .steps = {{.name = "press",
		            .keys = {"in", "times"},
		            .about = "Presses keys as the person would type them.",
		            .kind = StepKind::Free,
		            .stays = true}},
		 .fromInterface = true},
	    {.name = "windows",
		 .steps = {{.name = "openWindow",
		            .keys = {"fullscreen"},
		            .about = "Opens a window of the \"windows\" section, or shows it again.",
		            .kind = StepKind::Free},
		           {.name = "closeWindow", .about = "Closes a window.", .kind = StepKind::Free},
		           {.name = "fullscreen",
		            .keys = {"of"},
		            .about = "Makes a window fill its display, or not.",
		            .control = true},
		           {.name = "openUrl", .about = "Opens a web address in the person's browser, once they say yes."}},
		 .fromInterface = true},
	    {.name = "portal",
		 .steps = {{.name = "portal",
		            .keys = {"of", "item"},
		            .about = "Shows a part of the app live in a window of its own.",
		            .control = true,
		            .homeOnly = true}},
		 .fromInterface = true},
	};
}

/// The words of the steps that ask the person for something: a file, a place, words.
/// @return Their groups, without their runners.
std::vector<StepGroup> whatThePersonGives() {
	return {
	    {.name = "attach",
		 .steps = {{.name = "attach",
		            .keys = {"into", "onDone", "onError"},
		            .about = "Has the person choose files to attach.",
		            .control = true,
		            .homeOnly = true,
		            .hostOnly = true,
		            .codedErrors = true}},
		 .fromInterface = true},
	    {.name = "pick",
		 .steps = {{.name = "pick",
		            .keys = {"hint", "into", "many", "onDone", "onCancel"},
		            .about = "Has the person point at a part of the screen, or draw on it.",
		            .control = true},
		           {.name = "unpick", .about = "Forgets what the person pointed at.", .control = true}},
		 .fromInterface = true},
	    {.name = "speech",
		 .steps = {{.name = "listen",
		            .keys = {"into", "language", "onDone", "onCancel", "onError"},
		            .about = "Turns the microphone on or off to write what the person says.",
		            .control = true,
		            .codedErrors = true}},
		 .fromInterface = true},
	    {.name = "folder",
		 .steps = {{.name = "chooseFolder",
		            .keys = {"title", "onDone", "onError"},
		            .about = "Has the person choose the folder a service works in.",
		            .control = true,
		            .homeOnly = true,
		            .codedErrors = true}},
		 .fromInterface = true},
	    {.name = "file",
		 .steps = {{.name = "saveFile",
		            .keys = {"name", "title", "onDone", "onError"},
		            .about = "Writes a value as a file where the person chooses.",
		            .control = true,
		            .homeOnly = true,
		            .codedErrors = true},
		           {.name = "openFile",
		            .keys = {"extensions", "comments", "as", "title", "onDone", "onError"},
		            .about = "Reads a file the person chooses into the state.",
		            .control = true,
		            .homeOnly = true,
		            .codedErrors = true}},
		 .fromInterface = true},
	    {.name = "export",
		 .steps = {{.name = "export",
		            .keys = {"pages", "size", "scale", "title", "name", "onDone", "onError"},
		            .about = "Draws nodes as a file the person saves.",
		            .control = true,
		            .homeOnly = true,
		            .codedErrors = true}},
		 .fromInterface = true},
	};
}

/// The words of the steps on what a node draws or plays: a scene, an image, a sound, a terminal.
/// @return Their groups, without their runners.
std::vector<StepGroup> whatIsDrawn() {
	return {
	    {.name = "scene",
		 .steps = {{.name = "camera",
		            .keys = {"view", "frame", "projection", "orbit", "zoom"},
		            .about = "Moves a scene's camera.",
		            .kind = StepKind::Free},
		           {.name = "transform",
		            .keys = {"mode", "axis", "value", "end"},
		            .about = "Moves, turns or scales a scene's selection after the pointer.",
		            .kind = StepKind::Free,
		            .stays = true}},
		 .fromInterface = true},
	    {.name = "image",
		 .steps = {{.name = "image",
		            .keys = {"of", "with", "onError"},
		            .about = "Runs an operation on an image the screen edits."}},
		 .fromInterface = true},
	    {.name = "audio",
		 .steps = {{.name = "audio",
		            .keys = {"of", "to", "from", "ms", "onError"},
		            .about = "Plays a sound, or changes how it plays.",
		            .kind = StepKind::Free}},
		 .fromInterface = true},
	    {.name = "terminal",
		 .steps = {{.name = "runInTerminal",
		            .keys = {"text"},
		            .about = "Types a line into a terminal's session.",
		            .control = true,
		            .homeOnly = true,
		            .hostOnly = true},
		           {.name = "clearTerminal",
		            .about = "Clears a terminal's session.",
		            .control = true,
		            .homeOnly = true,
		            .hostOnly = true},
		           {.name = "closeTerminal",
		            .about = "Ends a terminal's session.",
		            .control = true,
		            .homeOnly = true,
		            .hostOnly = true}},
		 .fromInterface = true},
	};
}

/// The groups of the interface's steps, without their runners.
/// @return Them.
std::vector<StepGroup> interfaceSteps() {
	std::vector<StepGroup> all = whatShows();
	std::ranges::move(whatThePersonGives(), std::back_inserter(all));
	std::ranges::move(whatIsDrawn(), std::back_inserter(all));
	return all;
}

} // namespace

void registerInterfaceSteps(StepRegistry& registry, std::initializer_list<std::string_view> groups) {
	static const std::vector<StepGroup> all = interfaceSteps();
	for(const std::string_view name : groups) {
		const auto found = std::ranges::find(all, name, &StepGroup::name);
		if(found == all.end())
			throw std::logic_error("AffrescoUI screen: there are no steps named '" + std::string(name) + "'");
		StepGroup group = *found;
		group.run = interfaceRunner(name);
		registry.add(std::move(group));
	}
}

} // namespace affresco::format
