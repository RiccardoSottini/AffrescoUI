#pragma once

/// @file
/// format::Engine: the runtime's composition root, which owns its registries and subsystems.
///
/// The runtime is split into subsystems, each a class with its own header that says what it does, what it keeps true
/// and who calls it:
/// - DocumentContext: colours, fonts, the theme, the globals, the screen shown;
/// - ComputedValues: the cached "computed" values;
/// - Builder: a node's children after "use", "repeat", "when", "let", "with", "check" and styles, from the nodes its
///   CompiledCache compiles;
/// - Reconciler: the records of the panels built, keeping them in line with the document; its ChildList builds each
///   panel's children;
/// - UpdateFrame and Watches: what every update does around the walk over the panels, and the "watch" handlers;
/// - Properties: a node's evaluated values on its panel;
/// - Events: input on the panels and the window, as handlers;
/// - Steps: actions and their steps;
/// - Programs: a document's Lisp program, whose functions handlers and bindings call;
/// - LensLayer: the collections the person shows through lenses, their own view, never the document's;
/// - FormLayer: the form of the app shown (the "forms" section), chosen in each update, and the switch;
/// - Scheduler: timers, animations, debounces, transitions and deferred tasks;
/// - and the catalog (Catalog.hpp), built from the registries.
/// Node types (TypeRegistry), steps (StepRegistry) and document sections (SectionRegistry) register from their own
/// files.

#include "affresco/core/Identity.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/format/Runtime.hpp"

#include "Asks.hpp"
#include "AudioPlayers.hpp"
#include "AsyncCalls.hpp"
#include "Builder.hpp"
#include "ComputedValues.hpp"
#include "CommandCatalog.hpp"
#include "CommandRuns.hpp"
#include "Connections.hpp"
#include "DataLayer.hpp"
#include "DocumentContext.hpp"
#include "Events.hpp"
#include "FormLayer.hpp"
#include "LensLayer.hpp"
#include "DeviceWrites.hpp"
#include "Handover.hpp"
#include "Listening.hpp"
#include "Mirror.hpp"
#include "Models.hpp"
#include "Picks.hpp"
#include "PortalRoots.hpp"
#include "Programs.hpp"
#include "Properties.hpp"
#include "Reconciler.hpp"
#include "Scheduler.hpp"
#include "SectionRegistry.hpp"
#include "SecondWindows.hpp"
#include "ServiceCalls.hpp"
#include "TerminalSessions.hpp"
#include "StepRegistry.hpp"
#include "Steps.hpp"
#include "Tracker.hpp"
#include "TypeRegistry.hpp"
#include "UpdateFrame.hpp"
#include "Verify.hpp"
#include "Watches.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace affresco::format {

/// The runtime's state: its registries and subsystems, and what the application registered. It observes the
/// VersionControl.
///
/// Subsystems reach each other through it. Declaration order is construction order: the registries first, then the
/// subsystems, which only keep a reference to the engine while it is built. Main thread only.
struct Engine : VersionObserver {
	/// Sets the runtime up: registers the built-in types and steps.
	/// @param runtime The public object, for its signals.
	/// @param vcs The document and state; outlive the engine.
	/// @param baseDirectory Where font paths are resolved from.
	Engine(Runtime& runtime, VersionControl& vcs, std::filesystem::path baseDirectory);

	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	Engine(Engine&&) = delete;
	Engine& operator=(Engine&&) = delete;
	/// Stops listening to the version control, which outlives the engine, detaches its image documents and ends
	/// its terminals' programs.
	~Engine() override;

	Runtime& owner;                         ///< For onEvent, onError, onSend, onConnect and onUpdated.
	VersionControl& versions;               ///< The document and state.
	Window* window = nullptr;               ///< Set by Runtime::build().
	identity::Identity* identity = nullptr; ///< The host's sign-in (Runtime::setIdentity()), or none.
	/// Expires with the engine: what comes back later from outside (a sign-in finishing) checks it first.
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);

	TypeRegistry types;                                         ///< Node types: built in, then the application's.
	std::shared_ptr<const StepRegistry> steps = builtInSteps(); ///< Steps, by group (shared, read-only).
	std::shared_ptr<const SectionRegistry> sections = builtInSections(); ///< Document sections, for the catalog.
	Shapes shapes; ///< The roles collections' fields play: the format's, then the application's (Runtime::shapes()).

	std::map<std::string, Runtime::Action, std::less<>> nativeActions; ///< Native actions.
	std::map<std::string, Runtime::Call, std::less<>> nativeCalls;     ///< Native functions for "call" with results.
	std::map<std::string, Runtime::AsyncCall, std::less<>> asyncCalls; ///< Slow native functions, on workers.
	Runtime::UnhandledAction unhandled;                                ///< Actions nobody handles.
	bool placeholderTypes = false;                                     ///< Unknown types become plain panels.
	bool placeholderCalls = false;                                     ///< See Runtime::setPlaceholderCalls().
	bool handlersSuspended = false;                                    ///< See Runtime::setHandlersSuspended().
	bool fileDialogsAllowed = true;                                    ///< See Runtime::allowFileDialogs().
	bool otherWindowsAllowed = true;                                   ///< See Runtime::allowOtherWindows().
	int hostRunning = 0;                                               ///< Depth of Runtime::runHostAction().
	/// The windows the app's portals are in (Runtime::openPortal()): besides the main window, the only ones whose
	/// presses count as the person's for this app's handlers (personPressing()). Empty while no portal is open. The
	/// windows belong to the host, which takes each one out before it goes.
	std::vector<Window*> portalWindows;
	std::string portalError;      ///< Why the latest Runtime::openPortal() opened nothing (Runtime::portalError()).
	json menuBar = json::array(); ///< The native menu bar last shown (showMenuBar()).
	json icon;                    ///< The "window.icon" last shown (showIcon() in Reconciler.cpp), or null.
	ImageCache::Request iconFile; ///< Its file, while it is decoded.
	Panel unattached;             ///< The sender of steps run without a window (Runtime::runOnce()).
	/// The files the OS last dropped on the window: what an "attach" step's "from" may name (AttachSteps.cpp).
	std::vector<std::string> droppedFiles;

	Mirror mirror{*this};             ///< Off, unless the app's home is another device (before document, as lenses).
	Handover handover{*this};         ///< What the person is at, for another device of theirs to go on with.
	DeviceWrites deviceWrites{*this}; ///< What follows from other devices' writes, at their home (before document).
	LensLayer lenses{*this};          ///< The collections the person shows through lenses (before document: it asks).
	FormLayer forms{*this};           ///< The form shown in place of the root (before document, as lenses).
	DocumentContext document;         ///< Colours, fonts, theme, globals, the screen shown.
	Builder builder;                  ///< Expands children.
	Scheduler scheduler;              ///< Timers and deferred tasks.
	Properties properties;            ///< Values on panels.
	Tracker tracker{*this};           ///< The readers of the state, run before the walk.
	ComputedValues computed{*this};   ///< The "computed" values, each a reader (after the tracker: it leaves it).
	Reconciler reconciler;            ///< Records; updates.
	UpdateFrame frame{*this};         ///< What every update does around the walk over the panels.
	Watches watches{*this};           ///< The "watch" handlers.
	Verify verify{*this};             ///< Verify mode: each partial update checked against a full pass.
	Events events;                    ///< Input.
	Steps runner;                     ///< Actions.
	PortalRoots portals{*this};       ///< The portals open (Runtime::openPortal()).
	Programs programs;                ///< The document's live program, if it has one.
	/// Who the steps running now come from, while a program runs them; nullptr for the screen's own
	/// (Programs::checkStep()).
	const StepAuthority* authority = nullptr;
	Models models;             ///< The application's data models (their changes reach the others).
	Connections connections;   ///< The declared connections (RFC 0003), started by "request" and "subscribe".
	ServiceCalls serviceCalls; ///< Service calls and subscriptions (RFC 0002).
	/// The terminals `terminal` nodes show and the terminal steps run lines in; shared with the views, which may
	/// outlive the engine (its destructor stops their programs and their calls).
	std::shared_ptr<TerminalSessions> terminals = std::make_shared<TerminalSessions>(serviceCalls);
	Asks asks;   ///< The person's requests to the agents ("ask") and their replies.
	Listening listening{*this}; ///< The microphone, for "listen" steps, and the `listening` variable.
	Picks picks; ///< What the person pointed at ("pick") and has neither removed nor sent.
	/// Which file holds an entry of a JSON document (Runtime::setFileOf()); empty: the files aren't known.
	std::function<FileOf(std::string_view pointer)> fileOf;
	/// Opens a web address the person said yes to (Runtime::setWebOpener()); empty: this host opens none.
	std::function<bool(const std::string& url)> openWebAddress;
	std::uint64_t webQuestion = 0;     ///< The openUrl question shown (Window::confirm()'s id), or 0.
	AsyncCalls calls;                  ///< Slow native calls (last: destroyed first, joining their workers).
	Connection peersChanged = 0;       ///< On versions.onReviewChanged: who is connected (the "peers" variable).
	AudioPlayers audio{*this};         ///< The declared sounds, played by "audio" steps.
	DataLayer data{*this};             ///< The records: the store following the "models", the `data` variable.
	SecondWindows otherWindows{*this}; ///< The "windows" section's windows, and the `windows` variable.
	/// Who may run the commands as peers, and the runs (Runtime::setRunControl()); nullptr: none.
	RunControl* runControl = nullptr;
	Connection runsChanged = 0;           ///< On runControl->onChanged: the `runs` and `runGrants` variables.
	CommandCatalog commandCatalog{*this}; ///< Main's commands, as tools for peers.
	CommandRuns commandRuns{*this};       ///< Runs them as their runners, and undoes runs.

	/* VersionObserver (EngineVersions.cpp) */
	/// Re-reads colours and fonts, then reconciles, asking for a morph of the change (MorphCause::Revision).
	void documentChanged() override;
	/// As documentChanged(), doing only what the change needs: a change of the state only is an update of what
	/// reads it; otherwise each part that reads sections of the document reads them again only if the change touched
	/// one, the compiled nodes of what didn't change are kept, and every panel is reconciled. Any change asks for a
	/// morph (MorphCause::Revision).
	/// @param change What changed.
	void documentChangedWith(const DocumentChange& change) override;
	/// Has each part that reads sections of the document read again those a revision changed, keeps the
	/// compiled nodes of what didn't change, and moves the state's version on (documentChangedWith()).
	/// @param change What changed: some sections, with the document of before.
	void readChangedSections(const DocumentChange& change);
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

	/* The person's input (Engine.cpp): the one place that says which windows' input is the person's for this app */

	/// Whether the person's own press is being delivered to this app: a key, a typed character, a click or a menu
	/// choice in its main window or one of its portals, with no binding pressing for the screen meanwhile
	/// (Window::routingOwnPress()). What only the person may start or decide (a review, a pick, a paste) asks this.
	/// @return Whether it is so.
	[[nodiscard]] bool personPressing() const;
	/// The window the person's own press is being delivered in (personPressing()): what a press starts there, such as
	/// the microphone's mark, shows there.
	/// @return The main window or a portal's, or nullptr if there is no such press.
	[[nodiscard]] Window* pressedWindow() const;
	/// Whether the person's input is being delivered to this app, a move or a scroll included, in its main window
	/// or one of its portals (Window::routingInput()). Control steps ask this (Steps::checkControl()).
	/// @return Whether it is so.
	[[nodiscard]] bool personRouting() const;
	/// Whether the person, or the application's own code, starts what runs now: the host running an action
	/// (hostRunning), or a press (Window::routingPress()) in the main window, a portal or a window of the "windows"
	/// section. What changes the person's desktop (filling the display, ending the app) asks this.
	/// @return Whether it is so.
	[[nodiscard]] bool personStarted() const;
	/// Whether a query answers true for the main window or one of the portal windows.
	/// @param query What to ask each window, such as &Window::routingOwnPress.
	/// @return Whether one of them answers true.
	[[nodiscard]] bool anyInputWindow(bool (Window::*query)() const noexcept) const;
	/// Seconds on the window's clock, which its timers read too (a steady clock before build()).
	/// @return Now.
	[[nodiscard]] double now() const noexcept;
};

} // namespace affresco::format
