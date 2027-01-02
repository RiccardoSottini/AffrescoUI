#pragma once

/// @file
/// format::DocumentRuntime: runs a screen document with nothing that draws it.

#include "affresco/core/CallProgress.hpp"
#include "affresco/core/Commands.hpp"
#include "affresco/core/DataModel.hpp"
#include "affresco/core/Executor.hpp"
#include "affresco/core/Identity.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/core/Loop.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/core/ProgramConsole.hpp"
#include "affresco/core/Sender.hpp"
#include "affresco/core/Services.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/document/Shapes.hpp"
#include "affresco/document/Usage.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::data {
class Store;
} // namespace affresco::data

namespace affresco::format {

struct Engine;
class ComposedVersions;
class DeviceWrites;
class Mirror;
class RuntimeConsole;

/// What an update of a document costs, whatever shows it.
struct UpdateCounters {
	std::uint64_t updates = 0;         ///< Updates since the runtime started.
	double milliseconds = 0;           ///< How long the last one took.
	std::size_t computedEvaluated = 0; ///< "computed" values it evaluated (not those it found cached).
	std::size_t variablesBuilt = 0;    ///< Variables the host builds that it built.
	bool full = false;                 ///< Whether it evaluated everything rather than what read the changes.
	/// Why it was full: "revision", "resize", "appearance", "screen", "too many changes", "requested" or
	/// "first"; empty when it wasn't.
	std::string_view fullReason{};
};

/// Runs a document: its state and records, computed values, commands and steps, program, services and connections, with
/// no panel, window or font. format::Runtime (affresco/format/Runtime.hpp) adds the interface to it.
///
/// The document and the state come from a VersionControl (which must outlive the runtime). The runtime observes it:
/// when a revision lands it follows it, and one it can't run is refused, which rolls it back. Changes during one event
/// are followed by one update, on the Loop given to start(). A step only an interface runs (a focus, a window) is
/// refused by name. Main thread only.
class DocumentRuntime {
public:
	/// A native action. What it comes from is a panel only where the interface runs the document.
	using Action = std::function<void(Sender& sender)>;
	/// A native function for "call" steps: takes the step's "with" value, returns what "into" stores. Throwing
	/// std::exception runs the step's "onError" steps (with `error`).
	using Call = std::function<json(const json& arguments)>;
	/// A slow native function for "call" steps, run on a worker thread: like Call, and it may report progress
	/// and partial results, and should stop soon once the call is cancelled (both through @p call).
	using AsyncCall = std::function<json(const json& arguments, CallProgress& call)>;
	/// Fallback handler of actions nobody handles.
	using UnhandledAction = std::function<void(const std::string& action, Sender& sender)>;

	/// Reads the document and starts observing @p versions.
	/// @param versions The document's version control; must outlive the runtime.
	/// @param baseDirectory Where relative paths are resolved from.
	/// @throws DocumentError If the document can't run (a colour or a program that doesn't load).
	DocumentRuntime(VersionControl& versions, std::filesystem::path baseDirectory);
	/// Stops what runs: its timers, calls and subscriptions.
	virtual ~DocumentRuntime();

	DocumentRuntime(const DocumentRuntime&) = delete;
	DocumentRuntime& operator=(const DocumentRuntime&) = delete;
	DocumentRuntime(DocumentRuntime&&) = delete;
	DocumentRuntime& operator=(DocumentRuntime&&) = delete;

	/// Starts the document, once its host registered what it uses: loads its services, brings its values up to date and
	/// runs "onLoad" after that. The interface starts it when it builds a window (Runtime::build()).
	/// @param loop Runs its timers and what it defers; outlives the runtime.
	void start(Loop& loop);

	/* Behaviour */

	/// Registers a native action, used when the document has no action of that name.
	/// @param name The action name.
	/// @param action The handler.
	void onAction(std::string name, Action action);
	/// Sets what happens with actions nobody handles (default: a message on stderr).
	/// @param fallback The handler.
	void onUnhandledAction(UnhandledAction fallback);
	/// Registers a native function for `{"call": name, "with": ..., "into": "state.x"}` steps.
	/// @param name The function's name.
	/// @param call The function.
	void onCall(std::string name, Call call);
	/// Makes a `call` of a native nobody registered do nothing instead of an error: for a check of a screen
	/// without the host that registers its natives (a host's own window). Off by default.
	/// @param enabled true to allow them.
	void setPlaceholderCalls(bool enabled);
	/// Registers a slow native function for "call" steps: it runs on a worker thread, so no frame waits for it.
	/// The step may add "loading" (a state path, true while it runs), "progress" (a state path, from 0 to 1),
	/// "timeout" (milliseconds) and "then" (steps run with `result`); `{"cancel": name}` stops its calls. Results
	/// arrive through the Executor (the Application, from createWindow()); without one, it runs at once. Destroying the
	/// runtime waits for the functions running, so they should check CallProgress::cancelled().
	/// @param name The function's name (taken over a Call of the same name).
	/// @param call The function; called on a worker thread, so it must not touch panels or the runtime.
	void onAsyncCall(std::string name, AsyncCall call);
	/// Sets where the results of asynchronous calls and services are posted.
	/// @param executor The executor (outlives the runtime), or nullptr to run them at once.
	void setExecutor(Executor* executor) noexcept;
	/// Sets the services the document's "services" section declares (RFC 0002): it loads them now and again
	/// whenever the section changes, reporting each one refused through onError. "invoke", "subscribe" and "respond"
	/// steps talk to them; results arrive through the Executor, like those of asynchronous calls.
	/// @param services The services (outlive the runtime, or are replaced first), or nullptr for none.
	void setServices(services::Services* services);
	/// Sets the network the document's "connections" section uses (RFC 0003): "request" and "subscribe" steps
	/// reach a connection only through it, and only once the host allowed the connection's origin. The connections
	/// load again.
	/// @param network The network (outlives the runtime, or is replaced first), or nullptr: every connection is
	/// refused.
	virtual void setNetwork(network::Network* network);
	/// Uses another address for the servers the document is a client of (RFC 0009), from the next time the connections
	/// load.
	/// @param address The address, or "" for the document's own.
	void setServerAddress(std::string address);
	/// Sets the sign-in the connections' "auth" use (net::SignIn): it is told the providers the document
	/// declares, adds the bearer token to their requests, and shows its states as the "auth" variable.
	/// @param identity The sign-in (outlives the runtime, or is replaced first), or nullptr: no connection with "auth"
	/// is signed in.
	void setIdentity(identity::Identity* identity);
	/// Sets the locale the host found on the computer (systemLocale()): the `locale` variable, the language
	/// `t()` translates to and the formats of numbers and dates, where the "strings" section names no "locale".
	/// @param tag "fr-CA" or "fr_CA.UTF-8"; "" for the section's "default", else "en".
	void setLocale(std::string tag);
	/// Registers a data model the document shows by repeating over its name: its rows are read one at a time, and a
	/// change of a row updates only what reads that row. The document writes `"repeat": {"in": "models.<name>"}`;
	/// agents see its count, shape and a sample.
	/// @param name Its name: letters, digits and "_", not starting with a digit.
	/// @param model The model, or nullptr to remove it.
	/// @throws std::invalid_argument If the name isn't one.
	void setModel(std::string name, std::shared_ptr<DataModel> model);
	/// Gives the screen the store its records live in (the document's "models"; SCREEN_FORMAT.md, "Data:
	/// models and records"); it follows the models from now on. Until one is given, the runtime keeps its records in
	/// memory.
	/// @param store The store (outlives the runtime, or is replaced first), or nullptr for an in-memory one.
	/// @param oldState A state an earlier version of the app kept on disk, for the models' "importFrom" (or nullptr).
	/// @throws DocumentError If the store's records don't fit the models.
	void setDataStore(data::Store* store, const json* oldState = nullptr);
	/// The store the screen's records live in: the host's, or the runtime's own in-memory one.
	/// @return It (while a proposal is previewed, still main's: the preview writes a copy).
	[[nodiscard]] data::Store& dataStore() noexcept;
	/// What expressions read as `data`: each collection's records and each declared query's results.
	/// @return It (an object).
	[[nodiscard]] json dataValue();
	/// Sets who the write steps (insert, update, delete, importCsv) write as: "app" (the person using the app)
	/// by default. A host running steps for an agent (a reviewed run-once step) sets the agent's name around them, so
	/// the journal names it and the screen's data rules (`/data/<collection>`) apply.
	/// @param author The author ("" for "app").
	void setDataAuthor(std::string author);
	/// Lets importCsv steps read files in a folder besides the screen's own.
	/// @param directory The folder.
	void allowDataDirectory(const std::filesystem::path& directory);
	/// The roles this screen's shapes give fields, for the application to register its own (Shapes::registerRole()).
	/// @return Them, owned by the runtime.
	[[nodiscard]] Shapes& shapes() noexcept;

	/// Runs an action as if a panel triggered it.
	/// @param name The action (from the document, else native).
	/// @param sender The panel it comes from.
	/// @param event Available to the action as "event".
	void runAction(std::string_view name, Sender& sender, const json& event);
	/// Runs an action as the document's own, with no panel it comes from.
	/// @param name The action (from the document, else native).
	/// @param event Available to the action as "event".
	void runAction(std::string_view name, const json& event);
	/// Runs an action for the application's own code (Screen::runAction()): what it starts counts as the
	/// person's, as their press does, so a step only the person may start (filling the display) runs from it.
	/// @param name The action (from the document, else native).
	/// @param sender The panel it comes from.
	/// @param event Available to the action as "event".
	void runHostAction(std::string_view name, Sender& sender, const json& event);
	/// Runs steps a commit carries ("run": VERSION_CONTROL.md, "Assets"), once, as the root panel's, after the
	/// event or update in progress (at once without a window): the steps a revision runs when it lands. Errors are
	/// reported, never thrown. They aren't the person's input: control steps, which the rules refuse in "run", fail.
	/// @param steps The steps.
	/// @param commit The commit, for errors and as `event.commit`.
	void runOnce(const json& steps, const std::string& commit);
	/// Keeps the panels in line with the document without running what the document runs because they
	/// changed: while suspended, no "onShow", "onHide" or "watch" handler is scheduled, "autofocus" takes no focus,
	/// and colours change without their transitions. For a document shown only for a moment, e.g. a proposal drawn
	/// for a picture, which must change nothing the person sees or what runs next.
	/// @param suspended true to suspend them, false to go back to normal.
	void setHandlersSuspended(bool suspended) noexcept;
	/// Tells whether the document has an action of that name.
	/// @param name The action.
	/// @return true if "actions" has it.
	[[nodiscard]] bool hasAction(std::string_view name) const;
	/// Takes a reply to a request the screen sent (onAsk): it is kept in the "requests" variable with the
	/// proposals its replier made since, and runs the action "ask:reply" with `{"request", "from", "text", "done",
	/// "error", "proposals", "time"}`. A reply never approves anything: that action can't accept, reject, restore,
	/// revert or undo.
	/// @param reply `{"request": id, "from"?, "text"?, "done"? (true: the last one), "error"?}`, e.g. a peer's
	/// "reply" message.
	/// @return false if it answers none of the screen's requests (it is for someone else).
	bool receiveReply(const json& reply);
	/// The screen's program, for an editor connected to the app (net::EditorServer): evaluating as the person
	/// and looking names up. Only the host's own code evaluates through it, after the person paired the editor.
	/// @return It, owned by the runtime and valid for its life.
	[[nodiscard]] ProgramConsole& console() noexcept;
	/// What makes this runtime show an app whose home is another device, for the screen module (DeviceMirror).
	/// @return It, owned by the runtime and valid for its life.
	[[nodiscard]] Mirror& mirror() noexcept;
	/// What other devices write into this app, whose home is here, for the screen module (DeviceHome).
	/// @return It, owned by the runtime and valid for its life.
	[[nodiscard]] DeviceWrites& deviceWrites() noexcept;
	/// Sets whether the steps that decide on the app's versions and runs work here (`accept`, `reject`, `preview`,
	/// `restore`, `revert`, `undo`, `propose`, `allowRun`, `evaluate`, `attach`, `signIn`, the terminals' and the
	/// like): they do unless a host shows its app to someone it isn't the app of, who may only use it. Off, each fails
	/// with "notAllowed" whoever starts it, and every other step runs.
	/// @param allowed Whether they do.
	void allowReview(bool allowed);

	/* Commands as tools */

	/// Sets who may run the commands as peers, and the runs that wait (vcs::Runs): the `runs` and `runGrants`
	/// variables read it, and the allowRun and denyRun steps decide through it. Without one, those variables are empty
	/// and those steps fail with "this screen runs no commands for peers".
	/// @param control The run control (outlives the runtime, or is replaced first), or nullptr.
	void setRunControl(RunControl* control);
	/// Main's commands: the actions that describe themselves; plain actions are never listed.
	/// @return `[{name, title, category, description, arguments, enabled, key?}]`.
	[[nodiscard]] json commandList() const;
	/// One of main's commands.
	/// @param name Its name.
	/// @return It, as in commandList(), or std::nullopt.
	[[nodiscard]] std::optional<json> command(std::string_view name) const;
	/// What a command can reach, from its steps: what decides whether a peer may run it.
	/// @param name Its name.
	/// @return What it reaches; for no such command, a control reach.
	[[nodiscard]] CommandReach commandReach(std::string_view name) const;
	/// Checks a run's arguments against what the command declares, and fills in their defaults.
	/// @param name The command's name.
	/// @param arguments An object, changed in place.
	/// @return Why they are refused, or std::nullopt.
	std::optional<std::string> checkCommandArguments(std::string_view name, json& arguments) const;
	/// Runs a command as its runner, whose authority every step and write is judged by; the person's yes, if
	/// one was needed, adds none. A refusal rolls it back whole.
	/// @param run What to run, its arguments checked (checkCommandArguments()).
	/// @return What happened.
	CommandOutcome runCommandAs(const CommandRun& run);
	/// Undoes a run: puts back what it changed, refused when that was changed since.
	/// @param run The run's number.
	/// @return What happened; `refusal` says why it was refused.
	CommandOutcome undoCommandRun(int run);

	Signal<const json&> onEvent;        ///< "emit" steps: `{"type": "event", "name", "data", "revision"}`.
	Signal<const std::string&> onError; ///< Errors in handlers and deferred changes (also printed on stderr).
	Signal<const std::string&, const json&> onSend; ///< "send" steps: a channel's name and the message.
	Signal<const std::string&> onConnect;           ///< "connect" steps: a channel's name.
	/// "ask" steps, after the event: a request from the screen's own person for the peers. Answer it with
	/// receiveReply(). The request is `{"type": "request", "id", "text", "from": "user", "source": "screen",
	/// "options"?}`. "cancelAsk" steps send `{"type": "cancel", "request", "from": "user", "source": "screen"}` the
	/// same way.
	Signal<const json&> onAsk;
	Signal<>
	    onUpdated; ///< The values, and the panels if there are any, were brought in line with the document and state.
	Usage usage; ///< Usage summaries (VERSION_CONTROL.md, "Usage"): off until the host switches them on, with consent.

protected:
	/// For a runtime that brings its own engine: reads nothing until use().
	/// @param versions The document's version control; must outlive the runtime.
	explicit DocumentRuntime(VersionControl& versions);
	/// Runs the document with an engine: loads its program, reads its values and observes its versions.
	/// @param engine The engine, made on composed().
	/// @throws DocumentError If the document can't run.
	void use(std::unique_ptr<Engine> engine);
	/// Ends the engine, what it scheduled and what it called. The destructor of what gave the engine calls it, while
	/// what the engine uses is still there.
	void close();
	/// The document with its features merged in, as the engine sees it.
	/// @return It.
	[[nodiscard]] VersionControl& composed() const noexcept;
	/// The engine.
	/// @return It.
	[[nodiscard]] Engine& engine() const noexcept { return *engine_; }

private:
	std::unique_ptr<ComposedVersions> composed_; ///< See composed(); before the engine, which uses it.
	std::unique_ptr<Engine> engine_;             ///< See engine().
	std::unique_ptr<RuntimeConsole> console_;    ///< See console(); after the engine, so it goes first.
};

} // namespace affresco::format
