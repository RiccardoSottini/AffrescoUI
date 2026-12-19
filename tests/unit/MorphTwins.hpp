#pragma once
/// @file
/// What the proofs of Morph share (morph_settled.cpp, window/morph_settled_pixels.cpp, tests/fuzz/morph.cpp): a
/// description of a window's panels that two runs compare, the frames that run a morph out on a manual clock, the
/// templates in each notation they have, and the changes run on them (the benchmarks' canonical edits,
/// tests/perf/edits, read from there, plus an undo, a restore, a theme switch and a state step under `morph: "all"`).

#include "../perf/ProgramEdits.hpp" // tests/perf: an edit of a program as a revision
#include "Headless.hpp"
#include "Templates.hpp"

#include <affresco/affresco.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <utility>
#include <vector>

namespace affresco::test {

/// How long a morph may run, at most, once its clock moves: the longest duration a node may ask (2,000 ms) and a
/// few frames of room.
inline constexpr double morphLimitMs = 2100.0;

/// A frame's step on the window's clock, the grid scenarios and the controller tick on.
inline constexpr double frameMs = 16.0;

/// morphLimitMs in frames, rounded up.
inline constexpr int morphLimitFrames = static_cast<int>((morphLimitMs + frameMs - 1.0) / frameMs);

/// A text with every commit hash it shows (7 to 40 hexadecimal digits, a digit among them) written "#": a commit's
/// time is the wall clock's second, so two runs a second apart write different hashes for the same history.
/// @param text A label's text.
/// @return The text, hashes masked.
[[nodiscard]] inline std::string withoutHashes(const std::string& text) {
	std::string out;
	std::size_t i = 0;
	while(i < text.size()) {
		std::size_t end = i;
		bool digit = false;
		for(; end < text.size() && std::isxdigit(static_cast<unsigned char>(text[end])) != 0; ++end)
			if(std::isdigit(static_cast<unsigned char>(text[end])) != 0) digit = true;
		const bool word = (i == 0 || std::isalnum(static_cast<unsigned char>(text[i - 1])) == 0) &&
		                  (end == text.size() || std::isalnum(static_cast<unsigned char>(text[end])) == 0);
		if(end - i >= 7u && end - i <= 40u && digit && word) out += '#';
		else out.append(text, i, std::max(end - i, std::size_t{1}));
		i = std::max(end, i + 1u);
	}
	return out;
}

/// Whether a panel is a label showing a commit hash: its width follows the hash's glyphs, which differ between runs.
/// @param panel The panel.
/// @return Whether it is.
[[nodiscard]] inline bool showsHash(const Panel& panel) {
	const auto* label = dynamic_cast<const Label*>(&panel);
	return label != nullptr && withoutHashes(label->text()) != label->text();
}

/// A rectangle as two runs compare it.
/// @param rect The rectangle.
/// @param loose Whether its left and right edges are left out, written "~": they follow a commit hash's glyphs.
/// @return Its left, top, right and bottom edges.
[[nodiscard]] inline std::string describeRect(const Rect& rect, bool loose) {
	return loose ? std::format("~ {} ~ {}", rect.top, rect.bottom)
	             : std::format("{} {} {} {}", rect.left, rect.top, rect.right, rect.bottom);
}

/// Writes one panel, and the panels below it, into a description, one line each.
/// @param panel The panel.
/// @param depth How deep it is, for the indent.
/// @param out The description so far.
/// @param loose Whether its left and right edges are left out, as they follow a commit hash's glyphs: it shows one,
///   or comes after a sibling that does, or is inside such a panel (see showsHash()).
inline void describePanel(const Panel& panel, int depth, std::string& out, bool loose = false) {
	loose = loose || showsHash(panel);
	const Rect& frame = panel.frame();
	const Rect& bounds = panel.bounds();
	const Color color = panel.color();
	const Color border = panel.borderColor();
	const CornerRadii& radii = panel.cornerRadii();
	const Affine2& transform = panel.transform();
	out += std::format("{:{}}{} #{} frame {} bounds {} color {} {} {} {} border {} {} {} {} {} "
	                   "radii {} {} {} {} opacity {} {} transform {} {} {} {} {} {} scroll {} {} {}{}{}",
	                   "", depth, typeid(panel).name(), panel.id(), describeRect(frame, loose),
	                   describeRect(bounds, loose), color.r, color.g, color.b, color.a, panel.borderWidth(), border.r,
	                   border.g, border.b, border.a, radii.topLeft, radii.topRight, radii.bottomRight, radii.bottomLeft,
	                   panel.opacity(), panel.drawnOpacity(), transform.a, transform.b, transform.c, transform.d,
	                   transform.tx, transform.ty, panel.scrollOffset().x, panel.scrollOffset().y,
	                   panel.isVisible() ? "visible" : "hidden", panel.isShown() ? " shown" : "",
	                   panel.hasPresentation() ? " PRESENTED" : "");
	if(const auto* label = dynamic_cast<const Label*>(&panel)) {
		const Color text = label->textColor();
		out += std::format(" text \"{}\" {} {} {} {}", withoutHashes(label->text()), text.r, text.g, text.b, text.a);
	}
	out += '\n';
	bool after = loose; // a row lays out the siblings after a hash where its width ends
	for(const auto& child : panel.children()) {
		describePanel(*child, depth + 1, out, after);
		after = after || showsHash(*child);
	}
}

/// The window areas a commit hash decides, as describePanel() leaves them loose: each shown label with a hash, the
/// siblings after it and everything inside those, by their screen bounds with a pixel around for the glyphs' edges.
/// @param panel The panel.
/// @param out Gets the areas, in window units.
/// @param loose Whether the panel follows a hash's glyphs already (a sibling before it, or a panel around it, shows
/// one).
inline void hashAreas(const Panel& panel, std::vector<Rect>& out, bool loose = false) {
	loose = loose || showsHash(panel);
	if(!panel.isShown()) return;
	if(loose) {
		const Rect area = panel.screenBounds();
		out.push_back({area.left - 1.0f, area.top - 1.0f, area.right + 1.0f, area.bottom + 1.0f});
	}
	bool after = loose;
	for(const auto& child : panel.children()) {
		hashAreas(*child, out, after);
		after = after || showsHash(*child);
	}
}

/// Waits out the last seconds of a minute, so a change's commits on both twins carry the same minute. Commits are
/// stamped by the wall clock, and a review history shows them to the minute, so twins a minute apart would differ.
inline void awayFromMinuteTurn() {
	using namespace std::chrono;
	const auto now = system_clock::now();
	const auto intoMinute = now.time_since_epoch() % minutes(1);
	if(intoMinute >= seconds(55)) std::this_thread::sleep_for(minutes(1) - intoMinute + milliseconds(10));
}

/// What a window shows, as two runs compare it: each panel's type, id, frame, bounds, look (colours, border, radii,
/// opacity, transform), scroll, visibility, text, and whether a presentation is still set on it. Laid out first. A
/// commit hash is masked, with the left and right edges its glyphs decide (describePanel()).
/// @param window The window.
/// @return One line per panel, in tree order.
[[nodiscard]] inline std::string panelsOf(Window& window) {
	window.runDeferredTasks();
	static_cast<void>(window.panelAt({})); // lays out
	std::string out;
	describePanel(window.root(), 0, out);
	return out;
}

/// Runs frames on a window's clock, a frame step apart, until its morph ends, for at most morphLimitMs.
/// @param clock The window's clock.
/// @param window The window.
/// @param frame What a frame is: Window::render() by default.
/// @return Whether the morph ended in that time.
inline bool runOutMorph(
    detail::ManualClock& clock, Window& window,
    const std::function<void(Window&)>& frame = [](Window& shown) { shown.render(); }) {
	frame(window); // a change waiting for its layout plans its morph here
	for(int run = 0; run < morphLimitFrames && window.morph().running(); ++run) {
		clock.advance(frameMs);
		frame(window);
	}
	return !window.morph().running();
}

/// A template in one notation: the folder that is its app.
struct TemplateNotation {
	std::string name{};             ///< The template's name, e.g. "kanban".
	std::string notation{};         ///< "json" or "lisp".
	std::filesystem::path folder{}; ///< Its folder, e.g. examples/flow/json.
	std::filesystem::path edits{};  ///< Its canonical edits (tests/perf/edits, by its name); empty if it has none.
	std::filesystem::path programEdits{}; ///< The same for its program (tests/perf/edits/program); empty if none.
};

/// Every template of examples/templates.json, in each notation it is written in: its listed folder, and the twin
/// beside it ("json" beside "lisp", and the other way round) where there is one.
/// @param examples The examples folder; the canonical edits are in tests/perf/edits beside it.
/// @return They, by name, then notation.
[[nodiscard]] inline std::vector<TemplateNotation> templateNotations(const std::filesystem::path& examples) {
	const std::filesystem::path editsFolder = examples.parent_path() / "tests" / "perf" / "edits";
	std::vector<TemplateNotation> found;
	for(const std::string& name : templateNames(examples)) {
		const std::filesystem::path listed = templateDirectory(examples, name);
		const auto existing = [](const std::filesystem::path& file) {
			return std::filesystem::exists(file) ? file : std::filesystem::path();
		};
		const std::filesystem::path edits = existing(editsFolder / (name + ".json"));
		const std::filesystem::path programEdits = existing(editsFolder / "program" / (name + ".json"));
		for(const char* notation : {"json", "lisp"}) {
			const std::filesystem::path folder = listed.parent_path() / notation;
			if(std::filesystem::is_directory(folder)) found.push_back({name, notation, folder, edits, programEdits});
		}
	}
	return found;
}

/// Loads a template as the Launcher opens it, with its history in memory and nothing kept on disk.
/// @param folder The template's folder in one notation.
/// @return The screen, not yet built.
[[nodiscard]] inline Screen loadTemplate(const std::filesystem::path& folder) {
	if(std::filesystem::exists(folder / "app.json") || std::filesystem::exists(folder / "app.lisp"))
		return Screen::fromApp(folder, {}, Screen::History::InMemory);
	const std::filesystem::path json = folder / "index.screen.json";
	return Screen::fromFile(std::filesystem::exists(json) ? json : folder / "index.screen.lisp", {},
	                        Screen::History::InMemory);
}

/// One change run on a screen, the same on both runs of a pair.
struct Change {
	std::string name{}; ///< What it is, for the messages: "edit add-column", "undo".
	/// Makes it on a screen and its window; false if refused, with why in its last argument.
	std::function<bool(Screen&, Window&, std::string&)> run{};
};

/// A revision as a change.
/// @param name What it is.
/// @param revision The revision; its author is added when it has none.
/// @return The change.
[[nodiscard]] inline Change revisionChange(std::string name, json revision) {
	if(!revision.contains("author")) revision["author"] = "user";
	return {std::move(name), [text = revision.dump()](Screen& screen, Window&, std::string& error) {
		        return screen.applyRevision(text, &error);
	        }};
}

/// A canonical edit as a change: on a program, the edit of its program where there is one (made from the
/// definitions' texts as they are when it runs, as the benchmarks make it), else the document's.
/// @param name The edit's name.
/// @param edit The document's edit.
/// @param programEdit The program's edit; null if there is none.
/// @return The change.
[[nodiscard]] inline Change editChange(const std::string& name, json edit, json programEdit) {
	edit["author"] = "user";
	return {"edit " + name, [edit = std::move(edit), programEdit = std::move(programEdit)](Screen& screen, Window&,
	                                                                                       std::string& error) {
		        const json& source = screen.versions().sourceDocument();
		        if(programEdit.is_null() || !source.contains("program"))
			        return screen.applyRevision(edit.dump(), &error);
		        try {
			        json revision = bench::programRevision(source, programEdit);
			        revision["author"] = "user";
			        return screen.applyRevision(revision.dump(), &error);
		        } catch(const std::logic_error& failure) {
			        error = failure.what();
			        return false; // an earlier change took the text it replaces: refused on both runs
		        }
	        }};
}

/// Reads a JSON file of edits.
/// @param file The file; empty for none.
/// @return Its edits by name; an empty object for none.
[[nodiscard]] inline json readEdits(const std::filesystem::path& file) {
	if(file.empty()) return json::object();
	std::ifstream in(file);
	return json::parse(in);
}

/// The first state key of a document whose value is a boolean: the one a state step flips.
/// @param state The document's live state, as JSON.
/// @return Its name; empty if there is none.
[[nodiscard]] inline std::string firstBooleanState(const json& state) {
	if(!state.is_object()) return {};
	for(const auto& [key, value] : state.items())
		if(value.is_boolean()) return key;
	return {};
}

/// The patch that switches a template's theme: its state's "theme" flipped between light and dark; else a setting of
/// its state that names one of its themes, set to another; else the document's theme, set to dark.
/// @param state The template's live state when loaded, as JSON.
/// @param themes The themes its document defines, by name; null if it defines none.
/// @return The "set" of a revision.
[[nodiscard]] inline json themeSwitch(const json& state, const json& themes) {
	if(state.contains("theme") && state["theme"].is_string())
		return {{"/state/theme", state["theme"] == "dark" ? "light" : "dark"}};
	const auto other = [&themes](const json& value) -> std::string {
		if(!value.is_string() || !themes.is_object() || !themes.contains(value.get<std::string>())) return {};
		for(const auto& [name, theme] : themes.items())
			if(name != value.get<std::string>()) return name;
		return {};
	};
	for(const auto& [key, group] : state.items()) {
		if(!group.is_object()) continue;
		for(const auto& [setting, value] : group.items())
			if(const std::string name = other(value); !name.empty())
				return {{std::format("/state/{}/{}", key, setting), name}};
	}
	return {{"/theme", "dark"}};
}

/// The changes the proofs run on a template, in order: each canonical edit of the benchmarks (tests/perf/edits,
/// read, not copied; a program's own where it has one), an undo, a restore of the file as loaded, a theme switch, a
/// revision flipping every boolean of the state (and of its objects), then a state step under `morph: "all"`: the root
/// opts in and an action of the proof's own flips the first back (where the state has a boolean and the document takes
/// the action). A change the screen refuses is refused on both runs alike.
/// @param notation The template, in one notation, with its canonical edits.
/// @param state The template's live state when loaded, as JSON (Screen::stateJson()).
/// @param themes The themes its document defines, by name (its "themes"); null if it defines none.
/// @return The changes.
[[nodiscard]] inline std::vector<Change> templateChanges(const TemplateNotation& notation, const json& state,
                                                         const json& themes) {
	std::vector<Change> changes;
	const json edits = readEdits(notation.edits); // named: items() refers to it during the loop
	const json programEdits = readEdits(notation.programEdits);
	for(const auto& [name, edit] : edits.items())
		changes.push_back(editChange(name, edit, programEdits.contains(name) ? programEdits[name] : json()));
	changes.push_back({"undo", [](Screen& screen, Window&, std::string& error) { return screen.undo(&error); }});
	changes.push_back(
	    {"restore", [](Screen& screen, Window&, std::string& error) { return screen.restore(0, &error); }});
	changes.push_back(revisionChange("theme", {{"message", "Switch the theme"}, {"set", themeSwitch(state, themes)}}));
	if(const std::string flag = firstBooleanState(state); !flag.empty()) {
		json flips = json::object();
		for(const auto& [key, value] : state.items()) {
			if(value.is_boolean()) flips["/state/" + key] = !value.get<bool>();
			if(!value.is_object()) continue;
			for(const auto& [inner, nested] : value.items())
				if(nested.is_boolean()) flips[std::format("/state/{}/{}", key, inner)] = !nested.get<bool>();
		}
		changes.push_back(revisionChange("state by revision", {{"message", "Flip the booleans"}, {"set", flips}}));
		changes.push_back(
		    revisionChange("opt in to morph all",
			               {{"message", "Morph the app's own changes"},
			                {"set",
			                 {{"/root/morph", "all"},
			                  {"/actions/morphProof",
			                   json::array({{{"set", "state." + flag}, {"to", "{{!state." + flag + "}}"}}})}}}}));
		changes.push_back({"state step", [](Screen& screen, Window& window, std::string& error) {
			                   if(!screen.documentJson().contains("\"morphProof\"")) {
				                   error = "the document did not take the proof's action";
				                   return false;
			                   }
			                   try {
				                   screen.runAction("morphProof", window.root());
			                   } catch(const DocumentError& failure) {
				                   error = failure.what(); // refused, as on the other run
				                   return false;
			                   }
			                   return true;
		                   }});
	}
	return changes;
}

/// The changes the proofs run on a template as a screen has loaded it.
/// @param notation The template, in one notation, with its canonical edits.
/// @param screen The screen, as loaded.
/// @return The changes (templateChanges).
[[nodiscard]] inline std::vector<Change> templateChanges(const TemplateNotation& notation, const Screen& screen) {
	return templateChanges(notation, json::parse(screen.stateJson()),
	                       json::parse(screen.documentJson()).value("themes", json()));
}

} // namespace affresco::test
