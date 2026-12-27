/// @file
/// host::ChangesWindow: the host's window on a change.

#include "ChangesWindow.hpp"
#include "HostScreens.hpp"

#include <affresco/core/Log.hpp>
#include <affresco/format/Locale.hpp>
#include <affresco/intelligence/Intelligence.hpp>
#include <affresco/vcs/Repository.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace host {

using affresco::json;

namespace {

/// How many applied changes the window lists, newest first.
constexpr std::size_t mostCommits = 50;

/// The longest place an app may ask the Source page for: "#id", a JSON Pointer or a definition's address.
constexpr std::size_t mostSourceBytes = 512;

/// The highest line an app may ask the Source page to mark (a definition's text is at most 16 KiB).
constexpr std::int64_t mostSourceLine = 1'000'000;

/// The longest request the window may send an app's assistant: a plan names at most 64 later changes, each with
/// its message, far below this.
constexpr std::size_t mostAskBytes = 32 * 1024;

/// The most commits the film strip asks for at once (changes.history).
constexpr std::int64_t mostHistoryPage = 200;

/// How long the film takes to play from the oldest commit to now, before each step's bounds.
constexpr int filmMs = 10'000;

/// The shortest and the longest step of the film as it plays, in milliseconds.
constexpr int shortestStepMs = 120;
constexpr int longestStepMs = 600; ///< See shortestStepMs.

/// The action an app's assistant starts a request with (examples/shared/addons/assistant): what the host's
/// `--ask` runs too.
constexpr const char* assistantAction = "assistant.start";

/// Who the window undoes as: the person's own channel, whose changes to a program's definitions are the
/// person's.
constexpr std::string_view undoAuthor = affresco::vcs::Repository::personChannel;

/// An error for the window to show.
/// @param message What went wrong.
/// @return `{"error": ...}` as JSON text.
[[nodiscard]] std::string errorAnswer(const std::string& message) { return json({{"error", message}}).dump(); }

/// The call's arguments, an object even if they are malformed.
/// @param text Their JSON text.
/// @return The object.
[[nodiscard]] json argumentsOf(const std::string& text) {
	json arguments = json::parse(text, nullptr, false);
	return arguments.is_object() ? arguments : json::object();
}

/// The line an app asked for, if it is a whole number from 1.
/// @param arguments The call's arguments.
/// @return `line`, or null.
[[nodiscard]] json lineOf(const json& arguments) {
	const auto line = arguments.find("line");
	if(line == arguments.end() || !line->is_number_integer()) return nullptr;
	const std::int64_t number = line->get<std::int64_t>();
	return number >= 1 && number <= mostSourceLine ? json(number) : json();
}

/// The place an app asked the Source page for, if it is a text of at most mostSourceBytes.
/// @param arguments The call's arguments.
/// @param key Where it is: `source` from an app, `at` from the window.
/// @return The place, or std::nullopt.
[[nodiscard]] std::optional<std::string> placeOf(const json& arguments, const char* key) {
	const auto place = arguments.find(key);
	if(place == arguments.end() || !place->is_string() || place->get_ref<const std::string&>().size() > mostSourceBytes)
		return std::nullopt;
	return place->get<std::string>();
}

/// The commit that last changed what a source names, as the Source page shows it.
/// @param versions The app's history.
/// @param address The source's address: a definition's, "#id" or a JSON Pointer.
/// @return `{number, id, author, message}`, or null if the history can't say (a history that keeps none, or a
/// definition only a previewed proposal has).
[[nodiscard]] json blameOf(const affresco::VersionControl& versions, const std::string& address) {
	try {
		const affresco::CommitInfo commit = versions.blame(address);
		return {{"number", commit.number}, {"id", commit.id}, {"author", commit.author}, {"message", commit.message}};
	} catch(const affresco::DocumentError&) {
		return nullptr; // the page shows the source without it
	}
}

/// The choices the window sends with an undo or its plan: only "drop", "keep" and "head" (a JSON Patch to
/// apply after it, "then", is an agent's rebuild, never the window's).
/// @param arguments The call's arguments.
/// @param where Where they are, for errors ("changes.undo").
/// @return The options; empty if it names none.
/// @throws DocumentError If one is malformed, naming it.
[[nodiscard]] affresco::UndoOptions choicesOf(const json& arguments, std::string_view where) {
	json choices = json::object();
	for(const char* key : {"drop", "keep", "head"})
		if(const auto value = arguments.find(key); value != arguments.end()) choices[key] = *value;
	return affresco::undoOptionsFrom(choices, where);
}

/// The request an app's assistant is asked, if it is a text of 1 to mostAskBytes.
/// @param arguments The call's arguments.
/// @return `text`, or std::nullopt.
[[nodiscard]] std::optional<std::string> askedTextOf(const json& arguments) {
	const auto text = arguments.find("text");
	if(text == arguments.end() || !text->is_string()) return std::nullopt;
	const std::string& value = text->get_ref<const std::string&>();
	if(value.empty() || value.size() > mostAskBytes) return std::nullopt;
	return value;
}

/// A whole number the window sent, bounded.
/// @param arguments The call's arguments.
/// @param key Its name.
/// @param fallback What it is if it is missing or not a number.
/// @param low The lowest it may be.
/// @param high The highest it may be.
/// @return It, rounded down and bounded.
[[nodiscard]] int boundedOf(const json& arguments, const char* key, int fallback, int low, int high) {
	const auto value = arguments.find(key);
	if(value == arguments.end() || !value->is_number()) return std::clamp(fallback, low, high);
	return static_cast<int>(std::clamp(std::floor(value->get<double>()), double(low), double(high)));
}

/// A commit as the film strip shows it.
/// @param commit The commit.
/// @return `{id, number, message, author, when}`.
[[nodiscard]] json filmCommitOf(const affresco::CommitInfo& commit) {
	return {{"id", commit.id},
	        {"number", commit.number},
	        {"message", commit.message},
	        {"author", commit.author},
	        {"when", commit.time}};
}

} // namespace

/// Where the history film is (VERSION_CONTROL.md, "The history film"): the host keeps it, the strip only shows it.
struct FilmPlace {
	int at = 0;              ///< The commit shown, or the one a held step comes from: its place on main.
	double t = 0.0;          ///< How far the held step is toward the next commit, 0 to 1.
	std::string heldTo;      ///< The commit the held step goes to; empty while no step is held.
	bool playing = false;    ///< Whether it plays.
	std::uint64_t timer = 0; ///< The play timer on the app's window, or 0.
	std::optional<affresco::MorphTiming> timing; ///< The window's own timing, put back when it stops playing.
};

/// What the window holds: the app's screen and window, its own once opened, and what was asked last.
struct ChangesWindow::Impl {
	affresco::Application& app;          ///< The application.
	affresco::Screen& screen;            ///< The app's screen.
	affresco::Window& mainWindow;        ///< The app's window.
	std::filesystem::path file;          ///< The window's screen file.
	std::filesystem::path dataDir;       ///< Where the person's choice of view is kept; empty for none.
	std::optional<affresco::Screen> own; ///< The window's screen, once opened.
	affresco::Window* window = nullptr;  ///< The window, once opened.
	json selection = nullptr;            ///< The change asked for last.
	int selectionCount = 0;              ///< How many times one was asked for: the window reads it to follow.
	json source = nullptr;               ///< The source asked for last: `{"source": at, "line"?: n}`.
	int sourceCount = 0;                 ///< How many times one was asked for: the window reads it to follow.
	affresco::Connection keys = 0;       ///< The shortcut on the app's window.
	FilmPlace film;                      ///< Where the history film is.

	/// Opens the window, or brings it to the front, on a change or on the Source page.
	/// @param arguments `source` (a text of at most mostSourceBytes) and `line`: the Source page for that place;
	/// otherwise the change select() finds.
	void open(const json& arguments) {
		if(const std::optional<std::string> place = placeOf(arguments, "source")) {
			source = {{"source", *place}};
			if(const json line = lineOf(arguments); !line.is_null()) source["line"] = line;
			++sourceCount;
		} else {
			select(arguments);
		}
		if(window != nullptr) {
			window->focus(); // shown again if it was closed, and raised if it is behind the app
			return;
		}
		own.emplace(readHostScreen(file));
		own->setLocale(affresco::format::systemLocale());
		registerCalls();
		if(!dataDir.empty()) affresco::intelligence::registerAssistantView(*own, dataDir); // asked at each look
		window = &own->createWindow(app, mainWindow);
	}

	/// Asks the window for a change. A `proposal` or `commit` it doesn't know leaves the change shown as it is.
	/// @param arguments `proposal` and `head`: a proposal closed without being merged that the history keeps, read
	/// only (both are needed: ids restart with a new history), else an open one with that head; `proposal` alone, an
	/// open proposal; `commit`, the full id of a commit on main; neither, the newest proposal waiting, or else the
	/// newest applied change.
	void select(const json& arguments) {
		const std::vector<affresco::ProposalInfo> proposals = screen.proposals();
		if(arguments.contains("proposal")) {
			if(std::optional<json> asked = proposalAsked(proposals, arguments)) {
				selection = std::move(*asked);
				++selectionCount;
			}
			return;
		}
		if(arguments.contains("commit")) {
			const json& commit = arguments["commit"];
			const auto isAsked = [&](const affresco::CommitInfo& c) {
				return commit.is_string() && c.id == commit.get_ref<const std::string&>();
			};
			if(!std::ranges::any_of(screen.versions().log(), isAsked)) return;
			selection = {{"to", commit}};
		} else if(!proposals.empty()) {
			selection = {{"proposal", proposals.back().id}};
		} else {
			selection = {{"to", "HEAD"}};
		}
		++selectionCount;
	}

	/// The proposal an app asked for, as the window's selection.
	/// @param proposals The open proposals.
	/// @param arguments `proposal`, and `head` for a closed one (select()).
	/// @return `{"proposal"}` for an open one, `{"proposal", "head"}` for a closed one; std::nullopt if there is
	/// no such proposal.
	[[nodiscard]] std::optional<json> proposalAsked(const std::vector<affresco::ProposalInfo>& proposals,
	                                                const json& arguments) const {
		const json& id = arguments["proposal"];
		if(!id.is_number_integer()) return std::nullopt;
		const json head = arguments.value("head", json());
		if(head.is_string()) {
			const std::vector<affresco::ClosedProposalInfo> closed = screen.versions().closedProposals();
			if(std::ranges::any_of(closed, [&](const auto& p) { return json(p.id) == id && json(p.head) == head; }))
				return json{{"proposal", id}, {"head", head}};
		} else if(!head.is_null()) {
			return std::nullopt;
		}
		const auto open = [&](const affresco::ProposalInfo& p) {
			return json(p.id) == id && (head.is_null() || json(p.head) == head);
		};
		if(std::ranges::any_of(proposals, open)) return json{{"proposal", id}};
		return std::nullopt;
	}

	/// What the window lists, and what it should show.
	/// @return `{"selection", "selectionCount", "source", "sourceCount", "previewing", "proposals", "closed",
	/// "history", "canAsk", "film"}`: each proposal with when it was made and what a merge left out of it (`leftOut`,
	/// the part's two values shown as text); the proposals closed without being merged, newest first; the newest
	/// mostCommits commits, and the one selected after them if it is older.
	[[nodiscard]] json list() const {
		if(mainWindow.shouldClose() && window != nullptr) window->setShouldClose(true); // it goes with its app
		json proposals = json::array();
		for(const affresco::ProposalInfo& p : screen.proposals())
			proposals.push_back({{"id", p.id},
			                     {"head", p.head},
			                     {"author", p.author},
			                     {"message", p.message},
			                     {"time", p.time},
			                     {"leftOut", leftOutOf(p)}});
		json closed = json::array();
		const std::vector<affresco::ClosedProposalInfo> kept = screen.versions().closedProposals();
		for(auto p = kept.rbegin(); p != kept.rend(); ++p)
			closed.push_back({{"id", p->id},
			                  {"head", p->head},
			                  {"author", p->author},
			                  {"message", p->message},
			                  {"outcome", p->outcome}});
		const std::optional<int> previewed = screen.previewedProposal();
		return {{"selection", selection},
		        {"selectionCount", selectionCount},
		        {"source", source},
		        {"sourceCount", sourceCount},
		        {"previewing", previewed ? json(*previewed) : json()},
		        {"proposals", std::move(proposals)},
		        {"closed", std::move(closed)},
		        {"history", historyListed()},
		        {"canAsk", canAsk()},
		        {"film", filmState()}};
	}

	/// The commits the window lists: the newest mostCommits, newest first, and the one selected after them if it
	/// is older, so that it has a row too.
	/// @return `[{"number", "id", "author", "message", "time"}]`.
	[[nodiscard]] json historyListed() const {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		const auto row = [](const affresco::CommitInfo& commit) {
			return json{{"number", commit.number},
			            {"id", commit.id},
			            {"author", commit.author},
			            {"message", commit.message},
			            {"time", commit.time}};
		};
		json history = json::array();
		for(auto commit = log.rbegin(); commit != log.rend() && history.size() < mostCommits; ++commit)
			history.push_back(row(*commit));
		const json selected = selection.is_object() ? selection.value("to", json()) : json();
		if(log.size() > mostCommits && selected.is_string()) {
			const auto listed = log.end() - static_cast<std::ptrdiff_t>(mostCommits);
			const auto older =
			    std::ranges::find(log.begin(), listed, selected.get<std::string>(), &affresco::CommitInfo::id);
			if(older != listed) history.push_back(row(*older));
		}
		return history;
	}

	/// Where the film is, for the strip: the right end is now, while no past version is shown.
	/// @return `{total, at, t, active, playing, commit}`, `commit` the one nearest the thumb (filmCommitOf()).
	[[nodiscard]] json filmState() const {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		const int last = static_cast<int>(log.size()) - 1;
		if(last < 0) return nullptr;
		const bool active = screen.previewedCommit().has_value();
		const int at = active ? std::clamp(film.at, 0, last) : last;
		const double t = active && at < last ? film.t : 0.0;
		const int nearest = std::min(last, at + (t >= 0.5 ? 1 : 0));
		return {{"total", last + 1},
		        {"at", at},
		        {"t", t},
		        {"active", active},
		        {"playing", film.playing},
		        {"commit", filmCommitOf(log[static_cast<std::size_t>(nearest)])}};
	}

	/// A page of main's commits for the film strip, oldest first.
	/// @param arguments `from` (default 0) and `limit` (1 to mostHistoryPage, default mostHistoryPage).
	/// @return `{total, from, commits: [{id, number, message, author, when}]}`.
	[[nodiscard]] json history(const json& arguments) const {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		const int total = static_cast<int>(log.size());
		const int from = boundedOf(arguments, "from", 0, 0, total);
		const int limit = boundedOf(arguments, "limit", mostHistoryPage, 1, mostHistoryPage);
		json commits = json::array();
		for(int i = from; i < std::min(total, from + limit); ++i)
			commits.push_back(filmCommitOf(log[static_cast<std::size_t>(i)]));
		return {{"total", total}, {"from", from}, {"commits", std::move(commits)}};
	}

	/// Forgets a film that ended without the strip (a commit landed, a proposal is previewed): it stops playing and
	/// its held step is let go.
	void followFilm() {
		if(screen.previewedCommit() || (!film.playing && film.heldTo.empty())) return;
		stopPlaying();
		mainWindow.morph().release();
		film = {};
	}

	/// Shows the film at a place: a commit, settled, where the thumb is on one (as the arrow keys, Pause and the
	/// end leave it); between two, the step from commit `at` to the next held at `t`, as a morph's progress
	/// (VERSION_CONTROL.md, "The history film"). The same place twice changes nothing.
	/// @param at The commit's place on main, bounded to the log.
	/// @param t How far toward the next commit, bounded to 0 to 1.
	/// @return Why it can't be shown, or std::nullopt.
	std::optional<std::string> showAt(int at, double t) {
		const int last = static_cast<int>(screen.versions().log().size()) - 1;
		if(last < 0) return "the history is empty";
		at = std::clamp(at, 0, last);
		t = std::isfinite(t) && at < last ? std::clamp(t, 0.0, 1.0) : 0.0;
		return t > 0.0 ? holdStep(at, t) : showCommit(at);
	}

	/// Shows a commit of main settled: no step is held, and the next change's morph runs on the clock.
	/// @param at Its place on main, within the log.
	/// @return Why it can't be shown, or std::nullopt.
	std::optional<std::string> showCommit(int at) {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		if(film.at == at && film.heldTo.empty() && screen.previewedCommit() == log[static_cast<std::size_t>(at)].id)
			return std::nullopt;
		affresco::Morph& morph = mainWindow.morph();
		film.heldTo.clear();
		if(!screen.previewCommit(log[static_cast<std::size_t>(at)].id)) return "this version can't be shown";
		mainWindow.render(); // lays it out
		morph.settle();
		morph.release(); // so the next change's morph runs on the clock
		film.at = at;
		film.t = 0.0;
		return std::nullopt;
	}

	/// Holds the step from a commit to the next at a progress: the commit is drawn settled, captured, and the next
	/// one shown, its morph waiting at `t` (Morph::hold(), Morph::setProgress()). The same step again only moves
	/// its progress.
	/// @param at The commit's place on main, before the last.
	/// @param t How far toward the next commit, 0 to 1.
	/// @return Why it can't be shown, or std::nullopt.
	std::optional<std::string> holdStep(int at, double t) {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		affresco::Morph& morph = mainWindow.morph();
		const std::string& from = log[static_cast<std::size_t>(at)].id;
		const std::string& to = log[static_cast<std::size_t>(at) + 1].id;
		if(film.at != at || film.heldTo != to || screen.previewedCommit() != to) {
			film.heldTo.clear();
			if(!screen.previewCommit(from)) return "this version can't be shown";
			mainWindow.render(); // lays it out
			morph.settle();
			mainWindow.render(); // draws it settled: the step's before picture is the frame drawn last
			morph.hold();        // before the capture, so the step waits at 0 for its progress
			morph.capture(affresco::MorphCause::Scrub);
			if(!screen.previewCommit(to)) {
				morph.settle();
				morph.release();
				return "this version can't be shown";
			}
			mainWindow.render();
			film.at = at;
			film.heldTo = to;
			film.t = -1.0; // progress not set yet
		}
		if(film.t != t) morph.setProgress(t);
		film.t = t;
		return std::nullopt;
	}

	/// Moves the film where the person dragged it: playing stops.
	/// @param arguments `at` (a commit's place on main) and `t` (0 to 1 toward the next).
	/// @return filmState(), or `{"error"}`.
	[[nodiscard]] std::string scrub(const json& arguments) {
		const auto at = arguments.find("at");
		if(at == arguments.end() || !at->is_number())
			return errorAnswer("expected \"at\", a commit's place in the history");
		stopPlaying();
		const int place = boundedOf(arguments, "at", 0, 0, std::numeric_limits<int>::max());
		const auto t = arguments.find("t");
		const std::optional<std::string> refused =
		    showAt(place, t != arguments.end() && t->is_number() ? t->get<double>() : 0.0);
		return refused ? errorAnswer(*refused) : filmState().dump(-1, ' ', false, json::error_handler_t::replace);
	}

	/// Plays the film from where it is (from the oldest commit, from now), one commit at a time, until now.
	/// @return filmState().
	[[nodiscard]] std::string play() {
		if(!film.playing) {
			const int last = static_cast<int>(screen.versions().log().size()) - 1;
			if(!screen.previewedCommit() || film.at >= last) film = {};
			film.timing = mainWindow.morph().timing();
			film.playing = true;
			step();
		}
		return filmState().dump(-1, ' ', false, json::error_handler_t::replace);
	}

	/// Plays one step of the film: from the commit shown to the next, in a morph that runs on the clock, for
	/// filmMs over the commits left (bounded to shortestStepMs and longestStepMs); then the next, and at now it ends.
	void step() {
		const std::vector<affresco::CommitInfo> log = screen.versions().log();
		const int last = static_cast<int>(log.size()) - 1;
		if(film.at >= last) {
			endScrub();
			return;
		}
		const int ms = std::clamp(filmMs / (last - film.at), shortestStepMs, longestStepMs);
		affresco::Morph& morph = mainWindow.morph();
		morph.setTiming({ms, film.timing ? film.timing->easing : affresco::MorphTiming{}.easing});
		if(holdStep(film.at, std::max(film.t, 0.0))) {
			stopPlaying();
			return;
		}
		morph.release();
		film.heldTo.clear(); // it runs on the clock now
		const int next = film.at + 1;
		film.timer = mainWindow.setTimer(ms, [this, next, to = log[static_cast<std::size_t>(next)].id] {
			film.timer = 0;
			if(screen.previewedCommit() != to) { // it ended meanwhile
				followFilm();
				return;
			}
			film.at = next;
			film.t = 0.0;
			step();
		});
	}

	/// Stops playing, if it plays: its timer is cancelled and the window's timing put back.
	void stopPlaying() {
		if(film.timer != 0) mainWindow.cancelTimer(std::exchange(film.timer, 0));
		if(!film.playing) return;
		film.playing = false;
		if(film.timing) mainWindow.morph().setTiming(*film.timing);
		film.timing.reset();
	}

	/// Pauses the film: the step that runs ends where it goes, and the strip shows that commit.
	/// @return filmState().
	[[nodiscard]] std::string pause() {
		if(film.playing) {
			stopPlaying();
			mainWindow.morph().settle();
			const std::vector<affresco::CommitInfo> log = screen.versions().log();
			const std::optional<std::string> shown = screen.previewedCommit();
			const auto commit = std::ranges::find(log, shown.value_or(""), &affresco::CommitInfo::id);
			if(commit != log.end()) film.at = static_cast<int>(commit - log.begin());
			film.t = 0.0;
			film.heldTo.clear();
		}
		return filmState().dump(-1, ' ', false, json::error_handler_t::replace);
	}

	/// Ends the film: the app shows now again, and a held step is let go.
	/// @return filmState().
	std::string endScrub() {
		stopPlaying();
		screen.endCommitPreview();
		if(!film.heldTo.empty()) mainWindow.morph().settle(); // a held step doesn't run on toward now
		mainWindow.morph().release();
		film = {};
		return filmState().dump(-1, ' ', false, json::error_handler_t::replace);
	}

	/// Restores the version the film shows (the commit nearest its thumb) as a new commit by the person, as an
	/// undo is: the film ends first.
	/// @return filmState(), or `{"error"}`: nothing shown, now shown, or what version control refused.
	[[nodiscard]] std::string restoreShown() {
		const json state = filmState();
		if(!state.is_object() || !state.value("active", false)) return errorAnswer("no past version is shown");
		if(state["commit"]["number"] == screen.versions().head().number)
			return errorAnswer("this is the version shown now");
		const std::string id = state["commit"]["id"];
		endScrub();
		try {
			affresco::VersionControl& versions = screen.versions();
			const std::optional<std::string> refused = versions.commit(versions.restoreRevision(id, undoAuthor));
			return refused ? errorAnswer(*refused) : filmState().dump(-1, ' ', false, json::error_handler_t::replace);
		} catch(const affresco::DocumentError& error) {
			return errorAnswer(error.what());
		}
	}

	/// What a merge left out of a proposal, as the window shows it: each part's path, and main's and the
	/// proposal's values as text, side by side.
	/// @param proposal The proposal.
	/// @return `[{"path", "mine", "theirs"}]`; empty if nothing was left out.
	[[nodiscard]] static json leftOutOf(const affresco::ProposalInfo& proposal) {
		json parts = json::array();
		if(!proposal.leftOut.is_array()) return parts;
		const auto text = [](const json& value) {
			if(value.is_string()) return value.get<std::string>();
			return value.is_null() ? std::string("(none)") : value.dump(2, ' ', false, json::error_handler_t::replace);
		};
		for(const json& part : proposal.leftOut)
			if(part.is_object() && part.contains("path"))
				parts.push_back({{"path", part["path"]},
				                 {"mine", text(part.value("main", json()))},
				                 {"theirs", text(part.value("proposal", json()))}});
		return parts;
	}

	/// Tells whether the app has an assistant to ask: an action assistantAction in its document, where the
	/// app's own runAction finds it.
	/// @return true if so.
	[[nodiscard]] bool canAsk() const {
		const json& document = screen.versions().document();
		const auto actions = document.find("actions");
		return actions != document.end() && actions->is_object() && actions->contains(assistantAction);
	}

	/// Where a node is written, for the Source page: the app's document as it runs (a previewed proposal's,
	/// while one is previewed), never a file on disk.
	/// @param arguments `at` (a text of at most mostSourceBytes) and `line`, the line to mark.
	/// @return Screen::source() with `blame` (left out if the history can't say) and `marked` (`line`, else the
	/// source's own, else left out); or `{"error"}`.
	[[nodiscard]] std::string sourceAt(const json& arguments) const {
		const std::optional<std::string> at = placeOf(arguments, "at");
		if(!at) return errorAnswer("expected a place to show: \"#id\", a JSON Pointer or a definition's address");
		try {
			json answer = screen.source(*at);
			if(json blame = blameOf(screen.versions(), answer.value("address", std::string())); !blame.is_null())
				answer["blame"] = std::move(blame);
			const json line = lineOf(arguments);
			if(!line.is_null()) answer["marked"] = line;
			else if(answer.contains("line")) answer["marked"] = answer["line"];
			return answer.dump(-1, ' ', false, json::error_handler_t::replace);
		} catch(const affresco::DocumentError& error) {
			return errorAnswer(error.what());
		}
	}

	/// What undoing an applied change would do, as the person, worked out without changing anything.
	/// @param arguments `commit`, and the choices made so far: `drop` and `keep` (choicesOf()).
	/// @return The plan (toJson(UndoPlan)), or `{"error"}` for an unknown commit or a malformed choice.
	[[nodiscard]] std::string planUndo(const json& arguments) const {
		try {
			const affresco::UndoOptions options = choicesOf(arguments, "changes.undoPlan");
			const affresco::UndoPlan plan =
			    screen.versions().undoPlan(arguments.value("commit", json()), undoAuthor, options);
			return affresco::toJson(plan).dump(-1, ' ', false, json::error_handler_t::replace);
		} catch(const affresco::DocumentError& error) {
			return errorAnswer(error.what());
		}
	}

	/// Undoes an applied change, as a new commit by the person, keeping every later change but those the
	/// choices take out.
	/// @param arguments `commit`, and the choices made on its plan: `drop`, `keep` and `head` (choicesOf()). Without
	/// them, a plain undo that keeps everything after it.
	/// @return Why not, or nothing.
	/// @throws DocumentError If it can't be undone as asked, or a choice is malformed.
	[[nodiscard]] std::string undo(const json& arguments) const {
		affresco::VersionControl& versions = screen.versions();
		const affresco::UndoOptions options = choicesOf(arguments, "changes.undo");
		const json revision = versions.undoRevision(arguments.value("commit", json()), undoAuthor, options);
		const std::optional<std::string> refused = versions.commit(revision);
		return refused.value_or("");
	}

	/// Asks the app's own assistant to undo a change another way, in the person's name: the agents answer
	/// with a proposal, which the person reviews like any other. Nothing is decided here.
	/// @param arguments `text`, the request (askedTextOf()).
	/// @return `{}`, or `{"error"}` without a text or without an assistant.
	[[nodiscard]] std::string askAssistant(const json& arguments) const {
		const std::optional<std::string> text = askedTextOf(arguments);
		if(!text)
			return errorAnswer("expected a request of 1 to " + std::to_string(mostAskBytes) +
			                   " bytes for the assistant");
		if(!canAsk()) return errorAnswer("this app has no assistant");
		screen.runAction(assistantAction, mainWindow.root(), json{{"text", *text}}.dump());
		return json::object().dump();
	}

	/// Gives the window's screen what it calls. Each runs on the main thread, so it may use the app's screen;
	/// it reads and decides only through version control, which judges it as the person's own.
	void registerCalls() {
		own->onCall("changes.list", [this](const std::string&) {
			followFilm();
			return list().dump();
		});
		own->onCall("changes.load", [this](const std::string& text) {
			return screen.fileChanges(argumentsOf(text)).dump(-1, ' ', false, json::error_handler_t::replace);
		});
		own->onCall("changes.source", [this](const std::string& text) { return sourceAt(argumentsOf(text)); });
		own->onCall("changes.preview", [this](const std::string& text) {
			const json arguments = argumentsOf(text);
			const int id = arguments.value("proposal", 0);
			if(screen.previewedProposal() == id) {
				screen.endPreview();
				return json::object().dump();
			}
			std::string error;
			return screen.previewProposal(id, &error) ? json::object().dump() : errorAnswer(error);
		});
		own->onCall("changes.accept", [this](const std::string& text) {
			const json arguments = argumentsOf(text);
			if(screen.previewedProposal()) screen.endPreview();
			std::string error;
			const std::string head = arguments.value("head", std::string());
			return screen.acceptProposal(arguments.value("proposal", 0), head, &error) ? json::object().dump()
			                                                                           : errorAnswer(error);
		});
		own->onCall("changes.reject", [this](const std::string& text) {
			const json arguments = argumentsOf(text);
			if(screen.previewedProposal()) screen.endPreview();
			screen.rejectProposal(arguments.value("proposal", 0), arguments.value("reason", std::string()));
			return json::object().dump();
		});
		own->onCall("changes.resolve", [this](const std::string& text) {
			const json arguments = argumentsOf(text);
			if(screen.previewedProposal()) screen.endPreview();
			const std::optional<std::string> refused =
			    screen.versions().resolveLeftOut(arguments.value("proposal", 0), arguments.value("path", std::string()),
				                                 arguments.value("take", std::string()) == "theirs", undoAuthor);
			return refused ? errorAnswer(*refused) : json::object().dump();
		});
		registerUndoCalls();
		registerFilmCalls();
	}

	/// Gives the window's screen the film's calls: the history, a place dragged to, play, pause, the end, and a
	/// restore of the version shown. Only the person's window has them: no peer shows a past version.
	void registerFilmCalls() {
		own->onCall("changes.history", [this](const std::string& text) {
			return history(argumentsOf(text)).dump(-1, ' ', false, json::error_handler_t::replace);
		});
		own->onCall("changes.scrub", [this](const std::string& text) { return scrub(argumentsOf(text)); });
		own->onCall("changes.play", [this](const std::string&) { return play(); });
		own->onCall("changes.pause", [this](const std::string&) { return pause(); });
		own->onCall("changes.endScrub", [this](const std::string&) { return endScrub(); });
		own->onCall("changes.restore", [this](const std::string&) { return restoreShown(); });
	}

	/// Gives the window's screen its undo calls: the plan, the undo as the person chose it, and the request to
	/// the app's assistant. Errors are answers the window shows, never exceptions.
	void registerUndoCalls() {
		own->onCall("changes.undoPlan", [this](const std::string& text) { return planUndo(argumentsOf(text)); });
		own->onCall("changes.undo", [this](const std::string& text) {
			try {
				const std::string refused = undo(argumentsOf(text));
				return refused.empty() ? json::object().dump() : errorAnswer(refused);
			} catch(const affresco::DocumentError& error) {
				return errorAnswer(error.what());
			}
		});
		own->onCall("changes.askUndo", [this](const std::string& text) { return askAssistant(argumentsOf(text)); });
	}
};

ChangesWindow::ChangesWindow(affresco::Application& app, affresco::Screen& screen, affresco::Window& window,
                             std::filesystem::path file, std::filesystem::path dataDir)
    : impl_(std::make_unique<Impl>(Impl{
          app, screen, window, std::move(file), std::move(dataDir), {}, nullptr, nullptr, 0, nullptr, 0, {}, {}})) {
	screen.onCall("changes.available", [](const std::string&) { return std::string("true"); });
	Impl* impl = impl_.get();
	screen.onCall("changes.open", [impl](const std::string& text) {
		impl->open(argumentsOf(text));
		return std::string("null");
	});
	impl->keys = window.onKey.connect([impl](const affresco::KeyEvent& event) {
#ifdef __APPLE__
		const bool command = event.mods.super();
#else
		const bool command = event.mods.control();
#endif
		if(event.key == affresco::Key::D && event.action == affresco::Action::Press && command && event.mods.shift())
			impl->open(json::object());
	});
}

ChangesWindow::~ChangesWindow() {
	impl_->mainWindow.onKey.disconnect(impl_->keys);
	if(impl_->screen.previewedCommit()) impl_->endScrub(); // the app goes back to now, its state saved again
	else impl_->stopPlaying();
}

affresco::Screen* ChangesWindow::opened() const noexcept { return impl_->own ? &*impl_->own : nullptr; }

} // namespace host
