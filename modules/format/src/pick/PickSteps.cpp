/// @file
/// The pick steps: "pick", which lets the person point at an element, or draw on the window, and gives back the
/// engine's record of it; and "unpick", which forgets records. A record says where something is written, never what the
/// app's data is.

#include "Engine.hpp"
#include "Picks.hpp"
#include "draw/Sketches.hpp"

#include "affresco/render/Window.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::size_t maxHint = 200; ///< The longest hint, in bytes (untrusted input).

/// The options of a pick: the panels a node built, captioned with their type, id and definition.
/// @param engine The runtime; outlives the pick (Runtime's destructor cancels it).
/// @param hint The words shown at the top.
/// @return The options.
PickOptions pickOptions(Engine& engine, std::string hint) {
	PickOptions options;
	options.hint = std::move(hint);
	options.candidate = [&engine](Panel* panel) { return pickCandidate(engine, panel); };
	options.caption = [&engine](const Panel& panel) { return pickCaption(engine, panel); };
	return options;
}

/// The options of a drawing: where a mark lands, as it is drawn, and the containers the keys walk.
/// @param engine The runtime; outlives the drawing (Runtime's destructor ends it).
/// @param hint The words shown at the top.
/// @return The options.
SketchOptions sketchOptions(Engine& engine, std::string hint) {
	SketchOptions options;
	options.hint = std::move(hint);
	options.preview = [&engine](const Mark& mark) { return previewOf(engine, mark); };
	options.container = [&engine](Panel* panel) { return placeContainer(engine, panel); };
	return options;
}

/// Writes a record's copy "into" a state path, if the step has one; an error is reported, not thrown (a window's
/// callback runs it).
/// @param engine The runtime.
/// @param into The state path, or std::nullopt.
/// @param copy The copy.
/// @param where The step, for errors.
void writeInto(Engine& engine, const std::optional<json::json_pointer>& into, json copy, const std::string& where) {
	if(!into) return;
	try {
		statePlace(engine.versions.state(), *into, where + ".into") = std::move(copy);
		engine.document.markStateChanged(*into);
	} catch(const DocumentError& error) {
		engine.report(std::string("AffrescoUI screen: ") + error.what());
	}
}

/// Keeps a record the engine made, or each of the first Picks::maxMany of a list of them (`"many"`), and writes its
/// copy without ink "into" a state path. More would push the records before them out of the table, and a request
/// carries no more.
/// @param engine The runtime.
/// @param record What describePick() or describeSketch() made, a list of what describePick() made, or null for none.
/// @param into The state path, or std::nullopt.
/// @param where The step, for errors.
/// @return The copy the state and `result` get (a drawing's without its ink), or null if there was none.
json keep(Engine& engine, json record, const std::optional<json::json_pointer>& into, const std::string& where) {
	if(record.is_null()) return record;
	json copy;
	if(record.is_array()) {
		copy = json::array();
		for(std::size_t i = 0; i < record.size() && i < Picks::maxMany; ++i)
			copy.push_back(engine.picks.add(std::move(record[i])));
	} else {
		copy = withoutInk(engine.picks.add(std::move(record))); // the ink stays in the table
	}
	writeInto(engine, into, copy, where);
	return copy;
}

/// What runs once a pick or a drawing ends: "onDone" with the record as `result`, or "onCancel".
struct Ending {
	Engine& engine;                         ///< The runtime.
	std::weak_ptr<bool> alive;              ///< Gone once the runtime is.
	std::optional<json::json_pointer> into; ///< The state path the record's copy is written into, or none.
	std::string where;                      ///< The step, for errors.
	std::function<void()> picked;           ///< "onDone".
	std::function<void()> cancelled;        ///< "onCancel".
	std::shared_ptr<const Scope> outcome;   ///< The scope both run in: `result` is set in it.

	/// Ends it: keeps the record that @p make makes, and runs "onDone" with it, or "onCancel" if there is none.
	/// @param make Makes the record, or null for none (the person cancelled, or nothing a node built was picked).
	// NOLINTNEXTLINE(bugprone-exception-escape): past its catch, only a report's text throws, if memory runs out
	void operator()(const std::function<json()>& make) const {
		if(!alive.lock()) return;
		engine.picks.ended();
		try {
			json kept = keep(engine, make(), into, where);
			if(kept.is_null()) {
				cancelled();
				return;
			}
			outcome->vars = json{{"result", std::move(kept)}};
			picked();
		} catch(const std::exception& error) { // the window's callback must not throw
			engine.report(std::string("AffrescoUI screen: ") + where + ": " + error.what());
		}
	}
};

/// The records of the panels a pick of several gave (Window::pickMany()): one for each a node built.
/// @param engine The runtime.
/// @param panels The panels picked.
/// @return `[record]`, or null if none has one.
json describePicks(Engine& engine, const std::vector<Panel*>& panels) {
	json records = json::array();
	for(const Panel* panel : panels)
		if(json record = describePick(engine, *panel); !record.is_null()) records.push_back(std::move(record));
	return records.empty() ? json() : records;
}

/// Whether a pick step points at several parts: its "many", true or false (false without it).
/// @param s The step.
/// @return Whether it does.
bool pointsAtMany(const Running& s) {
	if(!s.step.contains("many")) return false;
	const json given = s.value("many");
	if(!given.is_boolean()) fail(s.where + ".many", "must be true or false");
	return given.get<bool>();
}

/// "pick": after the person's own press, the window lets them point at a panel (Window::pick()), at several with
/// `"many": true` (Window::pickMany(): Shift adds one), or draw on it with `"pick": "sketch"` (Window::sketch()). The
/// engine keeps each record (Picks; a drawing's with its ink), writes a copy without ink (a list of them, for many)
/// "into" a state path and runs "onDone" with it as `result`; a cancel runs "onCancel". Without a window (a check, a
/// preview) nothing happens.
/// @param s The step.
/// @return true.
bool pick(const Running& s) {
	const bool drawing = s.value("pick") == "sketch";
	if(!drawing && s.value("pick") != "node") fail(s.where + ".pick", R"(expected "node" or "sketch")");
	const bool many = pointsAtMany(s);
	if(many && drawing) fail(s.where + ".many", R"(is for "pick": "node")");
	std::string hint = s.step.contains("hint") ? string(s.value("hint"), s.where + ".hint") : std::string();
	if(hint.size() > maxHint) fail(s.where + ".hint", "is longer than " + std::to_string(maxHint) + " bytes");
	const std::optional<json::json_pointer> into =
	    s.step.contains("into") ? std::optional<json::json_pointer>(s.target("into")) : std::nullopt;
	s.steps.checkControl(s.where); // a revision can't make the person point or draw for it
	Engine& engine = s.steps.engine();
	if(!engine.window) return true; // a check or a preview: nothing to point at
	// Only the person starts one: a timer, a reply or a peer's message can't put the window in pick mode
	if(!engine.personPressing()) fail(s.where + ".pick", "a pick starts from the person's own input");

	const SharedScope locals = snapshot(s.locals);
	const auto outcome = std::make_shared<const Scope>(Scope{locals.get(), locals, json::object(), {}, {}});
	Ending end{
	    engine,
	    engine.alive,
	    into,
	    s.where,
	    s.steps.later(s.step.value("onDone", json::array()), s.sender, s.event, outcome, s.where + ".onDone"),
	    s.steps.later(s.step.value("onCancel", json::array()), s.sender, s.event, outcome, s.where + ".onCancel"),
	    outcome};
	std::uint64_t id = 0;
	if(drawing) {
		id = engine.window->sketch(sketchOptions(engine, std::move(hint)), [end](std::optional<Sketch> drawn) {
			end([&] { return drawn ? describeSketch(end.engine, *drawn) : json(); });
		});
	} else if(many) {
		id = engine.window->pickMany(pickOptions(engine, std::move(hint)), [end](const std::vector<Panel*>& panels) {
			end([&] { return describePicks(end.engine, panels); });
		});
	} else {
		id = engine.window->pick(pickOptions(engine, std::move(hint)), [end](Panel* panel) {
			end([&] { return panel ? describePick(end.engine, *panel) : json(); });
		});
	}
	if(id == 0) fail(s.where + ".pick", "a pick or a drawing is already in progress");
	engine.picks.started(id, drawing);
	return true;
}

/// "unpick": forgets the records it names (an id, or a list of them); an unknown id is ignored.
/// @param s The step.
/// @return true.
bool unpick(const Running& s) {
	s.steps.checkControl(s.where); // what the person pointed at is theirs to drop
	const json given = s.value("unpick");
	if(!given.is_string() && !given.is_array()) fail(s.where + ".unpick", "expected a pick's id, or a list of them");
	for(const json& id : given.is_array() ? given : json::array({given})) {
		if(!id.is_string()) fail(s.where + ".unpick", "expected pick ids");
		s.steps.engine().picks.remove(id.get_ref<const std::string&>());
	}
	return true;
}

/// Runs a pick step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runPickStep(const Running& s) {
	if(s.step.contains("pick")) return pick(s);
	if(s.step.contains("unpick")) return unpick(s);
	return std::nullopt;
}

} // namespace

void registerPickSteps(StepRegistry& registry) {
	registry.add({"pick", {{"pick", {"hint", "into", "many", "onDone", "onCancel"}, true}, {"unpick", {}, true}}, runPickStep});
}

} // namespace affresco::format
