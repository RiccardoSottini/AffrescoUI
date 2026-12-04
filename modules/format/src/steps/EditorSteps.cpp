/// @file
/// @brief The step that runs a code editor's command, types text or cuts a span: edit.

#include "Engine.hpp"

#include "affresco/render/Controls.hpp"
#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace affresco::format {

namespace {

/// @brief The furthest line or column a step names, past any text's end: a size holds it, and a double counts to it
/// exactly.
constexpr double furthestPlace = 4503599627370496.0; // 2^52

/// @brief A line or a column a step names, counted from 1, as a count from 0: below 1 as the first, past
/// furthestPlace as it. Read as a float, as number() reads one, but a value no float holds (or not a number at all,
/// NaN) is kept to the range first, so the count is always one a size holds.
/// @param value The value.
/// @param path Its place, for the error.
/// @return The count from 0.
/// @throws DocumentError If it is not a number.
std::size_t countFromOne(const json& value, const std::string& path) {
	if(!value.is_number()) fail(path, "expected a number");
	const double given = value.get<double>();
	const auto read = static_cast<double>(static_cast<float>(std::clamp(given, -1e30, 1e30))); // NaN stays NaN
	if(!(read > 1.0)) return 0;                                                                // NaN too
	return static_cast<std::size_t>(std::min(read, furthestPlace) - 1.0);
}

/// @brief A place in the text given by the step, counted from 1 as "caret" shows it.
/// @param s The step.
/// @param line The key of the line.
/// @param column The key of the column.
/// @param otherwise The place when the step has no line.
/// @return The place, counted from 0.
TextPosition placeOf(const Running& s, const char* line, const char* column, TextPosition otherwise) {
	if(!s.step.contains(line)) return otherwise;
	// A number of the step, counted from 1, as a count from 0
	const auto fromOne = [&s](const char* key) { return countFromOne(s.value(key), s.where + "." + key); };
	return {fromOne(line), s.step.contains(column) ? fromOne(column) : 0};
}

/// @brief "type": "text" at the caret of an editor or a text field, over its selection, at once; with "line" (and
/// "column", "toLine", "toColumn", from 1), an editor's text over that range instead.
/// @param s The step.
void typeText(const Running& s) {
	const std::string utf8 = string(s.value("text"), s.where + ".text");
	Panel* panel = stepTarget(s);
	if(!panel) return;
	if(auto* editor = dynamic_cast<TextEditor*>(panel)) {
		if(s.step.contains("line")) {
			const TextPosition at = placeOf(s, "line", "column", {});
			editor->selectRange(at, placeOf(s, "toLine", "toColumn", at));
		}
		editor->insertText(utf8);
	} else if(auto* field = dynamic_cast<TextArea*>(panel)) field->insertText(utf8);
	else fail(s.where + ".in", "is not an editor or a text field");
}

/// @brief The span a "cut" takes from an editor.
/// @param editor The editor.
/// @param kind "lineEnd", "word", "selection" or "line".
/// @param where The step's place, for errors.
/// @return Its start and end, start first.
std::pair<TextEditor::Position, TextEditor::Position> cutSpan(const TextEditor& editor, const std::string& kind,
                                                              const std::string& where) {
	using Position = TextEditor::Position;
	const Position caret = editor.caret();
	const std::size_t lines = editor.model().lineCount();
	const std::size_t length = editor.model().lineLength(caret.line);
	if(kind == "lineEnd") { // to the end of the line, or its break when the caret is there already
		const Position end{caret.line, length};
		return {caret, caret == end ? editor.nextPosition(caret, true, false) : end};
	}
	if(kind == "word") return {caret, editor.nextPosition(caret, true, true)};
	if(kind == "selection") {
		const Position anchor = editor.anchor();
		return anchor < caret ? std::pair{anchor, caret} : std::pair{caret, anchor};
	}
	if(kind == "line") { // the whole line and its break; the last line takes the break before it
		if(caret.line + 1 < lines) return {Position{caret.line, 0}, Position{caret.line + 1, 0}};
		if(caret.line == 0) return {Position{0, 0}, Position{0, length}};
		return {Position{caret.line - 1, editor.model().lineLength(caret.line - 1)}, Position{caret.line, length}};
	}
	fail(where + ".span", "must be \"lineEnd\", \"word\", \"selection\" or \"line\"");
}

/// @brief Takes a span of text out of an editor or a text field, for a cut.
/// @param panel The editor or the field.
/// @param kind The span: "line", "lineEnd", "word" or "selection" (a text field takes only a "line").
/// @param keep Whether the text stays where it is.
/// @param where The step's place, for errors.
/// @return What it took.
/// @throws DocumentError If the panel isn't one, or the span isn't.
std::string takeSpan(Panel& panel, const std::string& kind, bool keep, const std::string& where) {
	std::string taken;
	if(auto* editor = dynamic_cast<TextEditor*>(&panel)) {
		const auto [from, to] = cutSpan(*editor, kind, where);
		taken = keep || editor->readOnly() ? editor->textBetween(from, to) : editor->removeText(from, to);
	} else if(auto* field = dynamic_cast<TextArea*>(&panel)) {
		if(kind != "line" && kind != "lineEnd" && kind != "word" && kind != "selection")
			fail(where + ".span", "must be \"lineEnd\", \"word\", \"selection\" or \"line\"");
		if(kind == "line") taken = keep ? field->text() : field->removeLast(field->text().size());
	} else {
		fail(where + ".in", "is not an editor or a text field");
	}
	return taken;
}

/// @brief Puts what a cut took into its "into" place of the state, added to its text with "append".
/// @param s The step.
/// @param taken What it took.
/// @param append Whether it is added to the place's text.
void cutInto(const Running& s, const std::string& taken, bool append) {
	const std::string& where = s.where;
	Engine& engine = s.steps.engine();
	const json::json_pointer pointer = s.target("into");
	json& place = statePlace(engine.versions.state(), pointer, where + ".into");
	json result = append && place.is_string() ? json(place.get<std::string>() + taken) : json(taken);
	engine.document.spendBytes(result, where + ".into");
	expect::shallowEnough(result, pointerDepth(pointer), where + ".into");
	place = std::move(result);
	engine.document.markStateChanged(pointer);
}

/// @brief "cut": a "span" of an editor (or the whole of a text field, for "line"), removed unless "keep", to "into"
/// (added to its text with "append") or else the clipboard, at once.
/// @param s The step.
void cut(const Running& s) {
	const std::string& where = s.where;
	const std::string kind = s.step.contains("span") ? string(s.value("span"), where + ".span") : "selection";
	const bool keep = s.step.contains("keep") && boolean(s.value("keep"), where + ".keep");
	const bool append = s.step.contains("append") && boolean(s.value("append"), where + ".append");
	Panel* panel = stepTarget(s);
	if(!panel) return;
	const std::string taken = takeSpan(*panel, kind, keep, where);
	if(!s.step.contains("into")) {
		if(!taken.empty()) s.steps.engine().window->setClipboardText(taken);
		return;
	}
	cutInto(s, taken, append);
}

/// @brief "edit": a command of a code editor by id ("in", else the focused one), once the event is handled, so the
/// editor has its text; "type" and "cut" act at once, so the steps after them see what they did.
/// @param s The step.
void edit(const Running& s) {
	const std::string command = text(s.value("edit"));
	if(command == "type") return typeText(s);
	if(command == "cut") return cut(s);
	const auto& names = TextEditor::commandNames();
	if(command != "goTo" && command != "select" && std::ranges::find(names, command) == names.end())
		fail(s.where + ".edit", "unknown command '" + command + "'");
	std::string id;
	if(s.step.contains("in")) {
		id = text(s.value("in"));
		if(id.starts_with('#')) id.erase(0, 1);
	}
	const TextPosition at = placeOf(s, "line", "column", {});
	const TextPosition to = placeOf(s, "toLine", "toColumn", at);
	const std::string prefix = s.step.contains("prefix") ? text(s.value("prefix")) : "//";
	Engine& engine = s.steps.engine();
	if(!engine.window) return;
	engine.scheduler.defer([&engine, id, command, at, to, prefix] {
		Panel* panel = id.empty() ? engine.window->focusedPanel() : engine.window->root().findById(id);
		auto* editor = dynamic_cast<TextEditor*>(panel);
		if(!editor) return;
		if(command == "goTo") editor->selectRange(at, at);
		else if(command == "select") editor->selectRange(at, to);
		else if(command == "toggleComment") editor->toggleComment(prefix);
		else editor->runCommand(command);
	});
}

/// @brief Runs the editor step, if the step is one.
/// @param s The step.
/// @return Whether to go on, or nothing if not an editor step.
std::optional<bool> runEditorStep(const Running& s) {
	if(!s.step.contains("edit")) return std::nullopt;
	edit(s);
	return true;
}

} // namespace

void registerEditorSteps(StepRegistry& registry) {
	registry.add({"editor",
	              {{"edit",
	                {"in", "line", "column", "toLine", "toColumn", "prefix", "text", "span", "into", "append", "keep"}}},
	              runEditorStep});
}

} // namespace affresco::format
