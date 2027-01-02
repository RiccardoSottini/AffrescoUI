/// @file
/// The control scan (RulesControl.hpp): what in a document can control changes or reach the outside world.

#include "RulesControl.hpp"

#include "CheckerShapes.hpp"
#include "ContributionPoints.hpp"
#include "Library.hpp"
#include "Limits.hpp"
#include "ProgramRules.hpp"

#include <affresco/lisp/DefForms.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// Steps that control changes: a revision may never add or alter them (it could otherwise approve itself).
/// "ask" and "cancelAsk" reach the agents: the person's request, which an agent may act on, is never a revision's.
/// "pick" and "unpick" are the person pointing at what an agent then reads: never a revision's to start or drop.
/// "fullscreen", a step's or an openWindow's, fills the display, where a screen could look like the system.
/// "paste" reads what the person copied, which a revision must never get to read for an agent.
/// "listen" turns the person's microphone on.
/// "portal" opens windows over the person's desktop.
constexpr std::array<std::string_view, 36> controlSteps{
    "accept",     "reject",   "preview", "endPreview",    "restore",       "revert",
    "undo",       "patch",    "call",    "send",          "connect",       "respond",
    "signIn",     "signOut",  "ask",     "cancelAsk",     "chooseFolder",  "attach",
    "saveFile",   "openFile", "export",  "runInTerminal", "clearTerminal", "closeTerminal",
    "fullscreen", "evaluate", "propose", "exportChanges", "pick",          "unpick",
    "allowRun",   "denyRun",  "undoRun", "paste",         "portal",        "listen"};

/// Whether an object is an "image" step that shows a file dialog: "open" (unless from an asset) or "save", or an
/// operation computed at run time, which may be either.
/// @param step The object.
/// @return true if it is.
bool imageDialog(const json& step) {
	const auto operation = step.find("image");
	if(operation == step.end() || !operation->is_string()) return false;
	const std::string& name = operation->get_ref<const std::string&>();
	if(name.contains("{{")) return step.contains("of") || step.contains("with");
	const auto with = step.find("with");
	const bool fromAsset = with != step.end() && with->is_object() && with->contains("asset");
	return name == "save" || (name == "open" && !fromAsset);
}

/// The most uses of the document's own components one use is expanded through to be scanned; past them, it may
/// run a control step.
constexpr std::size_t maxExpansions = 64;

/// The most bytes one scan expands the document's components to, over all their uses: as many as the largest
/// document has. Past them, a use may run a control step. Each use copies its component, and a few MiB used a few
/// thousand times would be GiBs.
constexpr std::size_t maxExpandedBytes = maxDocumentBytes;

/// Whether a key's string value names an action to run: an event handler ("onClick"), "do", "onLoad", "run".
/// @param key The key.
/// @return true if it does.
bool namesAction(std::string_view key) {
	const bool handler = key.size() > 2 && key.starts_with("on") && std::isupper(static_cast<unsigned char>(key[2]));
	return handler || key == "do" || key == "run";
}

/// Whether a value computes anything: a string with "{{" in it, at any depth.
/// @param value The value.
/// @return true if it does.
bool computes(const json& value) {
	if(value.is_string()) return value.get_ref<const std::string&>().contains("{{");
	if(value.is_structured()) return std::ranges::any_of(value, computes);
	return false;
}

/// Puts a component's parameters in place of the strings that only name one ("{{label}}"), as using it does.
/// @param value The component's node, or a value in it.
/// @param parameters The parameters: the component's defaults, then the use's "with".
/// @param room How many more bytes the parameters put in may take; lowered by theirs.
/// @return false if they would take more (the value is then only partly substituted).
bool substitute(json& value, const json& parameters, std::size_t& room) {
	if(value.is_structured()) {
		for(json& item : value)
			if(!substitute(item, parameters, room)) return false;
		return true;
	}
	if(!value.is_string()) return true;
	std::string_view name = value.get_ref<const std::string&>();
	if(name.size() < 4 || !name.starts_with("{{") || !name.ends_with("}}")) return true;
	name = name.substr(2, name.size() - 4);
	name.remove_prefix(std::min(name.find_first_not_of(" \t"), name.size()));
	name.remove_suffix(name.size() - std::min(name.find_last_not_of(" \t") + 1, name.size()));
	const auto it = parameters.find(std::string(name));
	if(it == parameters.end()) return true;
	const std::size_t size = approximateBytes(*it, room);
	if(size > room) return false;
	room -= size;
	value = *it;
	return true;
}

/// Where a scan is in the document: what its strings mean.
enum class Part {
	Values,   ///< "state": values, never run.
	Steps,    ///< Nodes, steps and the other sections: strings under action keys name actions.
	Handlers, ///< A "keys" or "watch" map: every string value names an action.
};

/// Finds what in a document can control changes or reach the outside world: control steps, and references to
/// actions that may run them.
///
/// Each finding is prefixed with the trigger it runs from ("onClick", "every", "keys", "onLoad", "watch", or the
/// action it belongs to), so moving an "accept" from a button into a timer is a change too.
class ControlScan {
public:
	/// A scan of a document whose actions in @p control are known to run control steps.
	/// @param actions The document's "actions" (an object, or null).
	/// @param control Those of them that may run control steps.
	/// @param runners The components that run the actions their parameters name.
	/// @param components The document's own "components" (an object, or null).
	/// @param program What the document's program can do.
	ControlScan(const json& actions, const std::set<std::string>& control, const std::set<std::string>& runners,
	            const json& components, const ProgramReach& program)
	    : actions_(actions), control_(control), runners_(runners), actionsAt_(actions), componentsAt_(components),
	      program_(program) {}

	/// An action of the document.
	/// @param name Its name.
	/// @return Its steps, or nullptr.
	[[nodiscard]] const json* action(std::string_view name) const { return actionsAt_.find(name); }

	/// A component of the document.
	/// @param name Its name.
	/// @return It, or nullptr.
	[[nodiscard]] const json* component(std::string_view name) const { return componentsAt_.find(name); }

	/// Whether running a target may run a control step: a computed one, an action the document doesn't have
	/// (a native action, which is the application's code) unless its program defines it and it reaches none, or one in
	/// the control set.
	/// @param target The action name, or what computes it.
	/// @return true if it may.
	[[nodiscard]] bool mayControl(const json& target) const {
		if(!target.is_string()) return true;
		const auto& name = target.get_ref<const std::string&>();
		if(name.contains("{{") || control_.contains(name)) return true;
		if(!actions_.is_object() || !action(name))
			return !program_.defined.contains(name) || program_.control.contains(name);
		if(askedActions_) askedActions_->push_back(name);
		return false;
	}

	/// Whether a "lisp" step may run a control step: what it names, a function of the program and never an
	/// action of that name, reaches one, or the program defines no such function.
	/// @param target What it names.
	/// @return true if it may.
	[[nodiscard]] bool mayControlFunction(const json& target) const {
		if(!target.is_string()) return true;
		const auto& name = target.get_ref<const std::string&>();
		return !program_.defined.contains(name) || program_.control.contains(name);
	}

	/// Has the scan note the names it found not to run control steps, whose joining would change what it finds:
	/// the actions it runs, and the document's components it uses.
	/// @param actions Gets those actions; nullptr for none.
	/// @param components Gets those components; nullptr for none.
	void note(std::vector<std::string>* actions, std::vector<std::string>* components) const {
		askedActions_ = actions;
		askedComponents_ = components;
	}

	/// Scans a value.
	/// @param value The value.
	/// @param trigger What runs it.
	/// @param part What its strings mean.
	/// @param found Receives the findings.
	void walk(const json& value, const std::string& trigger, Part part, std::vector<std::string>& found) const {
		if(value.is_object()) {
			bool control = false; // one look at each key, not one search of them per control step
			bool uses = false;
			// Values never run: a state key named after a step ("undo": a stack) is data, not that step
			if(part != Part::Values) {
				for(const auto& entry : value.items()) {
					control = control || std::ranges::find(controlSteps, entry.key()) != std::ranges::end(controlSteps);
					uses = uses || entry.key() == "use";
				}
			}
			control = control || imageDialog(value); // as saveFile and openFile are
			// One text per outermost control step: the ones inside it are in its text, so theirs would only repeat
			// it, once per level (a document of a few MiB, nested, would make GiBs)
			if(control && !dumped_) found.push_back(trigger + ": " + value.dump());
			if(uses && runsControl(value))
				found.push_back(trigger + ": use " + value["use"].dump() + " with parameters that may control");
			const bool outer = std::exchange(dumped_, dumped_ || control);
			for(const auto& [key, item] : value.items()) member(key, item, trigger, part, found);
			dumped_ = outer;
		} else if(value.is_array()) {
			for(const json& item : value) walk(item, trigger, part == Part::Values ? Part::Values : Part::Steps, found);
		}
	}

	/// Notes what a member runs, if it may run a control step.
	/// @param key Its key.
	/// @param item Its value.
	/// @param inner What runs it.
	/// @param part What the object's strings mean.
	/// @param found Receives the findings.
	void noteWhatItRuns(const std::string& key, const json& item, const std::string& inner, Part part,
	                    std::vector<std::string>& found) const {
		const bool names = part == Part::Handlers || namesAction(key);
		if(key == "lisp") {
			if(mayControlFunction(item)) found.push_back(inner + ": lisp " + item.dump());
		} else if(names && (item.is_string() || key == "run") && mayControl(item)) {
			found.push_back(inner + ": run " + item.dump());
		}
	}

	/// Scans an object's member.
	/// @param key Its key.
	/// @param item Its value.
	/// @param trigger What runs the object.
	/// @param part What the object's strings mean.
	/// @param found Receives the findings.
	void member(const std::string& key, const json& item, const std::string& trigger, Part part,
	            std::vector<std::string>& found) const {
		if(part == Part::Values) return walk(item, trigger, part, found);
		const bool triggers = namesAction(key) && key != "do" && key != "run";
		const std::string inner = triggers || key == "every" || key == "keys" || key == "watch" ? key : trigger;
		noteWhatItRuns(key, item, inner, part, found);
		walk(item, inner, key == "keys" || key == "watch" ? Part::Handlers : Part::Steps, found);
	}

private:
	/// Whether a node uses a component that runs the actions its parameters name, with parameters that may
	/// name an action that controls. A component's "runsActions" says which parameter names them (computed ones, from
	/// the state, say, may control), or true when it runs actions it keeps (the quick pick's recent items); the
	/// document's own component, which wins over the library's of its name, is also expanded (expandsToControl).
	/// Literal parameters are also scanned as the node's own members.
	/// @param node The node.
	/// @return true if it does.
	[[nodiscard]] bool runsControl(const json& node) const {
		const auto use = node.find("use");
		if(use == node.end() || !use->is_string()) return false;
		const auto& used = use->get_ref<const std::string&>();
		if(!runners_.contains(used)) {
			if(askedComponents_ && component(used)) askedComponents_->push_back(used);
			return false;
		}
		const auto with = node.find("with");
		const json& parameters = with != node.end() ? *with : json();
		if(const json* own = component(used)) {
			if(declaredToRunActions(*own, parameters, computes)) return true; // as it declares, and maybe more
			if(depth_ == 0) expansions_ = maxExpansions; // each use outside a component has its own budget
			++depth_;
			const bool controls = expandsToControl(*own, parameters);
			--depth_;
			return controls;
		}
		if(const json* shipped = libraryComponent(used); shipped && shipped->contains("runsActions"))
			return declaredToRunActions(*shipped, parameters, computes);
		return computes(parameters);
	}

	/// Whether a use of the document's own component may run a control step: its parameters compute anything,
	/// or the component's node, with its defaults and the use's literal parameters in place of the strings that name
	/// them, holds a way to run one (a parameter naming an action that controls, say). Past maxExpansions nested
	/// uses, or once the scan has expanded maxExpandedBytes, it may.
	/// @param component The component.
	/// @param with The use's "with".
	/// @return true if it may.
	[[nodiscard]] bool expandsToControl(const json& component, const json& with) const {
		if(computes(with) || !component.is_object() || expansions_ == 0 || room_ == 0) return true;
		--expansions_;
		const auto node = component.find("node");
		if(node == component.end()) return false;
		json parameters = json::object();
		if(const auto defaults = component.find("params"); defaults != component.end() && defaults->is_object())
			parameters = *defaults;
		if(with.is_object()) parameters.update(with);
		// Once spent, the budget stays spent (0), so the uses after it aren't measured again
		const std::size_t size = approximateBytes(*node, room_);
		if(size > room_) {
			room_ = 0;
			return true;
		}
		room_ -= size;
		json value = *node;
		if(!substitute(value, parameters, room_)) {
			room_ = 0;
			return true;
		}
		std::vector<std::string> found;
		const bool outer = std::exchange(dumped_, false); // the expansion's own control steps count
		walk(value, "use", Part::Steps, found);
		dumped_ = outer;
		return !found.empty();
	}

	const json& actions_;                         ///< The document's actions.
	const std::set<std::string>& control_;        ///< Those that may run control steps.
	const std::set<std::string>& runners_;        ///< The components that run the actions their parameters name.
	const checker::Members actionsAt_;            ///< The document's actions by name.
	const checker::Members componentsAt_;         ///< The document's own components by name.
	const ProgramReach& program_;                 ///< What the document's program can do.
	mutable std::size_t depth_ = 0;               ///< How many uses of the document's components are being expanded.
	mutable std::size_t expansions_ = 0;          ///< How many more the use being scanned may be expanded through.
	mutable std::size_t room_ = maxExpandedBytes; ///< How many more bytes the scan may expand components to.
	mutable bool dumped_ = false;                 ///< Whether the value being scanned is inside a control step's text.
	mutable std::vector<std::string>* askedActions_ = nullptr;    ///< Gets the actions found not to control.
	mutable std::vector<std::string>* askedComponents_ = nullptr; ///< Gets the components found not to run actions.
};

/// Grows a set to the names that join it: those that do on their own, and those that do once others have.
/// Each is scanned once, then again only when a name its scan depended on joins, so a chain of N costs N scans, not
/// N rounds of N (it took seconds for a few thousand actions).
/// @param candidates The names that may join.
/// @param members The set, which the scans read: it gets the names that join.
/// @param joins Scans a name against the set: whether it joins, noting in its second parameter the names not in the
/// set it depended on.
template <typename Joins>
void grow(const std::vector<std::string>& candidates, std::set<std::string>& members, Joins joins) {
	std::map<std::string, std::set<std::string>> waiting; // a name, and the candidates whose scan depended on it
	std::vector<std::string> joined;
	const auto consider = [&](const std::string& name) {
		std::vector<std::string> asked;
		if(!joins(name, asked)) {
			for(std::string& other : asked) waiting[std::move(other)].insert(name);
		} else if(members.insert(name).second) {
			joined.push_back(name);
		}
	};
	for(const std::string& name : candidates)
		if(!members.contains(name)) consider(name);
	while(!joined.empty()) {
		const auto it = waiting.find(joined.back());
		joined.pop_back();
		if(it == waiting.end()) continue;
		const std::set<std::string> waiters = std::move(it->second);
		waiting.erase(it);
		for(const std::string& waiter : waiters)
			if(!members.contains(waiter)) consider(waiter);
	}
}

/// The components that run the actions their parameters name: those that declare "runsActions" (the
/// library's and the document's), and the document's own that hold a way to run a control step (a computed "run",
/// say) or use such a component with computed parameters.
/// @param doc The document.
/// @param control The document's actions that may run control steps.
/// @param program What the document's program can do.
/// @return Their names.
std::set<std::string> runningComponents(const json& doc, const std::set<std::string>& control,
                                        const ProgramReach& program) {
	std::set<std::string> runners = actionRunningLibraryComponents();
	const auto components = doc.find("components");
	if(components == doc.end() || !components->is_object()) return runners;
	for(const auto& [name, definition] : components->items()) // those that declare it, as the library's do
		if(definition.is_object() && definition.contains("runsActions")) runners.insert(name);
	static const json none;
	const auto actions = doc.find("actions");
	const ControlScan scan(actions != doc.end() ? *actions : none, control, runners, *components, program);
	grow(checker::keysOf(*components), runners, [&](const std::string& name, std::vector<std::string>& asked) {
		scan.note(nullptr, &asked);
		std::vector<std::string> found;
		scan.walk(*scan.component(name), name, Part::Steps, found);
		return !found.empty();
	});
	return runners;
}

/// The document's actions that may run control steps: those with one, and those that run one of them, a
/// native action or a computed one.
/// @param doc The document.
/// @param granted The host's actions its points pass on: they don't count (grantedActions()).
/// @param program What the document's program can do.
/// @return Their names.
std::set<std::string> controlActions(const json& doc, const std::set<std::string, std::less<>>& granted,
                                     const ProgramReach& program) {
	std::set<std::string> control;
	if(!doc.contains("actions") || !doc["actions"].is_object()) return control;
	const json& actions = doc["actions"];
	static const json none; // actions use no component
	const ControlScan scan(actions, control, actionRunningLibraryComponents(), none, program);
	std::vector<std::string> candidates = checker::keysOf(actions);
	std::erase_if(candidates, [&](const std::string& name) { return granted.contains(name); });
	grow(candidates, control, [&](const std::string& name, std::vector<std::string>& asked) {
		scan.note(&asked, nullptr);
		std::vector<std::string> found;
		scan.walk(*scan.action(name), name, Part::Steps, found);
		return !found.empty();
	});
	return control;
}

/// The head word of a definition's text, past the comments and spaces before it: "defn" for `(defn f ...)`.
/// @param text The text.
/// @return The word, or "".
std::string_view definitionHead(std::string_view text) {
	std::size_t at = 0;
	while(at < text.size()) {
		if(text[at] == ';') {
			at = text.find('\n', at);
			if(at == std::string_view::npos) return {};
		} else if(text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r' || text[at] == ',') {
			++at;
		} else {
			break;
		}
	}
	if(at >= text.size() || text[at] != '(') return {};
	const std::size_t start = at + 1;
	const std::size_t end = text.find_first_of(" \t\n\r()", start);
	return text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);
}

/// The most rounds controlsIn() takes to settle what reaches a control step back and forth between the program
/// and the actions; past them, every action a function runs by name counts as reaching one.
constexpr int maxReachRounds = 16;

/// What a document's program can do, settled back and forth with its actions (controlsIn()).
/// @param doc The document.
/// @param granted The host's actions its points pass on.
/// @return It.
ProgramReach settledReach(const json& doc, const std::set<std::string, std::less<>>& granted) {
	const std::set<std::string> nothing;
	ProgramReach program = programReach(doc, &nothing);
	std::set<std::string> control = controlActions(doc, granted, program);
	for(int round = 0;; ++round) {
		ProgramReach next = programReach(doc, round < maxReachRounds ? &control : nullptr);
		if(next.control == program.control) break;
		program = std::move(next);
		control = controlActions(doc, granted, program);
		if(round >= maxReachRounds) break; // every action counted: nothing can grow after it
	}
	return program;
}

/// Tells whether definitions of a kind give a tree the scan judges, and nothing code runs or reads: a view, a
/// screen, a key, or what only builds (lisp::onlyBuilds()). A word that is no def-form is code.
/// @param head The kind, a form's head.
/// @return true if so.
bool buildsTree(std::string_view head) {
	const lisp::DefForm* form = lisp::defForm(head);
	if(!form) return false;
	return form->runs == lisp::DefRuns::View ||
	       (form->runs == lisp::DefRuns::Nothing && form->address != lisp::DefAddress::Words);
}

/// The definitions of a document's program that run code (no view, screen or section's definition, which build a
/// tree the scan judges) and reach a control or a review step, with their texts.
/// @param doc The document.
/// @param granted The host's actions its points pass on.
/// @return Each one's text, by its file and name, joined by a zero byte (a file's name has slashes).
std::map<std::string, std::string> controlDefinitions(const json& doc,
                                                      const std::set<std::string, std::less<>>& granted) {
	std::map<std::string, std::string> found;
	if(!doc.is_object() || !doc.contains("program") || !doc["program"].is_object()) return found;
	const ProgramReach program = settledReach(doc, granted);
	for(const auto& [file, entries] : doc["program"].items()) {
		if(!entries.is_object()) continue;
		for(const auto& [name, text] : entries.items())
			if(program.control.contains(name) && text.is_string() &&
			   !buildsTree(definitionHead(text.get_ref<const std::string&>())))
				found.emplace(std::string(file).append(1, '\0').append(name), text.get<std::string>());
	}
	return found;
}

/// Finds a definition named like a control or a review step that a change adds, alters or takes away. The
/// program's code calling that name calls the definition, not the step, so a new one would quietly take a person's
/// `(accept)` or `(signIn ...)` over, and taking one away would give its callers the step: the file may define one (an
/// app's own `saveFile`), and only the file.
/// @param before The document before.
/// @param after The document after.
/// @return Its address, `file/name`, or nothing.
std::optional<std::string> stepNamedDefinition(const json& before, const json& after) {
	const auto entriesOf = [](const json& doc) {
		std::map<std::string, const json*> found; // by file/name
		const auto program = doc.find("program");
		if(program == doc.end() || !program->is_object()) return found;
		for(const auto& [file, entries] : program->items())
			if(entries.is_object())
				for(const auto& [name, text] : entries.items())
					if(std::ranges::find(controlSteps, name) != controlSteps.end())
						found.emplace(std::string(file).append("/").append(name), &text);
		return found;
	};
	const std::map<std::string, const json*> was = entriesOf(before);
	const std::map<std::string, const json*> is = entriesOf(after);
	for(const auto& [address, text] : was)
		if(const auto now = is.find(address); now == is.end() || *now->second != *text) return address;
	for(const auto& [address, text] : is)
		if(!was.contains(address)) return address;
	return std::nullopt;
}

} // namespace

std::optional<std::string> alteredControlDefinition(const json& before, const json& after,
                                                    const std::set<std::string, std::less<>>& granted) {
	const std::map<std::string, std::string> was = controlDefinitions(before, granted);
	const std::map<std::string, std::string> is = controlDefinitions(after, granted);
	const auto textOf = [](const json& doc, const std::string& address) -> const json* {
		const std::size_t slash = address.find('\0');
		const auto program = doc.find("program");
		if(program == doc.end() || !program->is_object()) return nullptr;
		const auto file = program->find(address.substr(0, slash));
		if(file == program->end() || !file->is_object()) return nullptr;
		const auto text = file->find(address.substr(slash + 1));
		return text == file->end() ? nullptr : &*text;
	};
	const auto shown = [](std::string address) { // file/name
		address[address.find('\0')] = '/';
		return address;
	};
	for(const auto& [address, text] : was) { // changed or taken away
		const json* now = textOf(after, address);
		// The same text that no longer reaches one means another: a name it calls was given to a new definition
		if(!now || *now != text || !is.contains(address)) return shown(address);
	}
	for(const auto& [address, text] : is) { // changed into one that reaches a control step
		const json* then = textOf(before, address);
		if(then && *then != text) return shown(address);
	}
	return stepNamedDefinition(before, after);
}

std::vector<std::string> controlsIn(const json& doc, const std::set<std::string, std::less<>>& granted) {
	std::vector<std::string> found;
	if(!doc.is_object()) return found;
	static const json none; // both branches are references: the scan keeps one
	// A function that runs an action by name reaches what the action does, and an action that runs a function what the
	// function does: from nothing known, each round adds what the last found, until neither grows. Both only grow
	const ProgramReach program = settledReach(doc, granted);
	const std::set<std::string> control = controlActions(doc, granted, program);
	const std::set<std::string> runners = runningComponents(doc, control, program);
	const ControlScan scan(doc.contains("actions") ? doc["actions"] : none, control, runners,
	                       doc.contains("components") ? doc["components"] : none, program);
	for(const auto& [key, value] : doc.items()) {
		if(key == "strings" || key == "program") continue; // texts, never run: a key named like a step is a word
		if(key == "actions" && value.is_object()) {
			for(const auto& [name, steps] : value.items()) scan.walk(steps, "actions." + name, Part::Steps, found);
		} else {
			scan.member(key, value, key, key == "state" ? Part::Values : Part::Steps, found);
		}
	}
	std::ranges::sort(found);
	return found;
}

std::vector<std::string> stateControlsIn(const json& doc) {
	std::vector<std::string> found;
	if(!doc.is_object()) return found;
	const auto state = doc.find("state");
	if(state == doc.end()) return found;
	static const json none;
	const std::set<std::string> nothing; // the scan holds references: named, not temporaries
	const ProgramReach noProgram;
	const ControlScan scan(none, nothing, nothing, none, noProgram); // a value's scan reads none of them
	scan.member("state", *state, "state", Part::Values, found);
	std::ranges::sort(found);
	return found;
}

ControlFindings controlFindings(const json& doc, const std::vector<std::string>& names) {
	ControlFindings result;
	if(!doc.is_object() || !doc.contains("actions") || !doc["actions"].is_object()) return result;
	static const json none;
	const std::set<std::string, std::less<>> granted = grantedActions(doc);
	result.program = settledReach(doc, granted);
	result.control = controlActions(doc, granted, result.program);
	const std::set<std::string> runners = runningComponents(doc, result.control, result.program);
	const ControlScan scan(doc["actions"], result.control, runners,
	                       doc.contains("components") ? doc["components"] : none, result.program);
	for(const std::string& name : names)
		if(const json* steps = scan.action(name)) {
			std::vector<std::string>& found = result.findings[name];
			scan.walk(*steps, "actions." + name, Part::Steps, found);
		}
	return result;
}

} // namespace affresco::format
