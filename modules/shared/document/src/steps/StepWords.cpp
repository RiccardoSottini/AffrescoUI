/// @file
/// The words of the built-in steps (StepWords.hpp).

#include "StepWords.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::format {

namespace {

/// The steps the document's own modules run.
/// @return Their groups.
std::vector<StepWords> documentSteps() {
	return {
	    {.name = "state",
		 .steps = {{"set", {"to"}}, {"push", {"value"}}, {"remove", {"at"}}, {"toggle", {}}, {"increment", {"by"}}},
		 .fromInterface = false},
	    {.name = "flow",
		 .steps = {{"if", {"then", "else"}}, {"forEach", {"as", "index", "do"}}, {"while", {"do"}}, {"run", {"with"}}},
		 .fromInterface = false},
	    {.name = "outside",
		 .steps = {{"call", {"with", "into", "onError", "then", "loading", "progress", "timeout"}, true},
		           {"cancel", {}},
		           {"emit", {"data"}},
		           {"send", {"data"}, true},
		           {"connect", {}, true},
		           {"patch", {"message"}, true}},
		 .fromInterface = false},
	    {.name = "services",
		 .steps = {{"invoke",
		            {"with", "into", "append", "keep", "onEvent", "loading", "progress", "timeout", "id", "onDone",
		             "onError"}},
		           {"request",
		            {"with", "into", "append", "keep", "onEvent", "loading", "progress", "timeout", "id", "onDone",
		             "onError"}},
		           {"subscribe", {"with", "do", "append", "keep", "into", "id", "onError"}},
		           {"respond", {"error"}, true}},
		 .fromInterface = false},
	    {.name = "auth",
		 .steps = {{"signIn", {"code", "token", "onDone", "onError"}, true}, {"signOut", {}, true}},
		 .fromInterface = false},
	    {.name = "assistant",
		 .steps = {{"ask", {"into", "options", "attachments", "picks"}, true}, {"cancelAsk", {}, true}},
		 .fromInterface = false},
	    // Listed under "controlSteps" only, as the catalog always has; undoPlan, which only reads, under "steps"
	    {.name = "review",
		 .steps = {{"accept", {"head"}, true, false},
		           {"reject", {"reason"}, true, false},
		           {"preview", {}, true, false},
		           {"endPreview", {}, true, false},
		           {"restore", {}, true, false},
		           {"revert", {"drop", "keep", "head"}, true, false},
		           {"undo", {}, true, false},
		           {"undoPlan", {"into", "drop", "keep", "head", "then", "onError"}, false, true}},
		 .fromInterface = false},
	    // Listed under "controlSteps" only, like the review steps
	    {.name = "runs",
		 .steps = {{"allowRun", {"always", "for"}, true, false},
		           {"denyRun", {"reason"}, true, false},
		           {"undoRun", {}, true, false}},
		 .fromInterface = false},
	    {.name = "time",
		 .steps = {{"after", {"do"}}, {"debounce", {"do"}}, {"animate", {"to", "ms", "easing"}}},
		 .fromInterface = false},
	    {.name = "other",
		 .steps = {{"copy", {}},
		           {"paste", {"into", "onDone", "as"}, true},
		           {"copyImage", {}},
		           {"log", {}},
		           {"stop", {}},
		           {"note", {}}},
		 .fromInterface = false},
	    {.name = "data",
		 .steps = {{"insert", {"value", "values", "into", "then", "onError"}},
		           {"update", {"id", "where", "fields", "into", "then", "onError"}},
		           {"delete", {"id", "where", "into", "then", "onError"}},
		           {"undoData", {"into", "then", "onError"}},
		           {"redoData", {"into", "then", "onError"}},
		           {"importCsv", {"file", "text", "columns", "separator", "atomic", "into", "then", "onError"}}},
		 .fromInterface = false},
	    {.name = "program", .steps = {{"lisp", {"with"}}}, .fromInterface = false},
	    {.name = "loop",
		 .steps = {{"evaluate", {"file", "confirm", "then"}, true},
		           {"propose", {"as", "file", "then", "onError"}, true},
		           {"exportChanges", {"from", "only", "into"}, true},
		           {"runHooks", {"with"}}},
		 .fromInterface = false},
	};
}

/// The steps the interface runs: they need a window, a person or what it draws with.
/// @return Their groups.
std::vector<StepWords> interfaceSteps() {
	return {
	    {.name = "navigation",
		 .steps = {{"focus", {}}, {"scrollTo", {}}, {"navigate", {}}, {"dismiss", {}}},
		 .fromInterface = true},
	    {.name = "editor",
		 .steps = {{"edit",
		            {"in", "line", "column", "toLine", "toColumn", "prefix", "text", "span", "into", "append",
		             "keep"}}},
		 .fromInterface = true},
	    {.name = "keys", .steps = {{"press", {"in", "times"}}}, .fromInterface = true},
	    {.name = "folder", .steps = {{"chooseFolder", {"title", "onDone", "onError"}, true}}, .fromInterface = true},
	    {.name = "file",
		 .steps = {{"saveFile", {"name", "title", "onDone", "onError"}, true},
		           {"openFile", {"extensions", "comments", "as", "title", "onDone", "onError"}, true}},
		 .fromInterface = true},
	    {.name = "export",
		 .steps = {{"export", {"pages", "size", "scale", "title", "name", "onDone", "onError"}, true}},
		 .fromInterface = true},
	    {.name = "scene",
		 .steps = {{"camera", {"view", "frame", "projection", "orbit", "zoom"}},
		           {"transform", {"mode", "axis", "value", "end"}}},
		 .fromInterface = true},
	    {.name = "pick",
		 .steps = {{"pick", {"hint", "into", "many", "onDone", "onCancel"}, true}, {"unpick", {}, true}},
		 .fromInterface = true},
	    {.name = "speech",
		 .steps = {{"listen", {"into", "language", "onDone", "onCancel", "onError"}, true}},
		 .fromInterface = true},
	    {.name = "portal", .steps = {{"portal", {"of", "item"}, true}}, .fromInterface = true},
	    {.name = "view", .steps = {{"form", {}}}, .fromInterface = true},
	    {.name = "windows",
		 .steps = {{"openWindow", {"fullscreen"}}, {"closeWindow", {}}, {"fullscreen", {"of"}, true}, {"openUrl", {}}},
		 .fromInterface = true},
	    {.name = "terminal",
		 .steps = {{"runInTerminal", {"text"}, true}, {"clearTerminal", {}, true}, {"closeTerminal", {}, true}},
		 .fromInterface = true},
	    {.name = "image", .steps = {{"image", {"of", "with", "onError"}}}, .fromInterface = true},
	    {.name = "audio", .steps = {{"audio", {"of", "to", "from", "ms", "onError"}}}, .fromInterface = true},
	    {.name = "attach", .steps = {{"attach", {"into", "onDone", "onError"}, true}}, .fromInterface = true},
	};
}

} // namespace

const std::vector<StepWords>& stepWords() {
	static const std::vector<StepWords> groups = [] {
		std::vector<StepWords> all = documentSteps();
		std::ranges::move(interfaceSteps(), std::back_inserter(all));
		return all;
	}();
	return groups;
}

const StepWords& stepWords(std::string_view group) {
	const auto found = std::ranges::find(stepWords(), group, &StepWords::name);
	if(found == stepWords().end())
		throw std::logic_error("AffrescoUI screen: there are no steps named '" + std::string(group) + "'");
	return *found;
}

const StepType* stepNamed(std::string_view name) {
	for(const StepWords& group : stepWords())
		if(const auto it = std::ranges::find(group.steps, name, &StepType::name); it != group.steps.end()) return &*it;
	return nullptr;
}

} // namespace affresco::format
