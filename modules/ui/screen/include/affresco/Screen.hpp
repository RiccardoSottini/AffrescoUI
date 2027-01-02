#pragma once

/// @file
/// Screen: a live UI described in the AffrescoUI Screen Format, with all the modules put together.

#include "affresco/core/CallProgress.hpp"
#include "affresco/core/Channel.hpp"
#include "affresco/core/DataModel.hpp"
#include "affresco/core/Executor.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/core/Speech.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/net/Client.hpp"
#include "affresco/net/EditorServer.hpp"
#include "affresco/net/RemotePeers.hpp"
#include "affresco/net/SignIn.hpp"
#include "affresco/render/Application.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Color.hpp"
#include "affresco/render/Embedding.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/GpuSurface.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"
#include "affresco/format/App.hpp"
#include "affresco/format/Features.hpp"
#include "affresco/format/Forms.hpp"
#include "affresco/format/PackageFiles.hpp"
#include "affresco/format/Portals.hpp"
#include "affresco/format/Shapes.hpp"
#include "affresco/services/ServiceRegistry.hpp"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::audio {
class Engine;
class Source;
} // namespace affresco::audio

namespace affresco::data {
class Store;
} // namespace affresco::data

namespace affresco {

namespace format {
struct UpdateStatistics;
}

/// A malformed screen file; what() names the place, e.g. "root.children[1].anchors: unknown edge 'lefft'".
using ScreenError = DocumentError;

/// What a person's gesture on a part does (Gesture::kind).
enum class GestureKind : std::uint8_t {
	Move,   ///< Moves a part to another place among its siblings, or into another node (Gesture::into).
	Tuck,   ///< Tucks parts away into their parent's "More" drawer (the node key `tucked`); nothing is removed.
	Untuck, ///< Brings tucked parts back to their place.
	/// Styles parts (Gesture::style): makes them translucent (`backdrop`), raises them (`elevation`) or gives their
	/// drag momentum, changes their corners, padding, gap, opacity, font or text colour, or takes any of these off.
	Style,
	Remove, ///< Removes parts from the document; refused for the top part and for a part something still names.
	Place,  ///< Places a part at a spot of a parent that places its children by their offsets (Gesture::box).
	Resize  ///< Resizes a part whose size the document writes (Gesture::box).
};

/// A part's new box in its parent, in pixels, for a Place or Resize gesture.
struct GestureBox {
	double left = 0.0;          ///< Its left edge, from its parent's left.
	double top = 0.0;           ///< Its top edge, from its parent's top.
	double width = 0.0;         ///< Its width.
	double height = 0.0;        ///< Its height.
	double parentWidth = 0.0;   ///< Its parent's width: a percentage and a right anchor are of it.
	double parentHeight = 0.0;  ///< Its parent's height: a percentage and a bottom anchor are of it.
	bool changesWidth = false;  ///< Resize: whether the width changes.
	bool changesHeight = false; ///< Resize: whether the height changes.
};

/// What Sculpt may do to a part beyond moving it among its siblings (Screen::sculptReach()).
struct SculptReach {
	std::string name{};  ///< What Sculpt's messages call it: its id, else its type; empty when no node is there.
	std::string kind{};  ///< Its type ("row", "column", "panel"); empty when no node is there.
	bool holds = false;  ///< It lays out children the document writes (no repeat makes them): a move can go in.
	bool width = false;  ///< Its width is the document's to write (a length in pixels or a percentage): it resizes.
	bool height = false; ///< Its height is, so.
	bool placed = false; ///< Its parent places it by its own offsets: it goes to any spot (GestureKind::Place).
};

/// What a Style gesture changes; each value left unset stays as the parts have it.
struct GestureStyle {
	/// Their `backdrop` (`{"blur": 20}`), or null to take it off. A literal opaque `color` becomes 80% opaque with it
	/// (and opaque again without it); a colour from a theme or a binding makes the gesture a request.
	std::optional<json> backdrop{};
	std::optional<double> elevation{};     ///< Their `elevation`, 0 to 24; 0 takes it off.
	std::optional<std::string> momentum{}; ///< Their drag's spring ("gentle") for momentum, or "" to take it off.
	/// Their `radius`, `padding`, `gap`, `opacity`, `font` or `textColor`, each set to a value (a token as
	/// `"@accent"`) or taken off (null).
	std::map<std::string, json> keys{};
	bool reset = false; ///< Takes off every one of these the parts have of their own; the rest is then ignored.
};

/// A person's own gesture on the running app (Screen::sculpt()): one revision of the document, in their name.
struct Gesture {
	GestureKind kind = GestureKind::Move; ///< What it does.
	/// The parts it acts on, each where it is written (SCREEN_FORMAT.md, "Pointing at a node"): "#id", a JSON Pointer
	/// to a node, or a definition's address (`/program/<file>/<name>`). One for a move; those tucked or untucked.
	std::vector<std::string> addresses{};
	/// A move's place among the part's siblings, counted without it, or among the children of Gesture::into; others
	/// ignore it.
	std::size_t toIndex = 0;
	std::string into{};   ///< A move's new parent, "#id" or a JSON Pointer; empty for its own.
	GestureBox box{};     ///< A Place or Resize gesture's box; others ignore it.
	GestureStyle style{}; ///< A Style gesture's change; others ignore it.
};

/// How a gesture ended (SculptResult::outcome).
enum class SculptOutcome : std::uint8_t {
	Landed,  ///< It is a revision of the document (SculptResult::revision).
	Refused, ///< Nothing changed (SculptResult::reason).
	Ask      ///< The source can't take it as a plain edit: a request for the app's assistant (SculptResult::request).
};

/// What became of a gesture (Screen::sculpt()).
struct SculptResult {
	SculptOutcome outcome = SculptOutcome::Refused; ///< How it ended.
	int revision = 0;                               ///< Landed: the revision's number (Screen::revision()).
	int proposal = 0;     ///< Landed as a proposal, in the Plan mode: its id; 0 when it is on main.
	std::string reason{}; ///< Refused: why, in a sentence for the person.
	/// Ask: the gesture in a sentence ("move this card's Delete button to the start"); landed in a row's list
	/// (Screen::sculptRow()): what it wrote ("Sculpt: moved card 'Fix login' to place 1 (its list)").
	std::string request{};
	/// Ask: the parts it is about, as pick records (SCREEN_FORMAT.md, "Pointing at a node").
	json picks = json::array();
};

/// A live UI described in the AffrescoUI Screen Format (JSON, see SCREEN_FORMAT.md), built into a Window.
///
/// The composition root of the library: format::Rules (DocumentRules), vcs::Repository (VersionControl),
/// format::Runtime (panels, reconciliation, actions) and one channel::Session per peer, talking only through the
/// interfaces in affresco/core. Use the modules directly to put them together differently. The window must outlive the
/// Screen; a Screen destroyed first takes back its timers, deferred tasks and signal connections, so the window can
/// go on receiving input (its panels stay, inert).
class Screen {
public:
	using Action = std::function<void(Panel& sender)>; ///< A native action.
	/// A native function for "call" steps: gets the step's "with" as JSON text, returns what "into" stores as
	/// JSON text. Throwing std::exception runs the step's "onError" steps.
	using Call = std::function<std::string(const std::string& argumentsJson)>;
	/// A slow native function for "call" steps, run on a worker thread: like Call, and it may report progress
	/// and partial results (JSON values) and should stop soon once cancelled, both through @p call.
	using AsyncCall = std::function<std::string(const std::string& argumentsJson, CallProgress& call)>;
	using Factory = std::function<std::unique_ptr<Panel>()>; ///< Creates a custom type.
	/// Applies a custom type's own properties to one of its panels: the node's evaluated values for the names
	/// given at registration, as a JSON object in text (only those it has; colours as written, see resolveColor()).
	/// Called when they change, so a name that is missing means its default. Throwing std::exception reports the error
	/// at the node.
	using ApplyProperties = std::function<void(Panel& panel, const std::string& propertiesJson)>;
	using UnhandledAction = std::function<void(const std::string& action, Panel& sender)>; ///< Fallback handler.
	using ProposalInfo = affresco::ProposalInfo;                                           ///< An open proposal.
	using CommitInfo = affresco::CommitInfo;                                               ///< A commit.

	/// How fromFile() keeps a screen's version-control history.
	enum class History {
		OnDisk,  ///< In the data folder, so that it survives a restart (VERSION_CONTROL.md, "History on disk").
		InMemory ///< In memory only, e.g. for a one-frame screenshot, which shows the file as it is.
	};

	/// The folder fromFile() keeps screens' data in: $AFFRESCOUI_DATA_DIR if it is set, else ~/.affrescoui
	/// (%APPDATA%\\affrescoui on Windows).
	/// Give each parallel session its own (like the socket folder), so that their histories never meet.
	/// @return The folder.
	[[nodiscard]] static std::filesystem::path defaultDataDirectory();

	/// Loads a screen file, with its history and "persist" state from defaultDataDirectory()
	/// (setHistoryDirectory(), setStateFile()). The entry screen of an app is loaded as the app (appOf()).
	/// @param path The file; relative font and "include" paths are resolved from its directory.
	/// @return The screen, not yet built.
	/// @throws ScreenError If the file can't be read, is not a valid screen, or its history on disk is damaged.
	[[nodiscard]] static Screen fromFile(const std::filesystem::path& path);

	/// Loads a screen file, with its data in a folder of the caller's choice. The entry screen of an app (an
	/// app.lisp beside it names it: appOf()) is loaded as the app, with fromApp(), as the host opens it.
	/// @param path The file; relative font and "include" paths are resolved from its directory.
	/// @param dataDirectory Where "<file name>.history/" and "<file name>.state.json" are kept.
	/// @param history Whether the history is kept there or in memory only; the "persist" state is kept there either
	/// way.
	/// @return The screen, not yet built.
	/// @throws ScreenError If the file can't be read, is not a valid screen, or its history on disk is damaged.
	[[nodiscard]] static Screen fromFile(const std::filesystem::path& path, const std::filesystem::path& dataDirectory,
	                                     History history = History::OnDisk);

	/// The folder of one client of an app that has several (its "clients", RFC 0009): an app of its own, for fromApp().
	/// @param location The app's folder, or its manifest.
	/// @param name The client's name; "" for the first one that somebody wrote.
	/// @return The client's folder; @p location if the app names no clients and none was asked for.
	/// @throws ScreenError If the manifest can't be read, or it has no such client.
	[[nodiscard]] static std::filesystem::path clientOf(const std::filesystem::path& location, const std::string& name);

	/// Loads an app (SCREEN_FORMAT.md, "Apps: app.lisp"): a folder with an app.lisp, or that file. Its entry
	/// screen is read with the app's own kits and themes and its data models merged in (the screen's own entries win),
	/// each seed file given to its model, and its data kept in appDataDirectory() (moved there, the first time, from
	/// where fromFile() kept the entry screen's).
	/// @param location The app's folder, or its app.lisp.
	/// @param dataDirectory The data folder: the app's own is made in it. Empty to keep nothing on disk, as
	/// fromString() does (a check).
	/// @param history Whether the history is kept there or in memory only.
	/// @return The screen, not yet built; app() is its manifest.
	/// @throws ScreenError If the manifest or a file it names can't be read or isn't valid, a file it names is
	/// outside its folder, or the entry screen can't be loaded.
	[[nodiscard]] static Screen fromApp(const std::filesystem::path& location,
	                                    const std::filesystem::path& dataDirectory, History history = History::OnDisk);

	/// The app a screen file is the entry of: the app.lisp in its folder, if that names it as its entry.
	/// @param screenFile The screen file.
	/// @return The app.lisp, or an empty path if there is none or it names another entry.
	/// @throws ScreenError If the app.lisp beside it can't be read or isn't valid.
	[[nodiscard]] static std::filesystem::path appOf(const std::filesystem::path& screenFile);

	/// The folder an app keeps the person's data in: its history, "persist" state, records and usage.
	/// @param dataDirectory The data folder.
	/// @param id The app's id (format::AppManifest::id).
	/// @return `<dataDirectory>/apps/<id>`.
	[[nodiscard]] static std::filesystem::path appDataDirectory(const std::filesystem::path& dataDirectory,
	                                                            std::string_view id);

	/// The folder the app at a place keeps the person's data in, and its host the person's decisions: an id is
	/// the app's own choice, so it is bound to the first place that opens it (recorded in the folder's "location"),
	/// and an app elsewhere with the same id gets a folder of its own, never the other's data or permissions.
	/// @param dataDirectory The data folder.
	/// @param id The app's id (format::AppManifest::id).
	/// @param location The app's folder (or a bare screen file a host names by id).
	/// @return `<dataDirectory>/apps/<id>` if it is this place's, else `<dataDirectory>/apps/<id>~<hash of the place>`.
	/// @throws ScreenError If neither can be this place's.
	[[nodiscard]] static std::filesystem::path appDataDirectory(const std::filesystem::path& dataDirectory,
	                                                            std::string_view id,
	                                                            const std::filesystem::path& location);

	/// Sets aside the person's data kept for a place, so that a new app or screen there starts empty: for an
	/// app deleted, or a folder about to hold a new one (a name used again would otherwise reopen the old app's state,
	/// records and chat). Nothing is erased: each is renamed `<name>.replaced-<UTC time>`, as a history replaced is
	/// (VERSION_CONTROL.md), and never read again. What is set aside is what a record names as the place's or as a
	/// file's inside it: an app's folder in `apps/` (appDataDirectory(), its `location` going with it), and a bare
	/// screen's files (fromFile(): `<name>.history`, `.state.json`, `.data.sqlite`, `.usage.json`, ... and the
	/// `<name>.location` record last), plain and `~<hash>` names alike. Data recorded as another place's stays as it
	/// is.
	/// @param dataDirectory The data folder.
	/// @param location The app's folder, or a screen file; it may be gone already.
	/// @return Where each one set aside is now.
	/// @throws ScreenError If @p location is the root of a file system, or one couldn't be moved (once every other one
	/// has been tried); a bare screen's record then stays, as the data it names is still there.
	static std::vector<std::filesystem::path> setDataAside(const std::filesystem::path& dataDirectory,
	                                                       const std::filesystem::path& location);

	/// The manifest of the app the screen was loaded from (fromApp()).
	/// @return It, or nullptr for a screen loaded otherwise.
	[[nodiscard]] const format::AppManifest* app() const noexcept;

	/// Loads a screen from a built document's JSON text, as a program builds it and `affrescoui run --print` prints
	/// it: what a server sends, a binding holds or a test makes. Apps are written in Lisp: fromFile() and fromApp().
	/// @param content The document.
	/// @param baseDirectory Where relative paths (fonts, "include") are resolved from.
	/// @return The screen, not yet built.
	/// @throws ScreenError If it is not a valid screen.
	[[nodiscard]] static Screen fromString(std::string_view content, std::filesystem::path baseDirectory = {});

	/// Takes over another screen, which can then only be destroyed or assigned to.
	Screen(Screen&&) noexcept;
	/// Takes over another screen, which can then only be destroyed or assigned to.
	/// @return This screen.
	Screen& operator=(Screen&&) noexcept;
	/// A screen has one window and one history: it can't be copied.
	Screen(const Screen&) = delete;
	/// A screen has one window and one history: it can't be copied.
	/// @return Never.
	Screen& operator=(const Screen&) = delete;
	/// Stops listening, closes the peers and channels, and takes back the window's timers and signals.
	~Screen();

	/* Before building */

	/// Registers a custom "type" usable in the file. It has the properties of the built-in type its panel
	/// derives from (e.g. a TextEditor subclass has those of "editor"), plus its own.
	/// @param name The type name.
	/// @param factory Creates its panel.
	/// @param properties Its own property names.
	/// @param apply Applies them; may be empty if there are none.
	void registerType(std::string name, Factory factory, std::vector<std::string> properties = {},
	                  ApplyProperties apply = {});

	/// Registers a GPU surface that "surface" nodes may name (GpuSurface.hpp): the file only names it and gives
	/// it "params"; it never supplies shader source.
	/// @param name Its name.
	/// @param factory Makes one for each panel that shows it.
	/// @param options Its framebuffer's options (a depth and stencil buffer).
	void registerSurface(std::string name, SurfaceFactory factory, SurfaceOptions options = {});

	/// Makes unknown types plain panels instead of an error.
	/// @param enabled true to allow them.
	void setPlaceholderTypes(bool enabled);
	/// Makes a `call` of a native nobody registered do nothing instead of an error: for a check of a screen
	/// without the host that registers its natives (a host's own window). Off by default.
	/// @param enabled true to allow them.
	void setPlaceholderCalls(bool enabled);
	/// Lets the screen show the open and save dialogs (`saveFile`, `openFile`, `export`, an image's open and
	/// save), or not: a step refused runs its "onError" with the code "notAllowed". On by default; a host that asks
	/// the person (the stock host's "files" capability) turns it off until they allow it.
	/// @param allowed Whether it may.
	void allowFileDialogs(bool allowed);
	/// Lets the screen open the windows of its "windows" section, or not: an `openWindow` refused opens nothing
	/// and says so. On by default; a host that asks the person (the stock host's "windows" capability) turns it off
	/// until they allow it.
	/// @param allowed Whether it may.
	void allowOtherWindows(bool allowed);
	/// Sets what opens a web address once the person said yes to an openUrl step; by default this computer's browser. A
	/// host that shows the app elsewhere, to someone else, sets its own: nothing should open here for them.
	/// @param open Opens the address, and tells whether it could; empty: this host opens none, and the step fails.
	void setWebOpener(std::function<bool(const std::string& url)> open);
	/// Sets whether the person in front of the screen may decide on the app's versions and runs by its own steps
	/// (`accept`, `undo`, `allowRun`...): they may, unless a host shows the app to visitors, who only use it. Off,
	/// those steps fail with "notAllowed" (format::Runtime::allowReview()); what the host itself calls still works.
	/// @param allowed Whether they may.
	void allowReview(bool allowed);
	/// Sets the computer's locale (format::systemLocale()), for screens whose "strings" name no "locale".
	/// @param tag "fr-CA"; "" for the screen's default.
	void setLocale(std::string tag);
	/// Starts the app in the language of who opens it, for a host that shows it to others (a page, a phone):
	/// setLocale(), and when "strings" binds its "locale" to one place of the state or one setting ("{{state.locale}}")
	/// that nobody has chosen yet, that place starts as this language, or the nearest one the app has ("fr" for
	/// "fr-CA"). It is never kept as a choice: the language of the next opening counts again, until the person chooses
	/// one in the app, which then always wins. A place kept inside a larger one is left alone. Call it once, after the
	/// state is loaded and before the screen is built.
	/// @param tag The language, which may come from anyone: ignored unless it is a tag.
	void preferLocale(std::string_view tag);

	/* Building */

	/// Creates a window from the "window" section, then builds the screen into it.
	/// @param app The application that owns the window.
	/// @return The window.
	/// @throws ScreenError If the screen can't be built.
	Window& createWindow(Application& app);
	/// Creates a second window from the "window" section, sharing another window's OpenGL context and default font
	/// (Application::createWindow()), then builds the screen into it: one screen per window, for example a presenter's
	/// audience view next to the screen that drives it (SCREEN_FORMAT.md, "Second windows").
	/// @param app The application that owns both windows.
	/// @param sharing The window whose context and font it shares.
	/// @return The window.
	/// @throws ScreenError If the screen can't be built.
	Window& createWindow(Application& app, const Window& sharing);

	/// Builds the screen into an embedding's window, inside the host's OpenGL context: its slow calls,
	/// services and channels post their results to the embedding, which runs them on the host's thread.
	/// @param embedding The embedding (outlives the Screen).
	/// @throws ScreenError If the screen can't be built.
	void embed(Embedding& embedding);

	/// Loads the fonts, then builds "root" into a window's root panel.
	/// @param window The window.
	/// @throws ScreenError If the screen can't be built.
	void build(Window& window);

	/// Builds a copy of a template as a new child ("repeat" in the file is usually simpler).
	/// @param name The template.
	/// @param parent Where to add it.
	/// @return The new panel.
	/// @throws ScreenError If there is no such template.
	Panel& instantiate(std::string_view name, Panel& parent);

	/* Behaviour */

	/// Registers a native action, used for "onClick": "name" or a {"call": "name"} step when the file has none.
	/// @param name The action.
	/// @param action The handler.
	void onAction(std::string name, Action action);

	/// Registers a native function for `{"call": name, "with": {...}, "into": "state.x"}` steps.
	/// @param name The function's name.
	/// @param call The function.
	void onCall(std::string name, Call call);

	/// Whether the person's own press is being delivered to one of the screen's windows: a key, a click or a menu
	/// choice from outside, never a key a step presses, a timer, an agent's reply or a peer's message. A native
	/// function that only the person may start asks this, on the main thread.
	/// @return true while one is.
	[[nodiscard]] bool personPressing() const;

	/// Registers a slow native function for "call" steps: it runs on a worker thread, so no frame waits for it,
	/// with the step's "loading", "progress", "timeout" and "then", and `{"cancel": name}` to stop it (see
	/// format::Runtime::onAsyncCall()). Destroying the Screen waits for the functions running.
	/// @param name The function's name.
	/// @param call The function; called on a worker thread, so it must not touch panels or the Screen.
	void onAsyncCall(std::string name, AsyncCall call);

	/// Sets where the results of slow calls and services are posted, for a window the Screen didn't create
	/// (createWindow() uses the Application).
	/// @param executor The executor (outlives the Screen), or nullptr to run calls at once and start no service.
	void setExecutor(Executor* executor) noexcept;

	/// The services the file's "services" section may use (RFC 0002): the host grants folders
	/// (`services().addRoot("workspace", path)`) and programs (`allowProcess`), and may add providers; a declaration
	/// outside the grants is refused. Services start at their first use, once there is an executor.
	/// @return The registry, owned by the Screen.
	[[nodiscard]] services::ServiceRegistry& services() noexcept;

	/// The catalogues and publishers the `features` service installs from (RFC 0004): nothing is trusted
	/// until the host says so (`features().trustPublisher("ed25519:...")`, then `addCatalog(index)`).
	/// @return Them, owned by the Screen.
	[[nodiscard]] format::Features& features() noexcept;

	/// The network the file's "connections" section uses (RFC 0003), made at the first call: until then, and
	/// for every origin the host doesn't allow (`network().allow("https://api.example.com")`), each connection is
	/// refused. Its handlers run through the executor (setExecutor() or startChannels()); with none, its results are
	/// dropped.
	/// @return The network, owned by the Screen.
	[[nodiscard]] net::Client& network();

	/// Uses another address for the server the screen is a client of (RFC 0009), in place of the one its connection
	/// writes: a copy on this machine, say. The network must allow it. Call it before the window is made.
	/// @param address "http://127.0.0.1:7420"; "" for the document's own.
	void setServerAddress(std::string address);

	/// Sets how the connections' "auth" signs in (net::SignInOptions): where refresh tokens are kept and how
	/// the browser opens. Without a call, network() signs in with tokens kept in memory, for this run only; an
	/// application passes `net::systemSecretStore("<its name>")` to stay signed in. Signing in again starts over.
	/// @param options The options.
	void setSignInOptions(net::SignInOptions options);

	/// Registers a data model the screen shows by repeating over its name: rows the application owns, read one at a
	/// time; a change of a row updates only what reads it. The screen writes `"repeat": {"in": "models.<name>"}`;
	/// agents see its count, shape and a sample in the catalog, never every row.
	/// @param name Its name: letters, digits and "_", not starting with a digit.
	/// @param model The model (e.g. a ListModel), or nullptr to remove it.
	/// @throws std::invalid_argument If the name isn't one.
	void setModel(std::string name, std::shared_ptr<DataModel> model);

	/// Sets what happens with actions nobody handles (default: a message on stderr).
	/// @param fallback The handler.
	void onUnhandledAction(UnhandledAction fallback);

	/// What the format offers (node types, properties, events, steps, operators, registered types and natives),
	/// as agents get it over the live protocol ("getCatalog").
	/// @return JSON text.
	[[nodiscard]] std::string catalogJson() const;

	/// The JSON Schema of the format, with the types registered here (registerType()) among the built-in ones.
	/// @return The schema.
	[[nodiscard]] json schema() const;

	/// Writes SCREEN_FORMAT.md's generated tables (between "<!-- generated: name -->" and
	/// "<!-- end generated -->") from what this screen has registered.
	/// @param markdown The document.
	/// @return The document with its tables generated.
	/// @throws std::invalid_argument If a marker has no end, or names a table that doesn't exist.
	[[nodiscard]] std::string referenceTables(std::string_view markdown) const;

	/* Capabilities the file declares: "channels" (programs to talk to) and "persist" (state kept on disk) */

	/// Where programs on this machine meet by default, and where relative "channels" socket paths are found:
	/// $AFFRESCOUI_SOCKET_DIR if it is set, else a folder of this user's: %LOCALAPPDATA%\\affrescoui\\sockets on
	/// Windows, `/tmp/affrescoui-<uid>` elsewhere. `affrescoui mcp` follows the same rule.
	/// @return The directory; it may not exist yet.
	[[nodiscard]] static std::filesystem::path defaultSocketDirectory();

	/// Sets where relative "channels" socket paths are found (default: defaultSocketDirectory()).
	/// @param directory The directory.
	void setSocketDirectory(std::filesystem::path directory);

	/// Lets the file's "channels" connect, or not: a channel refused doesn't connect, and runs "C:closed" with
	/// why. On by default; a host that asks the person (the stock host's "channels" capability) turns it off until
	/// they allow it. Call it before startChannels().
	/// @param allowed Whether they may.
	void allowChannels(bool allowed);

	/// Keeps the file's "channels" sockets inside the socket directory (setSocketDirectory()), or not: a
	/// confined socket path is relative, with no "..", "\\" or ":", and still inside the directory once links are
	/// followed; any other is refused, as allowChannels() refuses. Off by default (a library screen is its embedder's
	/// own); the stock host confines every screen it opens to its own socket folder, so that a screen reaches its own
	/// host only, never another app's. Peer addresses (`wss://`) and connectChannel() aren't affected. Call it before
	/// startChannels().
	/// @param confined Whether they are.
	void confineChannels(bool confined);

	/// Connects a declared channel somewhere else for this run, closing its connection first: a socket (as in
	/// "channels"), or a remote peer's `wss://` address (`ws://` on the loopback) with the token its server's verifier
	/// accepts. The token stays in memory, sent once as the connection's credentials: never in the document, the state
	/// or a log. In a browser this is how a page's program reaches a remote peer (web/README.md).
	/// @param name The channel's name in "channels" (after startChannels()).
	/// @param address The socket or the peer address.
	/// @param token The token for a peer address ("" for a socket).
	/// @return false if the screen declares no such channel.
	bool connectChannel(const std::string& name, std::string address, std::string token = {});

	/// Connects the file's "channels" (createWindow() does it; call it after build()). Each message of type T
	/// on channel C runs the action "C:T" if the file has one; "C:open" and "C:closed" run on connect and disconnect.
	/// @param executor Delivers messages on the main thread (the Application).
	void startChannels(Executor& executor);

	/// Keeps the screen's version-control history in a folder, and loads it from there if it has one, so that
	/// main, the open proposals, the grants and the mode survive a restart (VERSION_CONTROL.md, "History on disk").
	/// fromFile() does it with `<data folder>/<screen file name>.history` (defaultDataDirectory()); a screen from
	/// fromString() stays in memory.
	/// Call it before build() and before any change. If another program writes that history, this one only reads it
	/// (a warning says so); if the screen file changed since it was written, it is moved aside and a new one starts.
	/// @param directory The folder; created if needed.
	/// @throws ScreenError If the history there is damaged (what() names the file) or its last revision can't be
	/// shown: then nothing is loaded.
	void setHistoryDirectory(const std::filesystem::path& directory);

	/// Sets the file the "persist" paths are kept in, and loads them from it if it exists (default:
	/// `<data folder>/<screen file name>.state.json`, see defaultDataDirectory()).
	/// @param file The file.
	void setStateFile(std::filesystem::path file);

	/* Records (SCREEN_FORMAT.md, "Data: models and records") */
	/// Keeps the screen's records in a SQLite database file (WAL mode), which then follows the document's
	/// "models" (default: `<data folder>/<screen file name>.data.sqlite`; a screen from fromString() keeps them in
	/// memory). A model's "importFrom" brings the records an earlier version of the app kept in the state file, once,
	/// after copying that file to `<state file>.before-data.json`. Call it after setStateFile().
	/// @param file The database file; its folder is created if needed.
	/// @throws ScreenError If it can't be opened, or its records don't fit the models.
	void setDataFile(const std::filesystem::path& file);
	/// The store the screen's records live in: queries, writes, the journal, the archive.
	/// @return It, owned by the Screen.
	[[nodiscard]] data::Store& data() noexcept;
	/// What the screen's expressions read as `data` (each collection's records, each query's results).
	/// @return It, as JSON text.
	[[nodiscard]] std::string dataJson();
	/// Sets who the write steps write as: "app" (the person using the app) by default. Around steps the host
	/// runs for an agent (its reviewed proposal), the agent's name: the journal names it, and the screen's data rules
	/// (`/data/<collection>`) decide what it may write.
	/// @param author The author ("" for "app").
	void setDataAuthor(std::string author);
	/// Lets importCsv steps read CSV files in a folder besides the screen's own.
	/// @param directory The folder.
	void allowDataDirectory(const std::filesystem::path& directory);

	/* Usage summaries (VERSION_CONTROL.md, "Usage"): off by default; only node ids, action names, counts and times */
	/// Sets the file the usage summaries and the person's consent are kept in, and loads it (default:
	/// `<data folder>/<screen file name>.usage.json`, beside the "persist" state).
	/// @param file The file.
	void setUsageFile(std::filesystem::path file);
	/// The host's setting: usage summaries count only while it is on and the person consented.
	/// @param on Whether the setting is on.
	void setUsageEnabled(bool on);
	/// Whether the person consented to usage summaries on this device, once.
	/// @return true if so.
	[[nodiscard]] bool usageConsented() const;
	/// Records the person's consent (the host asks once, then never again).
	void giveUsageConsent();
	/// The usage summaries, as JSON text: actions run and failed per node and action, screens visited, and the
	/// controls never touched.
	/// @return The summary.
	[[nodiscard]] std::string usageJson();
	/// Forgets the usage counts (the consent stays).
	void clearUsage();

	/// Runs an action as if a panel triggered it, for the application's own code: what it starts counts as the
	/// person's, as their press does (filling the display is one of them).
	/// @param name The action (from the file, else native).
	/// @param sender The panel it comes from.
	/// @param eventJson Available to the action as "event".
	void runAction(std::string_view name, Panel& sender, std::string_view eventJson = "{}");

	/* Live document: revisions (see VERSION_CONTROL.md) */

	/// Applies, proposes or rejects a revision, following the file's "permissions". On error nothing changes.
	/// @param revisionJson `{"author", "message", "parent"?, "proposal"?, "patch": [JSON Patch ops], "assets"?: [...],
	/// "run"?: [steps]}`: assets and run steps make it a proposal only the person accepts (VERSION_CONTROL.md,
	/// "Assets").
	/// @return What happened.
	RevisionResult submitRevision(std::string_view revisionJson);

	/// Applies a revision from the application itself: not reviewed, but deny rules still apply.
	/// @param revisionJson The revision.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was applied.
	bool applyRevision(std::string_view revisionJson, std::string* error = nullptr);

	/* Review before apply */

	/// The open proposals.
	[[nodiscard]] std::vector<ProposalInfo> proposals() const;

	/// A change as a reviewer reads it, file by file (VERSION_CONTROL.md, "The changes, file by file").
	/// @param request `proposal` (what accepting it would change), or `to` and optionally `from` (default: `to`'s
	/// parent; `to` defaults to HEAD); `notation` ("json" or "lisp", default the screen file's); `file`, a file to give
	/// the texts of.
	/// @return Who and what (`author`, `message`, `head`, ...), `files` (`[{"file", "added", "removed", "before"?,
	/// "after"?}]`, or `"tooLarge": true`), `assets`, `run`, `impact`, `behaviour` and `person`.
	/// @throws DocumentError If there is no such proposal or commit, or a proposal no longer applies.
	[[nodiscard]] json fileChanges(const json& request) const;
	/// Where a node is written, as an agent asks for it with "getSource" (SCREEN_FORMAT.md, "Pointing at a
	/// node").
	/// @param at "#id", a JSON Pointer to a node, or a definition's address (`/program/<file>/<name>`).
	/// @return `{"address", "node"?, "pointer"?, "notation", "text", "cut"?, ...}`: for a program the definition that
	/// built the node, for a JSON document the node itself; the text at most 16 KiB.
	/// @throws DocumentError Naming @p at, if nothing is there.
	[[nodiscard]] json source(const std::string& at) const;
	/// The elements the person pointed at ("pick") and has neither sent nor removed, oldest first.
	/// @return `[record]`; a record says where something is written, never what the app's data is.
	[[nodiscard]] json picks() const;

	/* Commands as tools: peers list and run main's commands, under their own names and the rules of
	   `permissions.run` (SCREEN_FORMAT.md, "Commands and keybindings") */

	/// Lets the peers list and run the commands, or not (by default they may, as the rules say): while not,
	/// every command message is answered "this host runs no commands" and `review` carries no runs.
	/// @param allow true to let them.
	void allowCommandRuns(bool allow);
	/// The person allows a run that waits, as the allowRun step does.
	/// @param run The run's number.
	/// @param always Also let that channel run that command without asking.
	/// @param error Set to why it was refused.
	/// @return false if it was refused.
	bool allowRun(int run, bool always, std::string& error);
	/// The person refuses a run that waits, as the denyRun step does.
	/// @param run The run's number.
	/// @return false if no such run waits.
	bool denyRun(int run);
	/// Main's commands, the runs and the run grants, as the person sees them.
	/// @return `{"commands", "runs", "runGrants"}`.
	[[nodiscard]] json commandsJson() const;

	/// Merges a proposal, approved by "user" (VersionControl::accept takes more).
	/// @param id The proposal.
	/// @param head Its head commit as the user reviewed it (ProposalInfo::head, or 7+ characters of it); refused if
	/// the proposal moved since.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was merged.
	bool acceptProposal(int id, std::string_view head, std::string* error = nullptr);

	/// Rejects a proposal.
	/// @param id The proposal.
	/// @param reason Told to its author.
	/// @return false if there is no such proposal.
	bool rejectProposal(int id, std::string_view reason = {});

	/// Shows a proposal live, without committing it.
	/// @param id The proposal.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it is shown.
	bool previewProposal(int id, std::string* error = nullptr);

	/// Goes back to the committed screen after previewProposal().
	void endPreview();
	/// The proposal being previewed, if any.
	[[nodiscard]] std::optional<int> previewedProposal() const noexcept;
	/// Shows a past commit of main live, with today's state (VersionControl::previewCommit()): the person's view
	/// of the history. Nothing is committed, run, written or sent to peers, and changes to the live state made while
	/// it is shown are dropped. endCommitPreview(), endPreview(), any landing and a proposal's preview end it.
	/// @param revision A commit on main: an id or a unique prefix of one, "HEAD", "main" or "HEAD~n".
	/// @return false if there is no such commit on main or it can't be shown.
	bool previewCommit(std::string_view revision);
	/// The commit of main shown by previewCommit(), if any.
	/// @return Its id.
	[[nodiscard]] std::optional<std::string> previewedCommit() const;
	/// Goes back to main's head after previewCommit(). Does nothing when no commit is shown, so a proposal's
	/// preview stays.
	void endCommitPreview();
	/// Sets how a proposal's evidence ("getEvidence", VERSION_CONTROL.md) plays the screen's scenarios: given
	/// the proposal's document as JSON text, returns `[{"name", "passed", "message"}]` as JSON text. Without one, the
	/// evidence has no scenarios. affrescoui_launcher plays the screen's `.scenarios.json` (modules/ui/automation).
	/// @param check The check, or an empty function.
	void setScenarioCheck(std::function<std::string(const std::string& documentJson)> check);
	/// Turns the inspector on or off: an overlay showing the node, bounds, bindings as written and last commit
	/// of the panel under the pointer, the frame and update statistics, and the latest events. Off by default; a
	/// reviewer can also turn it on with an "inspect" message (VERSION_CONTROL.md). It never shows a value from the
	/// state, and pictures drawn for peers leave it out.
	/// @param on true to show it.
	/// @param statistics false to leave out times and counts, so that a picture of it is always the same.
	/// @param error Receives why it can't, if not null.
	/// @return false if it can't (no window yet).
	bool setInspector(bool on, bool statistics = true, std::string* error = nullptr);
	/// The inspector's latest events, oldest first (none while it has been off).
	[[nodiscard]] std::vector<std::string> inspectorTrace() const;
	/// What the last update of its panels cost, and how many have run (format::Runtime::lastUpdate()), for an
	/// inspector or a test that an idle app runs none. Valid while the Screen lives.
	/// @return The statistics.
	[[nodiscard]] const format::UpdateStatistics& lastUpdate() const noexcept;

	/* History */

	/// main's commits, oldest first.
	[[nodiscard]] std::vector<CommitInfo> log() const;

	/// Brings the screen back to an earlier revision, as a new revision (the history keeps growing).
	/// @param revision The revision to go back to.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was restored.
	bool restore(int revision, std::string* error = nullptr);

	/// Same as restore(), following an author's permissions.
	/// @param revision The revision to go back to.
	/// @param author The author.
	/// @return What happened.
	RevisionResult submitRestore(int revision, std::string_view author);

	/// Undoes one revision and keeps the ones after it, as a new revision (like `git revert`).
	/// @param revision The revision to undo.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was reverted.
	bool revert(int revision, std::string* error = nullptr);

	/// What undoing one revision would do, worked out without changing anything (VersionControl::undoPlan(),
	/// as the person, author "user"): the later changes it keeps, those that conflict, and what is left to choose.
	/// @param revision The revision to undo.
	/// @param optionsJson The choices made so far, as JSON text: `{"drop", "keep", "then", "head"}` (SCREEN_FORMAT.md,
	/// "Live protocol"); empty for none.
	/// @return The plan as JSON text. An unknown revision or malformed choices give a plan whose outcome is "blocked"
	/// and whose "blocked" is the error.
	[[nodiscard]] std::string undoPlan(int revision, std::string_view optionsJson = {}) const;

	/// Undoes one revision with the choices made on its plan, keeping the later changes they keep, as one new
	/// revision (VersionControl::undoRevision(), author "user"). Without choices, as revert(int, std::string*).
	/// @param revision The revision to undo.
	/// @param optionsJson The choices, as JSON text (see undoPlan()); empty for none.
	/// @param error Receives the error, if any (may be nullptr): malformed choices too.
	/// @return true if it was undone.
	bool revert(int revision, std::string_view optionsJson, std::string* error);

	/// Reverts the latest revision.
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was reverted.
	bool undo(std::string* error = nullptr);

	/// The current revision; 0 is the file as loaded.
	[[nodiscard]] int revision() const noexcept;

	/// Exports a change set ("plugin"), portable to other copies of the same screen.
	/// @param fromRevision Revisions after this one are included.
	/// @param name The change set's name.
	/// @return The change set, as JSON text.
	[[nodiscard]] std::string exportChanges(int fromRevision = 0, std::string_view name = {}) const;
	/// A version of the app as one package (VERSION_CONTROL.md, "Sharing a version: packages"): main's
	/// document and the base its first commit holds, the state keys and assets the commits added, and for kind App the
	/// app's files its manifest reaches. Nothing about the person goes in it: not the records, the saved or live state,
	/// the history's commits, settings or paths. Check it with format::scrubProblems() before it is written.
	/// @param options What the person says of it; `engine` is the AffrescoUI release writing it.
	/// @return The package, as format::parsePackage() reads it.
	/// @throws DocumentError If the screen wasn't loaded from an app (fromApp()), a file of the app is outside its
	/// folder, or the package isn't valid.
	[[nodiscard]] format::Package exportPackage(const format::PackageOptions& options) const;
	/// What installing a package on this screen would do (VERSION_CONTROL.md, "Installing a package"):
	/// format::packageSummary(), with this screen as the person's copy, and what doesn't merge with it.
	/// @param packageJson The package's file.
	/// @param trustedPublishers The publishers the person trusts (format::readTrustedPublishers()).
	/// @return The summary; its "problems" are empty if it can be installed.
	/// @throws DocumentError If it isn't a package, naming the place.
	[[nodiscard]] json inspectPackage(std::string_view packageJson, const json& trustedPublishers) const;
	/// Whether a package of kind App's own files are the base it describes: opened, their document must have
	/// its base.tree, or what is installed isn't what inspecting it showed.
	/// @param packageJson The package's file.
	/// @param placed The folder they were written into (installAppFiles), opened there beside the shared folder the
	/// app will include; if empty, they are written in a scratch folder, and files that don't open there (an include
	/// of the shared folder) are checked only where they are installed.
	/// @return "" if they are (or it is a package of changes), else why not.
	/// @throws DocumentError If it isn't a package, naming the place.
	[[nodiscard]] static std::string appFilesProblem(std::string_view packageJson,
	                                                 const std::filesystem::path& placed = {});
	/// Installs a package as a proposal that only the person can accept (VERSION_CONTROL.md, "Installing a
	/// package"): its changes since its base, merged into this screen's document as "plugin:<name>", with its assets
	/// and the state keys this screen lacks. What doesn't merge is left out, for the person to choose. Never applied.
	/// @param packageJson The package's file.
	/// @param error Receives why it was refused, if it was (may be nullptr).
	/// @return Proposed; or Rejected, with why: it isn't a package, it can't be installed (format::installProblems()),
	/// it is already installed (the same file, accepted or not), or what proposing it refused.
	RevisionResult proposePackage(std::string_view packageJson, std::string* error = nullptr);

	/// Applies a change set, all or nothing.
	/// @param changesJson A change set from exportChanges().
	/// @param error Receives the error, if any (may be nullptr).
	/// @return true if it was applied.
	bool importChanges(std::string_view changesJson, std::string* error = nullptr);
	/// Tells whether a change set was already applied to this screen's history (importChanges() keeps them,
	/// on disk too for a screen from fromFile()), so that a host can apply a plugin once.
	/// @param changesJson A change set from exportChanges().
	/// @return true if it was; false for one that wasn't, or isn't valid JSON.
	[[nodiscard]] bool hasImported(std::string_view changesJson) const;
	/// Installs a change set that may carry its request, base and proof (VERSION_CONTROL.md, "Self-repairing
	/// change sets"): applied if its patch applies and its proof passes, otherwise left off, marked "needsRepair", and
	/// a repair asked of the peers (a "request" of kind "repair"), which only a reviewer lands.
	/// @param changesJson A change set from exportChanges() (with its signature, if any, already checked).
	/// @param error Receives the error, if it is malformed (may be nullptr).
	/// @return "applied", "needsRepair", "repairing", "repaired" or "gaveUp"; empty on an error.
	std::string installChanges(std::string_view changesJson, std::string* error = nullptr);
	/// Sets how installChanges() checks a change set's proof: given the document it makes (with its state) and
	/// the proof, as JSON text, returns why it fails, or "". affrescoui_launcher plays the proof's scenarios.
	/// @param check The check, or an empty function (then a change set with a proof needs repair).
	void setProofCheck(std::function<std::string(const std::string& documentJson, const std::string& proofJson)> check);
	/// Where the installed change sets stand.
	/// @return `{"type": "repairs", "changeSets": [{name, status, reason, attempts, proposal, request,
	/// repairedFrom}]}`.
	[[nodiscard]] std::string repairs() const;

	/// The current document, as JSON text.
	[[nodiscard]] std::string documentJson() const;
	/// The live state, as JSON text.
	[[nodiscard]] std::string stateJson() const;

	/// Listens to "emit" events.
	/// @param listener Receives each event, as JSON text.
	/// @return The connection.
	Connection onEvent(std::function<void(const std::string& eventJson)> listener);
	/// Listens to the errors of handlers and deferred changes: a step that failed, which stops its action (they
	/// are also logged).
	/// @param listener Receives each error's message.
	/// @return The connection.
	Connection onError(std::function<void(const std::string& message)> listener);

	/* Lenses: another way to show one of the screen's collections (format::Collection), chosen by the person. A
	   choice is the person's: it lives beside the document, never in it */

	/// The screen's collections as they are now, with their shapes (format::Runtime::collections()): what lenses
	/// can show. Computed when asked, never by an update.
	/// @return Them, in document order; empty before the screen is built.
	[[nodiscard]] std::vector<format::Collection> collections() const;
	/// Shows a collection through a lens, or as written again: the document, its history and what peers read stay as
	/// written, and the items fly from where the app drew them to where the lens does.
	/// @param address The collection's address (format::Collection::address).
	/// @param lens The lens: a component named `lens.*` that fits the collection's shape; empty for the screen as
	/// written.
	/// @param mapping Role to field, where the shape's own roles are wrong (format::Shape::roles); empty for none.
	/// @return Whether it was chosen; false for an unknown collection, a lens that isn't one or doesn't fit, a
	/// malformed mapping, and clearing a collection shown as written.
	bool setLens(std::string_view address, std::string_view lens, const json& mapping = json::object());
	/// The lenses chosen, one per collection shown through one.
	/// @return Them; empty while every collection is shown as written.
	[[nodiscard]] std::vector<format::LensChoice> lenses() const;
	/// The lenses chosen, as JSON text the host keeps beside the document (its `lenses.json`), for restoreLenses().
	/// @return The text.
	[[nodiscard]] std::string lensesJson() const;
	/// Chooses the lenses lensesJson() gave, each as setLens() does. The text is untrusted: at most 64 entries and
	/// 64 KiB are read, and what setLens() refuses (a collection or a lens that no longer is) is left out.
	/// @param text The JSON text.
	/// @return How many were chosen.
	std::size_t restoreLenses(std::string_view text);
	/// Listens to the lenses changing (setLens(), restoreLenses(), or a revision that removes a lensed collection).
	/// @param listener Called after each change.
	/// @return The connection.
	Connection onLensesChanged(std::function<void()> listener);
	/// Whether the screen used the key its window is delivering (format::Runtime::keyUsed()): a binding, an "onKey"
	/// handler, moving the focus, or typing into the focused panel. A host's own key gives way to it.
	/// @return true if it did.
	[[nodiscard]] bool keyUsed() const;
	/// The collection a panel is inside that a lens can show, as the person sees it (format::Runtime::collectionAt()):
	/// where a host offers lenses.
	/// @param panel A panel of the screen's window.
	/// @return It, or std::nullopt if the panel is in none.
	[[nodiscard]] std::optional<format::Collection> collectionAt(const Panel& panel) const;
	/// The part a panel is or is inside (format::Runtime::partOf()): what a host's sculpting moves and tucks.
	/// @param panel A panel of the screen's window, or nullptr.
	/// @return It, an ancestor, or nullptr if none.
	[[nodiscard]] Panel* partOf(Panel* panel) const;
	/// The record of a part, as a pick makes one (format::Runtime::describePart()): the address a gesture names.
	/// @param panel A part partOf() gave.
	/// @return The record, or null if no node built it.
	[[nodiscard]] json describePart(const Panel& panel) const;

	/* Forms: other roots of the same screen ("forms"), each a view of the same state (format::Runtime, "Forms") */

	/// The document's forms, in the order written; the root ("full") isn't one of them.
	/// @return Them; empty without "forms".
	[[nodiscard]] std::vector<format::FormInfo> forms() const;
	/// The form shown: the pinned one, else the first whose "when" holds, else the root.
	/// @return Its name; "full" for the root.
	[[nodiscard]] std::string form() const;
	/// The form pinned (setForm(), or the app's own "form" step).
	/// @return Its name ("full" for the root); empty when the forms' "when" chooses.
	[[nodiscard]] std::string pinnedForm() const;
	/// Pins a form, or lets the forms' "when" choose again; the switch happens at the next update, with Morph.
	/// @param name A form of the document, "full" for the root, or "auto" to unpin.
	/// @return false for a name the document has no form of (nothing changes).
	bool setForm(std::string_view name);
	/// Listens to another form being shown (the window's size, a pin, a revision).
	/// @param listener Called once the form is shown.
	/// @return The connection.
	Connection onFormChanged(std::function<void()> listener);

	/* Portals: a part of the screen built live in another window, the person's view only (format::Runtime,
	   "Portals") */

	/// Opens a portal: the part @p spec names, built live in @p window. Not built yet: it opens none.
	/// @param spec The part.
	/// @param window The window it is shown in, the caller's, outliving the portal (closePortal()).
	/// @return Its id; std::nullopt when it can't be opened, with the reason in portalError().
	[[nodiscard]] std::optional<format::PortalId> openPortal(const format::PortalSpec& spec, Window& window);
	/// Why the latest openPortal() opened nothing.
	/// @return The reason; empty after one that opened.
	[[nodiscard]] std::string portalError() const;
	/// Closes a portal; its window stays the caller's.
	/// @param id What openPortal() returned; an id with no portal open is ignored.
	void closePortal(format::PortalId id);
	/// The portals open, in the order they were opened.
	/// @return Them; empty while none is open.
	[[nodiscard]] std::vector<format::PortalInfo> portals() const;
	/// The part a cut at a panel takes (format::Runtime::portalPartAt()): a row with its item's identity, or the
	/// nearest part with an "#id" outside every repeat.
	/// @param panel The panel under the pointer; nullptr gives none.
	/// @return The part, or std::nullopt where there is none to cut.
	[[nodiscard]] std::optional<format::PortalPart> portalPartAt(Panel* panel) const;
	/// Listens to the app's own "portal" steps, run from the person's press: each asks for a portal of a part.
	/// @param listener Called with the part asked for; it decides, and opens it with openPortal().
	/// @return The connection.
	Connection onPortalRequested(std::function<void(const format::PortalSpec&)> listener);
	/// Listens to the app's own `"portal": "close"` steps, run from the person's press: each asks to close the portal
	/// of a part.
	/// @param listener Called with the part (its address and item); it decides, and closes it with closePortal().
	/// @return The connection.
	Connection onPortalCloseRequested(std::function<void(const format::PortalSpec&)> listener);

	/* Drawings and kept picks: the engine's records a host asks for (format::Runtime, "Drawings and kept picks") */

	/// Makes and keeps an engine record for a part the host chose, as a pick would (picks()).
	/// @param panel A panel of the screen's window, a part partOf() gave.
	/// @return The record's id, or std::nullopt if no node built the panel.
	[[nodiscard]] std::optional<std::string> keepPick(const Panel& panel);
	/// The drawing a request carried, for a proposal that answers it (Window::showInk()).
	/// @param proposal The proposal's id.
	/// @return The drawing's record, with its ink; std::nullopt if the proposal answers none, or it is forgotten.
	[[nodiscard]] std::optional<json> sketchFor(int proposal) const;

	/* Tiles: what a launcher shows of an open app */

	/// The app's `tile` form: the node the document writes (`forms.tile.node`), else one derived from its shapes as
	/// they are now: its icon and name (the manifest's, else the `window` section's), and, if a state key names a
	/// current item of a collection (`playing`, `current`, `selected`...), that item's title and progress. A view of
	/// the state only: every derived text is literal and bounded.
	/// @param written false for the derived tile even when the document writes one (a host drawing the tile where
	/// the app's data layer isn't, which a written tile could read).
	/// @return The tile's root node.
	[[nodiscard]] json tileForm(bool written = true) const;

	/* Sculpt: the person changes the running app by hand (the Toolbox's Sculpt and Style), each gesture one revision */

	/// Turns a person's gesture into one revision of the document by `user`, the person, with the message
	/// "Sculpt: moved …", "removed …", "placed …", "resized …", "tucked …" or "untucked …" (a style: "Style: made …
	/// translucent", "raised …",
	/// "gave … momentum"), written where each part is: compact operations on
	/// a JSON document's nodes, or a program's definition text, re-built and checked to give the tree expected before
	/// it lands. It lands as the person's other revisions do (an undo, a revert): not reviewed, as they review their
	/// own app, but deny rules and what no revision may change still hold; in the Plan mode it waits as a proposal. A
	/// part neither notation writes literally (a repeat's item, a node a view's call or a map makes) is a request for
	/// the assistant, never a guess. Only the host calls it, from the person's own input: no peer, agent or app action
	/// reaches it.
	/// @param gesture The gesture.
	/// @return It landed, with the revision's number (and the proposal's, if it waits); it was refused, with why; or
	/// it is a request for the assistant, with a pick record of each part.
	SculptResult sculpt(const Gesture& gesture);
	/// Moves or removes the item a repeat's row shows, in the list it reads (format::Runtime::sculptRow()): a `set`
	/// of a list of the state, or an `update` or a `delete` of stored records, through the app's rules as its own
	/// steps; the document stays as written. Refused while a change is looked at, as sculpt() is. Only the host
	/// calls it, from the person's own input.
	/// @param row A part partOf() gave, built by a repeat.
	/// @param before The row it goes before, or nullptr.
	/// @param after The row it goes after, when @p before is nullptr.
	/// @param remove Whether to take its item out instead.
	/// @return std::nullopt when @p row isn't a repeat's row; else it landed (no revision: SculptResult::revision is
	/// 0, and SculptResult::request says what it wrote), it was refused, with why, or it is a request for the
	/// assistant.
	std::optional<SculptResult> sculptRow(Panel& row, const Panel* before, const Panel* after, bool remove);
	/// What Sculpt may do to a part beyond moving it, for the window's handles: resize it where the document writes
	/// its size, place it anywhere where its parent places its children by their offsets.
	/// @param address The part, "#id" or a JSON Pointer to a node as built.
	/// @return Its reach; nothing for an address that names no node.
	[[nodiscard]] SculptReach sculptReach(std::string_view address) const;

	/* Peers: programs that read and change the screen over the live protocol (SCREEN_FORMAT.md, "Live screens").
	   A peer's changes are authored by the name it was connected with, whatever name it gives itself. Every peer hears
	   about commits, proposals and "emit" events; "request" and "reply" messages are passed on to the other peers. */

	/// Adds a peer at the other end of a channel.
	/// @param channel The channel; must outlive the screen.
	/// @param author The name "permissions" knows the peer by.
	void connect(Channel& channel, std::string author = "channel");

	/// Accepts any number of peers on a local socket (POSIX). Give each kind of peer its own socket.
	/// @param executor Delivers messages on the main thread (the Application).
	/// @param path The socket file, e.g. ".../agent.sock".
	/// @param author The name its peers are authored as, e.g. "agent".
	/// @throws std::runtime_error If the socket can't be created.
	void listen(Executor& executor, const std::filesystem::path& path, std::string author);

	/// Accepts remote peers over WebSocket (RFC 0003): each brings a token, and the verifier names the author
	/// its changes are made as. On the loopback by default, behind a TLS proxy (see net::PeerServer and SECURITY.md).
	/// @param executor Delivers messages on the main thread (the Application).
	/// @param address "host:port", e.g. "127.0.0.1:7420" (port 0 picks a free one).
	/// @param verifier Checks tokens; must not be null.
	/// @param options Origins and limits.
	/// @return The port listened on.
	/// @throws std::runtime_error If the address is malformed, not on the loopback without allowRemote, or taken.
	std::uint16_t listenWebSocket(Executor& executor, std::string_view address,
	                              std::shared_ptr<net::TokenVerifier> verifier, net::PeerServerOptions options = {});

	/// listenWebSocket() with a verifier given by value, for example `listenWebSocket(app, "127.0.0.1:7420",
	/// MyTokenVerifier{...})`.
	/// @param executor Delivers messages on the main thread.
	/// @param address "host:port".
	/// @param verifier The verifier (shared by the server's connections from then on).
	/// @param options Origins and limits.
	/// @return The port listened on.
	/// @throws std::runtime_error See above.
	template <std::derived_from<net::TokenVerifier> Verifier>
	std::uint16_t listenWebSocket(Executor& executor, std::string_view address, Verifier verifier,
	                              net::PeerServerOptions options = {}) {
		return listenWebSocket(executor, address, std::make_shared<Verifier>(std::move(verifier)), std::move(options));
	}

	/// Accepts nREPL clients (CIDER, Calva, Conjure) on 127.0.0.1, which evaluate Lisp into the screen's
	/// program. Every connection is paired by the person, in a question the window draws, before it reaches anything;
	/// then each evaluation is the person's change, under every rule that holds for them (see net::EditorServer). The
	/// question shows the first text the connection wants to run; an editor's file paths are matched to the program's
	/// files from the entry file's folder. The server goes with the screen, taking its question away. Main thread.
	/// @param executor Delivers messages on the main thread (the Application).
	/// @param options The port (0 picks a free one) and the limits; the version `describe` reports is the library's.
	/// @return The port listened on.
	/// @throws std::runtime_error If the screen has no program (a JSON screen), has no window yet, listens for an
	/// editor already, or the port is taken.
	std::uint16_t listenEditor(Executor& executor, net::EditorServerOptions options = {});

	/// Sets how much reviewers are asked (see VersionControl::setMode).
	/// @param mode Default, AcceptEdits (apply what no rule allows, like auto-accept) or Plan (peers only propose).
	void setMode(Mode mode);
	/// Sets how much reviewers are asked until the program quits, without keeping it in the screen's history:
	/// for a host's command line (`--mode`, `--auto-accept`). The next start uses the mode a reviewer last chose.
	/// @param mode Default, AcceptEdits or Plan (see setMode()).
	void setModeForThisRun(Mode mode);

	/// The version control module, for code that needs more than this class offers.
	[[nodiscard]] VersionControl& versions() noexcept;

	/* Lookup (after build) */

	/// Finds a panel by id.
	/// @param id The id.
	/// @return The panel, or nullptr.
	[[nodiscard]] Panel* find(std::string_view id) noexcept;

	/// Finds a panel by id and type.
	/// @tparam T The expected panel type.
	/// @param id The id.
	/// @return The panel.
	/// @throws ScreenError If there is no panel with that id and type.
	template <std::derived_from<Panel> T = Panel> [[nodiscard]] T& get(std::string_view id) {
		T* panel = dynamic_cast<T*>(find(id));
		if(!panel)
			throw ScreenError("AffrescoUI screen: no panel with id '" + std::string(id) + "' of the requested type");
		return *panel;
	}

	/// Looks a colour up in "colors".
	/// @param name The name.
	/// @return The colour.
	/// @throws ScreenError If there is no such colour.
	[[nodiscard]] Color color(std::string_view name) const;

	/// Reads a colour as the file writes it, for example in a custom type's properties.
	/// @param value "#rgb", "#rrggbb", "#rrggbbaa", "@name" (from "colors", in the current theme) or "transparent".
	/// @return The colour.
	/// @throws ScreenError If it is not a colour.
	[[nodiscard]] Color resolveColor(std::string_view value) const;

	/// Looks a font up in "fonts".
	/// @param name The name.
	/// @return The font.
	/// @throws ScreenError If there is no such font.
	[[nodiscard]] std::shared_ptr<const Font> font(std::string_view name) const;

	/* Images */

	/// Sets, replaces or removes an image the screen shows by name: an image node's `"source"`. For content the
	/// application makes (a chart, a camera frame, a picture from the network); the nodes showing it are updated.
	/// @param name The name.
	/// @param bitmap The image, or nullptr to remove it.
	void setImage(const std::string& name, const std::shared_ptr<const Bitmap>& bitmap);
	/// Sets or replaces a named image from pixels.
	/// @param name The name.
	/// @param width Its width.
	/// @param height Its height.
	/// @param rgba Red, green, blue and alpha per pixel, top row first, not premultiplied: width * height * 4 bytes.
	/// @throws std::invalid_argument If the size is empty, larger than 8,192 on a side or 4,096 by 4,096 in all, or
	/// doesn't match @p rgba.
	void setImage(const std::string& name, int width, int height, std::span<const std::uint8_t> rgba);
	/// Allows the screen's image files to come from a folder too. By default only the screen file's own folder
	/// (and the folders inside it) is allowed, so that a revision can't show any picture on the disk.
	/// @param directory The folder.
	void allowImageDirectory(const std::filesystem::path& directory);
	/// Waits until every image file asked for is decoded and shown (a picture of the screen does it itself).
	void waitForImages();

	/* Audio */

	/// The audio engine the file's "audio" section plays on (affresco/audio/Engine.hpp), made at the first
	/// call: until then every "audio" step says "this host plays no audio". It plays to the system's output, or to no
	/// hardware when $AFFRESCOUI_AUDIO_OUTPUT is "null" (CI, a host under test); its events go to the Screen's
	/// executor. Calling it is the host's choice to let the screen make sound.
	/// @return The engine, owned by the Screen; nullptr if the library was built without audio (AFFRESCOUI_AUDIO=OFF).
	audio::Engine* audio();
	/// Sets the audio engine the screen plays on instead (for example one shared by several screens, or a Manual one in
	/// a test); its events go to the executor it was made with.
	/// @param engine The engine, or null for none.
	void setAudio(std::shared_ptr<audio::Engine> engine);
	/// Names a source the host makes, for sounds that say `"source": name`: a live audio::PcmStream or
	/// audio::EncodedStream the application feeds from its own thread, bytes it holds, a generator.
	/// @param name The name.
	/// @param source The source, or nullptr to remove it.
	void setAudioSource(const std::string& name, std::shared_ptr<audio::Source> source);

	/// Sets what recognises speech for the file's "listen" steps: the speech module's recogniser
	/// (affresco/speech/Speech.hpp), or a test's. Giving one is the host's choice to let the screen turn the microphone
	/// on, which only the person's own press does, under a mark the window draws: ask the person first (the stock
	/// host's "microphone" capability). Without one, a "listen" step says that nothing recognises speech.
	/// @param recogniser The recogniser, or null for none; a listening under way ends.
	void setSpeech(std::shared_ptr<speech::Recogniser> recogniser);
	/// Allows the screen's sound files to come from a folder too. By default only the screen file's own folder
	/// (and the folders inside it) is allowed.
	/// @param directory The folder.
	void allowAudioDirectory(const std::filesystem::path& directory);

	/* Assets and attachments (VERSION_CONTROL.md, "Assets") */

	/// The assets of the version shown (main's head, or the proposal previewed), sorted by name.
	[[nodiscard]] std::vector<AssetInfo> assets() const;
	/// An asset's bytes, as the version shown names it ("asset:<name>" in the document).
	/// @param name The asset's name.
	/// @return Its bytes, or nullptr if there is no such asset.
	[[nodiscard]] std::shared_ptr<const std::string> assetBytes(std::string_view name) const;
	/// Keeps a file the person gave the host as an attachment, for agents to name in a revision's assets (what
	/// an `attach` step does). Its type comes from its name, checked against its bytes; pictures and sounds are
	/// measured
	/// (`width`, `height`, `duration`).
	/// @param name The file's own name, e.g. "Beat.mp3" (made a valid asset name: "beat.mp3").
	/// @param bytes Its bytes, at most maxAssetBytes.
	/// @return The attachment, or why it was refused.
	Attached attach(std::string_view name, std::string bytes);

private:
	friend class DeviceHome; // they share the screen between devices (DeviceSync.hpp)
	friend class DeviceMirror;
	struct Impl;
	/// Wraps a loaded screen.
	/// @param impl The modules.
	explicit Screen(std::unique_ptr<Impl> impl);

	std::unique_ptr<Impl> impl_; ///< The modules and the peers.
};

} // namespace affresco
