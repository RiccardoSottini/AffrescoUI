#pragma once

/// @file
/// format::Runtime: brings a screen document to life with the rendering engine.

#include "affresco/format/Interface.hpp" // IWYU pragma: keep
#include "affresco/core/Executor.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/core/Speech.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/document/DocumentRuntime.hpp"
#include "affresco/format/Forms.hpp"
#include "affresco/format/Portals.hpp"
#include "affresco/format/Shapes.hpp"
#include "affresco/format/Usage.hpp"
#include "affresco/render/Application.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/Color.hpp"
#include "affresco/render/Font.hpp"
#include "affresco/render/GpuSurface.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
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

namespace affresco::format {

struct ViewEngine;
class Handover;

/// Which file holds an entry of a JSON document, as a reviewer knows it (Runtime::setFileOf()).
struct FileOf {
	std::string name{};  ///< The file's name, e.g. "board.json"; empty when the host can't tell.
	bool shared = false; ///< The file lies outside the application's folder.
};

/// What the last update of the panels cost: read with Runtime::lastUpdate(), for an inspector.
struct UpdateStatistics : UpdateCounters {
	std::size_t panelsApplied = 0;  ///< Panels whose values the last one applied (those it rebuilt among them).
	std::size_t panelsCreated = 0;  ///< Panels it created.
	std::size_t panelsVisited = 0;  ///< Panels it looked at, to update them or what lies below them.
	std::size_t nodesEvaluated = 0; ///< Nodes whose values it evaluated.
	std::size_t listsExpanded = 0;  ///< Lists of children it expanded ("use", "repeat", "when"...).
	std::size_t rowsExpanded = 0;   ///< Items of repeats those lists went over.
	std::size_t alwaysReaders = 0;  ///< Panels it applied that read what no change announces (every update does).
	/// Times an update had the window's Morph capture what it showed, since the runtime started (Morph::capture()).
	std::uint64_t morphCaptures = 0;
	/// Why the last update had it capture; std::nullopt when it didn't.
	std::optional<MorphCause> morphCause{};
};

/// What became of a Sculpt gesture on a repeat's row (Runtime::sculptRow()).
struct RowSculpt {
	bool row = false;     ///< The panel is a repeat's row: else nothing was tried, and the gesture is the document's.
	bool written = false; ///< The list or its records were written.
	bool ask = false;     ///< Not written because only the app's own code can change it: a request for the assistant.
	/// Written: what, for the person ("moved card 'Fix login' to place 1 (its list)"); else why not, or the request.
	std::string text{};
};

/// Brings a screen document to life: builds it into panels, keeps them in line with it, and runs actions.
///
/// The document and the state come from a VersionControl (which must outlive the runtime). The runtime observes it:
/// when a revision lands, panels are reconciled in place, so focus, typing and drags survive. State changes during
/// one event are batched into one update. If a new version can't be built, the runtime refuses it and the
/// VersionControl rolls it back.
class Runtime : public DocumentRuntime {
public:
	using Action = std::function<void(Panel& sender)>; ///< A native action.
	using Factory = std::function<std::unique_ptr<Panel>()>; ///< Creates a custom node type.
	/// Applies a custom type's own properties to one of its panels: the node's evaluated values for the names
	/// given at registration (only those it has; colours and fonts as written, see resolveColor() and font()). Called
	/// when they change, so a name that is missing means its default. Throwing std::exception reports the error at the
	/// node.
	using ApplyProperties = std::function<void(Panel& panel, const json& properties)>;
	using UnhandledAction = std::function<void(const std::string& action, Panel& sender)>; ///< Fallback handler.

	/// Reads the document's colours and fonts and starts observing @p versions.
	/// @param versions The document's version control; must outlive the runtime.
	/// @param baseDirectory Where relative paths (fonts, images) are resolved from; image files must be inside it.
	/// @throws DocumentError If a colour or font is invalid (e.g. a missing font file).
	Runtime(VersionControl& versions, std::filesystem::path baseDirectory);
	~Runtime() override;

	Runtime(const Runtime&) = delete;
	Runtime& operator=(const Runtime&) = delete;
	Runtime(Runtime&&) = delete;
	Runtime& operator=(Runtime&&) = delete;

	/* Before building */

	/// Registers a custom "type" usable in the document, through the same registry as the built-in types. It
	/// has the properties of the built-in widget its panel derives from (e.g. a TextEditor subclass has those of
	/// "editor"), plus its own. Under the name of a built-in type, it replaces that type.
	/// @param name The type name.
	/// @param factory Creates its panel.
	/// @param properties Its own property names.
	/// @param apply Applies them; may be empty if there are none.
	void registerType(std::string name, Factory factory, std::vector<std::string> properties = {},
	                  ApplyProperties apply = {});

	/// Registers a GPU surface that "surface" nodes may name: documents only name the host's surfaces, and never
	/// supply shader source. Under the name of one already there, it replaces it for panels made from then on.
	/// @param name Its name.
	/// @param factory Makes one for each panel that shows it.
	/// @param options Its framebuffer's options (a depth and stencil buffer).
	void registerSurface(std::string name, SurfaceFactory factory, SurfaceOptions options = {});

	/// Makes unknown types plain panels instead of an error.
	/// @param enabled true to allow them.
	void setPlaceholderTypes(bool enabled);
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

	/* Building */

	/// Creates a window from the "window" section, then builds the document into it. The image files the screen
	/// asks for are decoded before it returns (within a short bound), so its first frame shows them.
	/// @param app The application that owns the window.
	/// @return The window.
	/// @throws DocumentError If the document can't be built.
	Window& createWindow(Application& app);

	/// Builds the document into a window's root panel.
	/// @param window The window.
	/// @throws DocumentError If the document can't be built.
	void build(Window& window);

	/// Builds a copy of a template as a new child ("repeat" in the document is usually simpler).
	/// @param name The template's name.
	/// @param parent Where to add it.
	/// @return The new panel.
	/// @throws DocumentError If there is no such template or it can't be built.
	Panel& instantiate(std::string_view name, Panel& parent);

	/* Behaviour */

	/// Registers a native action, used when the document has no action of that name.
	/// @param name The action name.
	/// @param action The handler.
	void onAction(std::string name, Action action);

	/// Whether the person's own press is being delivered to one of the screen's windows (Window::routingOwnPress()) and
	/// no agent's reply runs what runs now, for a native function that only the person may start.
	/// @return true while one is.
	[[nodiscard]] bool personPressing() const;

	/// Sets the network the document's "connections" section uses (RFC 0003), as DocumentRuntime::setNetwork() does,
	/// and the one its sounds are read through.
	/// @param network The network (outlives the runtime, or is replaced first), or nullptr: every connection is
	/// refused.
	void setNetwork(network::Network* network) override;

	/// Sets what happens with actions nobody handles (default: a message on stderr).
	/// @param fallback The handler.
	void onUnhandledAction(UnhandledAction fallback);

	/// Turns verify mode on or off: after every partial update, a full pass over the same panels (with handlers
	/// suspended, leaving no trace) must give the same panels. Otherwise onError gets
	/// `update check: <place>.<property>: a partial update and a full update differ` (the two values go only to the
	/// log). For tests and fuzzing: it makes every update cost a full one. AFFRESCOUI_VERIFY_UPDATES=1 turns it on when
	/// the runtime is made. Nothing in a document, a revision, a channel or MCP reaches it.
	/// @param on true to check every partial update.
	void setVerifyUpdates(bool on) noexcept;

	/// What the format offers, for agents: node types and their properties, events, steps, operators, the
	/// registered types, native actions and calls.
	/// @return The catalog (see SCREEN_FORMAT.md, "Catalog").
	[[nodiscard]] json catalog() const;

	/// The JSON Schema of the format, with the types, sections and steps registered here (the application's
	/// types among them).
	/// @return The schema; schema/affrescoui-screen.schema.json is the one of the built-in types.
	[[nodiscard]] json schema() const;

	/// Writes SCREEN_FORMAT.md's generated tables from the registries: the text between each
	/// "<!-- generated: name -->" and "<!-- end generated -->".
	/// @param markdown The document.
	/// @return The document with its tables generated.
	/// @throws std::invalid_argument If a marker has no end, or names a table that doesn't exist.
	[[nodiscard]] std::string referenceTables(std::string_view markdown) const;

	/// The window built into, or nullptr before build().
	[[nodiscard]] Window* window() const noexcept;

	/* Inspection */

	/// What the last update of the panels cost.
	[[nodiscard]] const UpdateStatistics& lastUpdate() const noexcept;
	/// The places the last update changed, as JSON Pointers into the state (and places outside it, which
	/// start with "/~"), for the host to skip work no change asked for (a state file written only when a place it
	/// holds changed). They tell what the screen did: the host keeps them to itself, never sends them to a peer.
	/// @return They, valid until the next update; nullopt if that update may have changed anything.
	[[nodiscard]] std::optional<std::span<const std::string>> lastChanges() const noexcept;

	/// What the document says about a panel, for an inspector: the node it was built from (the nearest
	/// ancestor built from one, for a panel a type creates itself) and its bindings as written. Never a value: what
	/// a binding gives now stays out, so the state never shows.
	/// @param panel A panel of the window.
	/// @return `{"node": "#id" or the node's place, "type", "path", "bind"?, "bindings": {key: written}, "handlers":
	/// [key]}`, or null if no node built it.
	[[nodiscard]] json inspect(const Panel& panel);

	/// Where a node is written (SCREEN_FORMAT.md, "Pointing at a node"): its definition's exact text for a
	/// program, the node printed as JSON for a JSON document. It reads the versioned document only, never a file.
	/// @param at "#id", a JSON Pointer to a node, or a definition's address (`/program/<file>/<name>`).
	/// @return `{"node"?, "pointer"?, "notation": "lisp" or "json", "address", "kind"?, "file"?, "line"?, "column"?,
	/// "shared"?, "text", "cut"?}`; `text` is at most 16 KiB, and `cut` is true when it was cut.
	/// @throws DocumentError Naming @p at, if nothing is there or it is longer than 512 bytes.
	[[nodiscard]] json source(std::string_view at) const;
	/// The pick records the person made (the "pick" step) and neither removed nor sent, oldest first.
	/// @return `[record]` (SCREEN_FORMAT.md, "Pointing at a node").
	[[nodiscard]] json picks() const;
	/// The part a panel is or is inside, for sculpting by hand (Window::sculpt()): the nearest panel, from it up,
	/// built from a node the document addresses itself (its id is found in the document, or it is a root without one).
	/// @param panel A panel of the window, or nullptr.
	/// @return It, an ancestor, or nullptr if none.
	[[nodiscard]] Panel* partOf(Panel* panel) const;
	/// Moves the item a repeat's row shows to another place of its list, or takes it out, as the app's own steps do
	/// (as a lens writes): a `set` of the whole list when it lies in the state; for stored records, an `update` of
	/// the field that orders them (order, position, rank or index, when the rows are shown in its order) or a
	/// `delete`. The template is left as written. Only the person's Sculpt gesture calls it.
	/// @param row A panel a repeat built, a part partOf() gave.
	/// @param before The row it goes before, or nullptr.
	/// @param after The row it goes after, when @p before is nullptr.
	/// @param remove Whether to take it out instead.
	/// @return What became of it.
	RowSculpt sculptRow(Panel& row, const Panel* before, const Panel* after, bool remove);
	/// The record of a part, as a pick makes one (SCREEN_FORMAT.md, "Pointing at a node"), not added to picks().
	/// @param panel A panel of the window, a part partOf() gave.
	/// @return The record, or null if no node built it.
	[[nodiscard]] json describePart(const Panel& panel) const;
	/// What the person is in the middle of here, for another of their devices to go on with, for the screen module.
	/// @return It, owned by the runtime and valid for its life.
	[[nodiscard]] Handover& handover() noexcept;
	/// Says which file holds an entry of a JSON document, for the `file` of a pick's and a source's `source`;
	/// without it, `file` is left out.
	/// @param fileOf Gives the file holding a JSON Pointer of the document; must not outlive what it reads.
	void setFileOf(std::function<FileOf(std::string_view pointer)> fileOf);
	/// Sets what opens a web address in the browser, for the openUrl step: it runs only for an http:// or
	/// https:// address the person said yes to, in a question the window draws itself (Window::confirm()). Without
	/// one, the step asks nothing and reports that this host opens no web addresses.
	/// @param open Opens the address; returns whether it did (net::openWebAddress()).
	void setWebOpener(std::function<bool(const std::string& url)> open);

	/* Lookup */

	/// Finds a built panel by id.
	/// @param id The id.
	/// @return The panel, or nullptr.
	[[nodiscard]] Panel* find(std::string_view id) noexcept;

	/// Looks a colour up in "colors".
	/// @param name The name.
	/// @return The colour.
	/// @throws DocumentError If there is no such colour.
	[[nodiscard]] Color color(std::string_view name) const;

	/// Reads a colour as the document writes it, for example in a custom type's properties.
	/// @param value "#rgb", "#rrggbb", "#rrggbbaa", "@name" (from "colors", in the current theme) or "transparent".
	/// @return The colour.
	/// @throws DocumentError If it is not a colour.
	[[nodiscard]] Color resolveColor(const json& value) const;

	/* Shapes: what each collection of the screen holds (affresco/format/Shapes.hpp), computed on demand from the
	   document as it is built and the data it shows, never on an ordinary update */

	/// The screen's collections, as they are now, in document order; one whose node says `"shape": false` isn't
	/// among them, nor are the app's commands (menus, bars, palettes and keys) and the lists in their rows, unless
	/// their node writes a `shape` object.
	/// @return Them; empty before build() and for a screen with none.
	[[nodiscard]] std::vector<Collection> collections() const;
	/// The collection a panel is inside that a lens can show (setLens()), as the person sees it: the nearest, from the
	/// panel up, one of whose items (a row, or a `list`, `table` or `tree` node) is the panel or holds it, else the one
	/// whose rows the panel itself holds (the room between them). It is written in the document's own tree, not
	/// inside a component's instance, and holds two items or more, one of them on screen (or a lens is chosen for
	/// it). A part beside the rows or around them, the root say, is inside none: nor is a panel that isn't shown.
	/// @param panel A panel of this runtime's window.
	/// @return It, or std::nullopt if the panel is in none.
	[[nodiscard]] std::optional<Collection> collectionAt(const Panel& panel) const;
	/// The shape of the collection written at an address.
	/// @param address Where it is written (Collection::address).
	/// @return Its shape, or std::nullopt if no collection is written there now.
	[[nodiscard]] std::optional<Shape> shapeOf(std::string_view address) const;

	/* Lenses: a person's own view of a collection (a board, a calendar), never a change of the document: its
	   history, diffs and what agents read stay as written */

	/// Shows a collection through a lens, or as written again. The items fly from where the app drew them to where
	/// the lens does (MorphCause::Lens), and onLensesChanged fires.
	/// @param address The collection's address (Collection::address).
	/// @param lens A component named `lens.*` that fits the collection's shape ("lens.calendar"); empty to show the
	/// collection as written.
	/// @param mapping Role to field (`{"date": "due"}`), on top of the roles its shape gives.
	/// @return Whether it was chosen: false for an address with no collection (or one that says `"shape": false`), a
	/// lens that isn't one or doesn't fit, a malformed mapping, and clearing a collection with no lens.
	bool setLens(std::string_view address, std::string_view lens, const json& mapping = json::object());
	/// The lenses chosen.
	/// @return Them, by address.
	[[nodiscard]] std::vector<LensChoice> lenses() const;
	/// Whether the screen used the key its window is delivering: a binding ran or began a chord with it, an "onKey"
	/// handler heard it, it moved the focus, or the focused panel types it (a text field, an editor, an image being
	/// typed into, a terminal). A host's own key, listening to the window after the screen, gives way to it.
	/// @return true if it did.
	[[nodiscard]] bool keyUsed() const;
	/// The lenses chosen, to keep beside the document, for restoreLenses().
	/// @return The JSON text.
	[[nodiscard]] std::string lensesJson() const;
	/// Chooses the lenses lensesJson() gave, each as setLens() does. The text is untrusted: at most 64 entries and
	/// 64 KiB are read, and what setLens() refuses (an address or a lens that no longer is) is left out.
	/// @param text The JSON text.
	/// @return How many were chosen.
	std::size_t restoreLenses(std::string_view text);
	/// Draws the lenses chosen, or the document as written while a picture for agents is drawn: no choice changes,
	/// nothing is saved and onLensesChanged doesn't fire. Call it with the handlers suspended
	/// (setHandlersSuspended()), so the panels it builds again run nothing and start no morph.
	/// @param drawn false to draw the document as written, true to draw the lenses again.
	void setLensesDrawn(bool drawn);

	/* Forms: other roots of the same screen ("forms"), each a view of the same state, never a copy of it */

	/// The document's forms, in the order written; the root ("full") isn't one of them.
	/// @return Them; empty for a document without "forms".
	[[nodiscard]] std::vector<FormInfo> forms() const;
	/// The form shown: the pinned one, else the first whose "when" holds, else the root.
	/// @return Its name; "full" for the root.
	[[nodiscard]] std::string form() const;
	/// Pins a form, or chooses them by their "when" again. The switch happens at the next update, flies with
	/// Morph (MorphCause::Form), keeps the state, and onFormChanged fires once it is shown.
	/// @param name A form of the document, "full" for the root, or "auto" to unpin.
	/// @return false for a name the document has no form of (nothing changes).
	bool setForm(std::string_view name);
	/// The form pinned.
	/// @return Its name ("full" for the root); empty when the forms are chosen by their "when".
	[[nodiscard]] std::string pinnedForm() const;
	/// The form the window's size picks, whatever the person's pin: the one peers are told of and see in pictures.
	/// @return Its name; "full" for the root.
	[[nodiscard]] std::string formBySize() const;
	/// Starts a picture for a peer: until endFormPicture(), the updates show `name`, or the form the size picks
	/// whatever the pin, and the switches to it and back are quiet (no Morph, the focus and scroll positions kept,
	/// no onFormChanged).
	/// @param name "" or "auto" for the one the size picks, "full" for the root, or a form's name.
	/// @return false for a name the document has no form of (nothing changes).
	bool beginFormPicture(std::string_view name);
	/// Ends a picture: the next update shows the person's form again, quietly.
	void endFormPicture();

	/* Portals: a part of the screen built live in another window (affresco/format/Portals.hpp), the person's view
	   only: the same state, handlers and rules, never a copy, a picture or a revision */

	/// Opens a portal: the part @p spec names, built live into @p window's root with the scope of its record. Not built
	/// yet: it opens none.
	/// @param spec The part.
	/// @param window The window it is shown in, a window of the host's that outlives the portal (closePortal()).
	/// @return Its id; std::nullopt when it can't be opened, with the reason in portalError().
	[[nodiscard]] std::optional<PortalId> openPortal(const PortalSpec& spec, Window& window);
	/// Why the latest openPortal() opened nothing.
	/// @return The reason, naming the part; empty after one that opened.
	[[nodiscard]] std::string portalError() const;
	/// Closes a portal: frees its panels and their readers. Its window stays its host's.
	/// @param id What openPortal() returned; an id with no portal open is ignored.
	void closePortal(PortalId id);
	/// The portals open, in the order they were opened.
	/// @return Them; empty while none is open.
	[[nodiscard]] std::vector<PortalInfo> portals() const;
	/// Shows one part of the screen alone in its own window: it fills it, live, whatever its place and size in the
	/// screen, and the rest is built but not shown (Window::showAlone()). It is followed as the document and the state
	/// change; once it is gone the whole screen shows, and onAloneGone is emitted. Main thread.
	/// @param spec The part, untrusted: its address (and its item's identity) is looked up, never evaluated.
	/// @return Whether it is shown; if not, the reason is in portalError() and what was shown stays.
	[[nodiscard]] bool showAlone(const PortalSpec& spec);
	/// Shows the whole screen again.
	void showWhole();
	/// The part shown alone.
	/// @return What names it, or std::nullopt while the whole screen is shown.
	[[nodiscard]] std::optional<PortalSpec> alone() const;
	/// The part a cut at a panel takes: from the panel up, the first row of a repeat whose item has an identity (its
	/// "id", else its "ref"), or the first part with an "#id" outside every repeat, its address naming it in the form
	/// shown. Nothing is evaluated or changed.
	/// @param panel The panel under the pointer, in the screen's window; nullptr gives none.
	/// @return The part, or std::nullopt where there is none to cut (the root, a list whose items have no identity).
	[[nodiscard]] std::optional<PortalPart> portalPartAt(Panel* panel) const;

	/* Drawings and kept picks: what a host asks of the engine's records ("pick" with "sketch", SCREEN_FORMAT.md) */

	/// Makes and keeps an engine record for a part the host chose, as a pick would (picks() lists it): what the
	/// host's own questions about a part send with a request.
	/// @param panel A panel of the screen's window, a part partOf() gave.
	/// @return The record's id (`pick-<n>`), or std::nullopt if no node built the panel.
	[[nodiscard]] std::optional<std::string> keepPick(const Panel& panel);
	/// A drawing's record, with its ink, by its id: while the picks table keeps it, then while a request that carried
	/// it is one of the newest that did (Asks::maxSketches).
	/// @param id The drawing's id (`pick-<n>`).
	/// @return The record; std::nullopt for an id unknown or forgotten, or one of a record that is not a drawing.
	[[nodiscard]] std::optional<json> sketch(std::string_view id) const;
	/// The drawing a request carried, for a proposal that answers it: what the host shows over the preview
	/// (Window::showInk()).
	/// @param proposal The proposal's id (ProposalInfo::id).
	/// @return The drawing's record, with its ink; std::nullopt if the proposal answers none, or it is forgotten.
	[[nodiscard]] std::optional<json> sketchFor(int proposal) const;

	/* Images */

	/// Sets, replaces or removes an image the document can show by name (`"source"` of an image node), for example a
	/// picture the application made. Nodes showing it are updated.
	/// @param name The name.
	/// @param bitmap The image, or nullptr to remove it.
	void setImage(const std::string& name, const std::shared_ptr<const Bitmap>& bitmap);

	/// Allows image files from a folder too: by default only the screen's own folder (and those inside it).
	/// @param directory The folder.
	void allowImageDirectory(const std::filesystem::path& directory);

	/// Waits until every image file asked for is decoded, and shows them: before a picture of the screen.
	void waitForImages();

	/* Audio */

	/// Sets the engine the "audio" section's sounds play on (affresco/audio/Engine.hpp). Without one, every
	/// "audio" step says "this host plays no audio" in the sound's state. Sounds playing on another engine stop.
	/// @param engine The engine, or null.
	void setAudio(std::shared_ptr<audio::Engine> engine);
	/// The engine the sounds play on, or null.
	[[nodiscard]] std::shared_ptr<audio::Engine> audio() const;
	/// Names a source the host makes (a live PcmStream or EncodedStream, bytes it decoded, a generator) for the
	/// sounds that say `"source": name`.
	/// @param name The name.
	/// @param source The source, or null to remove it.
	void setAudioSource(const std::string& name, std::shared_ptr<audio::Source> source);

	/* Speech */

	/// Sets what recognises speech for the "listen" step (the speech module's, or a test's). Giving one lets the screen
	/// turn the microphone on, from the person's own press only and under the window's mark (Window::showListening()):
	/// a host asks the person first. Without one, the `listening` variable's `reason` is "none" and a "listen" runs its
	/// "onError". A listening under way ends.
	/// @param recogniser The recogniser, or null for none.
	void setSpeech(std::shared_ptr<speech::Recogniser> recogniser);
	/// Allows sounds' files from a folder too: by default only the screen's own folder (and those inside it).
	/// @param directory The folder.
	void allowAudioDirectory(const std::filesystem::path& directory);

	/// Looks a font up in "fonts".
	/// @param name The name.
	/// @return The font.
	/// @throws DocumentError If there is no such font.
	[[nodiscard]] std::shared_ptr<const Font> font(std::string_view name) const;

	Signal<> onLensesChanged; ///< setLens() or restoreLenses() chose or cleared a lens, or a revision removed one.
	Signal<> onFormChanged;   ///< Another form is shown (form()): the window's size, a pin or a revision chose it.
	/// A "portal" step, run from the person's own press, asks the host to open a portal of the app's own part:
	/// the host decides, and opens it with openPortal().
	Signal<const PortalSpec&> onPortalRequested;
	/// A `"portal": "close"` step, run from the person's own press, asks the host to close the portal of a part (its
	/// address and item; no frame): the host decides, and closes it with closePortal().
	Signal<const PortalSpec&> onPortalCloseRequested;
	/// The part shown alone (showAlone()) is no longer in the screen, which shows whole again.
	Signal<> onAloneGone;

private:
	/// The engine, for the parts of the runtime defined in other files (RuntimeLenses.cpp).
	/// @return It.
	[[nodiscard]] ViewEngine& engine() const noexcept { return *view_; }
	ViewEngine* view_ = nullptr; ///< The engine DocumentRuntime holds, as made here.
};

} // namespace affresco::format
