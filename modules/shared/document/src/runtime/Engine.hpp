#pragma once

/// @file
/// format::Engine: a document that runs, with nothing that draws it.
///
/// It is split into subsystems, each a class with its own header that says what it does, what it keeps true and who
/// calls it:
/// - DocumentContext: colours, the theme, the locale, the globals, the screen shown;
/// - ComputedValues: the cached "computed" values;
/// - Tracker and Watches: the readers of the state, and the "watch" handlers;
/// - Steps: actions and their steps;
/// - Programs: a document's Lisp program, whose functions handlers and bindings call;
/// - Models and DataLayer: the application's data models, and the records;
/// - ServiceCalls, Connections and AsyncCalls: what runs outside the document and answers later;
/// - CommandCatalog and CommandRuns: the commands as tools for peers;
/// - Mirror and DeviceWrites: an app whose home is another device;
/// - Scheduler: timers, animations, debounces and deferred tasks.
///
/// What only an interface knows (a panel's place, whose press this is, a question to the person) it asks through its
/// virtual functions, which answer for a document nothing shows; ViewEngine answers for one in a window.

#include "Asks.hpp"
#include "AsyncCalls.hpp"
#include "CommandCatalog.hpp"
#include "CommandRuns.hpp"
#include "ComputedValues.hpp"
#include "Connections.hpp"
#include "DataLayer.hpp"
#include "DeviceWrites.hpp"
#include "DocumentContext.hpp"
#include "Mirror.hpp"
#include "Models.hpp"
#include "Programs.hpp"
#include "Scheduler.hpp"
#include "SectionRegistry.hpp"
#include "ServiceCalls.hpp"
#include "StepRegistry.hpp"
#include "Steps.hpp"
#include "Tracker.hpp"
#include "Watches.hpp"

#include "affresco/core/Identity.hpp"
#include "affresco/core/Loop.hpp"
#include "affresco/core/Sender.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/document/DocumentRuntime.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

/// A question only the person may answer, in words the runtime writes.
struct Question {
	std::string title;   ///< What is asked.
	std::string message; ///< What a yes does.
	std::string text;    ///< What it is about, shown whole.
	std::string accept;  ///< The word that accepts.
	std::string decline; ///< The word that declines.
};

/// The runtime's state: its registries and subsystems, and what the application registered. It observes the
/// VersionControl.
///
/// Subsystems reach each other through it. Declaration order is construction order: the registries first, then the
/// subsystems, which only keep a reference to the engine while it is built. Main thread only.
struct Engine : VersionObserver {
private:
	Sender self_;             ///< Who the document's own steps come from, with no panel.
	UpdateCounters counters_; ///< See counters().
	bool queued_ = false;     ///< Whether an update waits (queueUpdate()).

public:
	/// Sets the runtime up.
	/// @param runtime The public object, for its signals.
	/// @param vcs The document and state; outlive the engine.
	/// @param baseDirectory Where relative paths are resolved from.
	Engine(DocumentRuntime& runtime, VersionControl& vcs, std::filesystem::path baseDirectory);

	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	Engine(Engine&&) = delete;
	Engine& operator=(Engine&&) = delete;
	/// Stops listening to the version control, which outlives the engine.
	~Engine() override;

	DocumentRuntime& owner;                 ///< For onEvent, onError, onSend, onConnect and onUpdated.
	VersionControl& versions;               ///< The document and state.
	Loop* loop = nullptr;                   ///< Set by DocumentRuntime::start(): before it, nothing runs later.
	identity::Identity* identity = nullptr; ///< The host's sign-in (DocumentRuntime::setIdentity()), or none.
	/// Expires with the engine: what comes back later from outside (a sign-in finishing) checks it first.
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);

	std::shared_ptr<const StepRegistry> steps = builtInSteps(); ///< Steps, by group (shared, read-only).
	std::shared_ptr<const SectionRegistry> sections = builtInSections(); ///< Document sections, for the catalog.
	Shapes shapes; ///< The roles collections' fields play: the format's, then the application's (Runtime::shapes()).

	std::map<std::string, DocumentRuntime::Action, std::less<>> nativeActions; ///< Native actions.
	/// Native functions for "call" with results.
	std::map<std::string, DocumentRuntime::Call, std::less<>> nativeCalls;
	std::map<std::string, DocumentRuntime::AsyncCall, std::less<>> asyncCalls; ///< Slow native functions, on workers.
	DocumentRuntime::UnhandledAction unhandled;                                ///< Actions nobody handles.
	bool placeholderCalls = false;  ///< See DocumentRuntime::setPlaceholderCalls().
	bool handlersSuspended = false; ///< See DocumentRuntime::setHandlersSuspended().
	int hostRunning = 0;            ///< Depth of DocumentRuntime::runHostAction().

	Mirror mirror{*this};             ///< Off, unless the app's home is another device (before document: it asks).
	DeviceWrites deviceWrites{*this}; ///< What follows from other devices' writes, at their home (before document).
	DocumentContext document;         ///< Colours, theme, globals, the screen shown.
	Scheduler scheduler;              ///< Timers and deferred tasks.
	Tracker tracker{*this};           ///< The readers of the state, run before the walk over the panels.
	ComputedValues computed{*this};   ///< The "computed" values, each a reader (after the tracker: it leaves it).
	Watches watches{*this};           ///< The "watch" handlers.
	Steps runner;                     ///< Actions.
	Programs programs;                ///< The document's live program, if it has one.
	/// Who the steps running now come from, while a program runs them; nullptr for the screen's own
	/// (Programs::checkStep()).
	const StepAuthority* authority = nullptr;
	Models models;               ///< The application's data models (their changes reach the others).
	Connections connections;     ///< The declared connections (RFC 0003), started by "request" and "subscribe".
	ServiceCalls serviceCalls;   ///< Service calls and subscriptions (RFC 0002).
	Asks asks;                   ///< The person's requests to the agents ("ask") and their replies.
	AsyncCalls calls;            ///< Slow native calls (joins their workers).
	Connection peersChanged = 0; ///< On versions.onReviewChanged: who is connected (the "peers" variable).
	DataLayer data{*this};       ///< The records: the store following the "models", the `data` variable.
	/// Who may run the commands as peers, and the runs (DocumentRuntime::setRunControl()); nullptr: none.
	RunControl* runControl = nullptr;
	Connection runsChanged = 0;           ///< On runControl->onChanged: the `runs` and `runGrants` variables.
	CommandCatalog commandCatalog{*this}; ///< Main's commands, as tools for peers.
	CommandRuns commandRuns{*this};       ///< Runs them as their runners, and undoes runs.

	/* VersionObserver (EngineVersions.cpp) */
	/// Re-reads what the document derives, then brings everything in line with it.
	void documentChanged() override;
	/// As documentChanged(), doing only what the change needs: a change of the state only is an update of what
	/// reads it; otherwise each part that reads sections of the document reads them again only if the change touched
	/// one, and what an interface compiled of the rest is kept.
	/// @param change What changed.
	void documentChangedWith(const DocumentChange& change) override;
	/// Marks what the review shows changed (the review globals and the `peers`, `runs` and `runGrants`
	/// variables) and schedules an update of what reads them only: a proposal, a decision or a run never changes the
	/// document, so nothing else is evaluated again.
	void proposalsChanged() override;

	/// Logs an error (stderr unless the application set a log sink) and fires onError.
	/// @param message The error.
	void report(const std::string& message);
	/// Reports what a section of the screen can't use: what the host chose not to give (a folder, a program, the
	/// network, a host to connect to) is logged as information, since the app runs without it and shows it as refused;
	/// anything else (a declaration that is wrong) is reported as an error.
	/// @param message What is refused.
	void reportRefused(const std::string& message);
	/// Seconds on the loop's clock, which its timers read too (a steady clock before start()).
	/// @return Now.
	[[nodiscard]] double now() const noexcept;

	/* Updates: the whole document at once here; an interface walks its panels */

	/// Asks for one update after the event, of what reads the state changed.
	virtual void requestStateUpdate();
	/// Asks for one update after the event, of everything.
	/// @param reason Why, for UpdateCounters::fullReason.
	virtual void requestReconcile(std::string_view reason = "requested");
	/// Brings what reads the changes marked in line, now.
	virtual void updateNow();
	/// Brings everything in line with a version of the document, now.
	/// @param reason Why, for UpdateCounters::fullReason.
	virtual void showAll(std::string_view reason);
	/// What the last update cost, and the counts of the one running.
	/// @return They.
	[[nodiscard]] virtual UpdateCounters& counters() noexcept { return counters_; }
	/// Whether each partial update is checked against a full one.
	/// @return false unless an interface says so.
	[[nodiscard]] virtual bool verifying() const noexcept { return false; }

	/* Who sends, and whose input it is */

	/// Who the document's own steps come from: the root panel, where there is one.
	/// @return It.
	[[nodiscard]] virtual Sender& rootSender() noexcept { return self_; }
	/// Whether a sender is still there. It may be gone: only its address is compared.
	/// @param sender The sender, or nullptr.
	/// @return Whether it is.
	[[nodiscard]] virtual bool standing(const Sender* sender) const noexcept { return sender == &self_; }
	/// The variables of the place in the document a sender was built from.
	/// @param sender The sender.
	/// @return They; none for a sender that isn't from the document.
	[[nodiscard]] virtual SharedScope localsOf(const Sender& sender) const;
	/// The sender for steps that run later than what sent them.
	/// @param sender Who sent them, perhaps gone since.
	/// @return It if it still stands, else the root; nullptr before start().
	[[nodiscard]] Sender* senderFor(Sender* sender) noexcept;
	/// Whether the person's own press is being delivered to this app: a key, a typed character, a click or a menu
	/// choice, with no binding pressing for the screen meanwhile. What only the person may start or decide (a review, a
	/// pick, a paste) asks this.
	/// @return Whether it is so: never where nothing is shown.
	[[nodiscard]] virtual bool personPressing() const { return false; }
	/// Whether the person's input is being delivered to this app, a move or a scroll included. Control steps ask this
	/// (Steps::checkControl()).
	/// @return Whether it is so.
	[[nodiscard]] virtual bool personRouting() const { return false; }
	/// Whether the person, or the application's own code, starts what runs now. What changes the person's desktop
	/// (filling the display, ending the app) asks this.
	/// @return Whether it is so.
	[[nodiscard]] virtual bool personStarted() const { return hostRunning > 0; }
	/// Asks the person something the document can't answer for them.
	/// @param question The question.
	/// @param answered Called with their answer, later.
	/// @return An id for dismissQuestion(); 0 if it isn't asked (one waits already, or nobody is there).
	virtual std::uint64_t confirm(const Question& question, std::function<void(bool yes)> answered);
	/// Takes a question back, unanswered.
	/// @param id From confirm().
	virtual void dismissQuestion(std::uint64_t id) { static_cast<void>(id); }

	/* What an interface shows, as values read it */

	/// The `nodes` variable: a node's geometry by id.
	/// @param id The id.
	/// @return `{x, y, width, height, visible}`, or null where it isn't drawn.
	[[nodiscard]] virtual json nodeGeometry(std::string_view id) const;
	/// The `window` global.
	/// @return The window's size, scale and the like; empty without one.
	[[nodiscard]] virtual json windowValue() const { return json::object(); }
	/// The `form` global: the form of the document shown.
	/// @return Its name; "full" for the root.
	[[nodiscard]] virtual json formShown() const { return "full"; }
	/// The `context` variable: where the focus is, and the nodes' own "context" keys.
	/// @return It, with no focus where nothing is shown.
	[[nodiscard]] virtual json contextValue();
	/// The "keys" of the nodes shown that have an id, for the `keybindings` variable.
	/// @return The id and the keys of each, valid until the nodes change.
	[[nodiscard]] virtual std::vector<std::pair<std::string, const json*>> nodeKeys() { return {}; }
	/// Whether the person looks at a collection through a lens: only then do values ask for lensItems().
	/// @return Whether they do.
	[[nodiscard]] virtual bool lensesActive() const noexcept { return false; }
	/// The items of a collection as a lens shows them.
	/// @param address The collection.
	/// @param part What of it.
	/// @param locals The variables.
	/// @param where Its place, for errors.
	/// @return They.
	[[nodiscard]] virtual json lensItems(std::string_view address, std::string_view part, const Scope& locals,
	                                     const std::string& where);
	/// Writes the change a lens asks for.
	/// @param sender Who asks.
	/// @param locals The variables.
	/// @param where Its place, for errors.
	virtual void writeLens(Sender& sender, const Scope& locals, const std::string& where);
	/// Whether what moves is shown at its end at once: the person asked for less motion, or nobody looks.
	/// @return Whether it is.
	[[nodiscard]] virtual bool reducedMotion() const { return true; }
	/// Tells which way the locale chosen is written.
	/// @param rightToLeft Whether from right to left.
	virtual void writtenRightToLeft(bool rightToLeft) { static_cast<void>(rightToLeft); }
	/// Reads what an interface draws the document with (its fonts), changing nothing yet.
	/// @param read The document.
	/// @param numbers Its number tokens.
	/// @return What puts it in place, or none.
	/// @throws DocumentError If it can't be read.
	[[nodiscard]] virtual std::function<void()> readLooks(const json& read, const NumberTable& numbers);
	/// Whether the document may show a file to another device: one of its own folder, or a folder the host allows.
	/// @param file The file.
	/// @return Whether it may.
	[[nodiscard]] virtual bool fileAllowed(const std::filesystem::path& file) const;
	/// The record of something the person pointed at.
	/// @param id Its id.
	/// @return It, or nullptr if the person has made none of that id.
	[[nodiscard]] virtual const json* pickRecord(std::string_view id) const;
	/// The records of picks, for a request.
	/// @param ids Their ids.
	/// @return They.
	[[nodiscard]] virtual json pickRecords(std::span<const std::string> ids) const;
	/// Forgets picks: a request has them now.
	/// @param ids Their ids.
	virtual void forgetPicks(std::span<const std::string> ids) { static_cast<void>(ids); }
	/// Where a change landed, against what a drawing named (landed()).
	/// @param sketch The drawing's record.
	/// @param touches The places the change touched.
	/// @return What landed() gives.
	[[nodiscard]] virtual json landedOn(const json& sketch, std::span<const std::string> touches);

protected:
	/* What an interface follows of a version (EngineVersions.cpp) */

	/// A version is about to change what is shown.
	virtual void versionBegins() {}
	/// Drops what was compiled of the version before, all of it or what a change touched.
	/// @param change The change, or nullptr for all of it.
	virtual void versionRead(const DocumentChange* change) { static_cast<void>(change); }
	/// The sounds or the other windows the document declares may have changed.
	/// @param sounds Whether the sounds may.
	/// @param windows Whether the windows may.
	virtual void sectionsRead(bool sounds, bool windows) {
		static_cast<void>(sounds);
		static_cast<void>(windows);
	}
	/// Whether only the lists of children a change touched need to be built again.
	/// @return Empty if so, else why everything must be.
	[[nodiscard]] virtual std::string_view beyondLists() const { return {}; }
	/// Marks the lists of children a change touched, for the panels that show them.
	virtual void markLists() {}

private:
	/// Has each part that reads sections of the document read again those a revision changed, and moves the
	/// state's version on (documentChangedWith()).
	/// @param change What changed: some sections, with the document of before.
	void readChangedSections(const DocumentChange& change);
	/// Runs an update of the document alone.
	/// @param full Whether of everything.
	/// @param reason Why, if so.
	void update(bool full, std::string_view reason);
	/// Runs an update after the event, once however often it is asked for.
	void queueUpdate();
};

} // namespace affresco::format
