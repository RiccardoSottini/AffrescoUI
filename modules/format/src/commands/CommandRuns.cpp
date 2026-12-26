/// @file
/// format::CommandRuns: runs a command as its runner, rolls a refused run back, and undoes a run.

#include "CommandRuns.hpp"

#include "Engine.hpp"
#include "Contributions.hpp"
#include "RunPatch.hpp"

#include <affresco/data/Store.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// Keeps a flag set while it lives.
class Raised {
public:
	/// Sets the flag.
	/// @param flag The flag; outlives this object.
	explicit Raised(bool& flag) noexcept : flag_(flag) { flag_ = true; }
	Raised(const Raised&) = delete;
	Raised& operator=(const Raised&) = delete;
	Raised(Raised&&) = delete;
	Raised& operator=(Raised&&) = delete;
	/// Clears the flag.
	~Raised() { flag_ = false; }

private:
	bool& flag_; ///< The flag.
};

/// Watches the steps for one that reaches outside the state and the records while it lives
/// (Steps::watchOutside).
class OutsideWatch {
public:
	/// Starts the watch.
	/// @param runner The steps.
	/// @param seen Set when such a step runs; outlives this object.
	OutsideWatch(Steps& runner, bool& seen) noexcept : runner_(runner) { runner_.watchOutside(&seen); }
	OutsideWatch(const OutsideWatch&) = delete;
	OutsideWatch& operator=(const OutsideWatch&) = delete;
	OutsideWatch(OutsideWatch&&) = delete;
	OutsideWatch& operator=(OutsideWatch&&) = delete;
	/// Ends the watch.
	~OutsideWatch() { runner_.watchOutside(nullptr); }

private:
	Steps& runner_; ///< The steps.
};

/// Collects the errors the runtime reports while it lives, within CommandRuns' limits.
class ErrorCollector {
public:
	/// Starts collecting.
	/// @param engine The runtime; outlives this object.
	/// @param errors Where they go; outlives this object.
	ErrorCollector(Engine& engine, std::vector<std::string>& errors)
	    : engine_(engine), connection_(engine.owner.onError.connect([&errors](const std::string& error) {
		      if(errors.size() >= CommandRuns::maxErrors) return;
		      std::string kept = error;
		      if(kept.size() > CommandRuns::maxErrorBytes) {
			      std::size_t end = CommandRuns::maxErrorBytes;
			      while(end > 0 && (static_cast<unsigned char>(kept[end]) & 0xC0U) == 0x80U) --end; // whole characters
			      kept.resize(end);
		      }
		      errors.push_back(std::move(kept));
	      })) {}
	ErrorCollector(const ErrorCollector&) = delete;
	ErrorCollector& operator=(const ErrorCollector&) = delete;
	ErrorCollector(ErrorCollector&&) = delete;
	ErrorCollector& operator=(ErrorCollector&&) = delete;
	/// Stops collecting.
	~ErrorCollector() { engine_.owner.onError.disconnect(connection_); }

private:
	Engine& engine_;        ///< The runtime.
	Connection connection_; ///< On its onError.
};

} // namespace

std::optional<std::string> CommandRuns::startRefusal(const CommandRun& run) const {
	if(run.author.empty() || isPersonsAuthor(run.author) || run.author == "app") // "app": the person, for records
		return "a run executes under its runner's name, never the person's: \"" + run.author + "\" can't run commands";
	if(!engine_.window) return std::string("this screen has no window");
	if(running_) return std::string("a command is running already: runs run one at a time");
	if(engine_.versions.previewing()) return std::string("a proposal is previewed: commands run when it ends");
	if(engine_.versions.previewedCommit()) return std::string("a past version is shown: commands run when it ends");
	const json& document = engine_.versions.document();
	const auto actions = document.find("actions");
	if(actions == document.end() || !actions->is_object() || !actions->contains(run.command) ||
	   !isCommand((*actions)[run.command]) || !(*actions)[run.command].contains("do"))
		return "'" + run.command + "' is not a command of this screen";
	return std::nullopt;
}

std::optional<std::string> CommandRuns::rollBack(const json& before, const std::vector<std::int64_t>& groups) {
	engine_.versions.state() = before;
	engine_.document.markStateChanged();
	engine_.deviceWrites.marks().restored({});
	engine_.reconciler.requestStateUpdate();
	data::Store& store = engine_.data.store();
	try {
		for(std::size_t at = 0; at < groups.size(); ++at) static_cast<void>(store.undo());
	} catch(const data::DataError& error) {
		return std::string("its records couldn't all be put back: ") + error.what();
	}
	return std::nullopt;
}

void CommandRuns::describe(const json& patch, CommandOutcome& outcome) {
	json changed = json::array();
	for(json operation : patch) {
		operation["path"] = "/state" + operation["path"].get<std::string>();
		changed.push_back(std::move(operation));
	}
	if(changed.size() <= maxChangedOperations &&
	   changed.dump(-1, ' ', false, json::error_handler_t::replace).size() <= maxChangedBytes) {
		outcome.changed = std::move(changed);
		return;
	}
	outcome.truncated = true; // the paths, as many as fit: `changes` still counts them all
	outcome.changed = json::array();
	std::size_t bytes = 2;
	for(const json& operation : changed) {
		json path = {{"op", operation["op"]}, {"path", operation["path"]}};
		bytes += path.dump(-1, ' ', false, json::error_handler_t::replace).size() + 1U;
		if(bytes > maxChangedBytes) break;
		outcome.changed.push_back(std::move(path));
	}
}

CommandOutcome CommandRuns::run(const CommandRun& run) {
	CommandOutcome outcome;
	if(std::optional<std::string> why = startRefusal(run)) {
		outcome.refusal = std::move(why);
		return outcome;
	}
	const Raised running(running_);
	outcome.started = true;
	const data::Store& store = engine_.data.store();
	engine_.data.endGroup(); // the run's record writes are groups of their own, for its undo
	const std::int64_t journalBefore = newestSequence(store);
	const json before = engine_.versions.state();
	const std::uint64_t updatesBefore = engine_.reconciler.statistics().updates;
	const json arguments = run.arguments.is_object() ? run.arguments : json::object();
	const json event = {{"type", "command"}, {"run", run.run}, {"author", run.author}};
	std::optional<std::string> ended;
	bool outside = false;
	const auto mark = std::make_shared<StepAuthority::Run>(StepAuthority::Run{run.author});
	{
		// Every step it reaches, and what those schedule, is judged as the runner's; its record writes are under the
		// runner's name (DataLayer::author())
		const StepAuthority runner{{run.author}, mark};
		const AuthorityScope authority(engine_, &runner, false); // judged below, and rolled back whole
		const ErrorCollector collector(engine_, outcome.errors);
		const OutsideWatch watch(engine_.runner, outside);
		ended = engine_.runner.attempt(json(run.command), engine_.window->root(), event,
		                               Scope{nullptr, nullptr, arguments, {}, {}}, "commands." + run.command);
		if(ended) engine_.report(*ended); // logged, and among its errors
	}
	engine_.data.endGroup();
	const RecordWrites writes = recordWritesSince(store, journalBefore);
	const json& state = engine_.versions.state();
	std::optional<std::string> refusal = std::move(ended);
	if(!refusal && engine_.runControl) refusal = engine_.runControl->stateDenial(run.author, before, state);
	if(refusal) { // refused while it ran: nothing of it stays, and what it scheduled runs no step
		mark->refused = true;
		if(std::optional<std::string> partly = rollBack(before, writes.groups)) outcome.errors.push_back(*partly);
		outcome.failed = true;
		outcome.refusal = std::move(refusal);
		return outcome;
	}
	const json patch = patchOf(before, state, updatesBefore);
	describe(patch, outcome);
	std::vector<RunUndo::Place> places = RunUndo::placesOf(before, state, patch);
	outcome.records = writes.counts;
	outcome.changes = places.size() + writes.count;
	outcome.undoable = outcome.changes == 0 ? Undoable::None : outside ? Undoable::Partial : Undoable::State;
	undo_.keep({run.run, std::move(places), writes.groups, outcome.changes, outcome.undoable});
	if(const RunUndo::Kept* kept = undo_.find(run.run); kept && kept->tooLarge) outcome.undoable = Undoable::None;
	return outcome;
}

json CommandRuns::patchOf(const json& before, const json& state, std::uint64_t updatesBefore) {
	// The places the steps marked are still pending, unless an update ran meanwhile and took them
	const StateChanges& changes = engine_.document.pendingChanges();
	std::optional<json> under;
	if(!changes.all && engine_.reconciler.statistics().updates == updatesBefore)
		under = patchUnder(before, state, changes.paths);
	if(!under) return json::diff(before, state);
	if(engine_.verify.on()) { // checked against the whole state's patch
		json whole = json::diff(before, state);
		if(whole != *under) {
			engine_.report("run check: its patch under the places marked differs from the whole state's");
			return whole;
		}
	}
	return std::move(*under);
}

CommandOutcome CommandRuns::undo(int run) {
	CommandOutcome outcome;
	// A previewed state is thrown away when the preview ends: an undo there would undo the records alone
	if(engine_.versions.previewing() || engine_.versions.previewedCommit()) {
		outcome.refusal = engine_.versions.previewing() ? "a proposal is previewed: runs are undone when it ends"
		                                                : "a past version is shown: runs are undone when it ends";
		return outcome;
	}
	if(running_) {
		outcome.refusal = "a command is running: runs are undone when it ends";
		return outcome;
	}
	const RunUndo::Kept* kept = undo_.find(run);
	const std::size_t changes = kept ? kept->changes : 0;
	std::vector<json::json_pointer> places; // what it puts back: only the values that read them are evaluated again
	if(kept)
		for(const RunUndo::Place& place : kept->places) places.push_back(place.path);
	if(std::optional<std::string> why = undo_.undo(run, engine_.versions.state(), engine_.data.store())) {
		outcome.refusal = std::move(why);
		return outcome;
	}
	// its records tell their own changes (DataLayer); the whole state, the root's place, marks everything
	DeviceMarks& marks = engine_.deviceWrites.marks(); // what is back may be what another device wrote
	marks.restored(places::data);
	if(std::ranges::any_of(places, [](const json::json_pointer& place) { return place.empty(); })) {
		engine_.document.markStateChanged();
		marks.restored({});
	} else {
		for(const json::json_pointer& place : places) {
			engine_.document.markStateChanged(place);
			marks.restored(place.to_string());
		}
	}
	engine_.reconciler.requestStateUpdate();
	outcome.changes = changes;
	if(engine_.runControl) engine_.runControl->finish(run, RunState::Undone, "", changes, {}, Undoable::None);
	return outcome;
}

} // namespace affresco::format
