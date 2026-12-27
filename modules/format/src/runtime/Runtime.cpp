/// @file
/// format::Runtime: the public API, forwarding to the engine's subsystems (Engine.hpp).

#include "Catalog.hpp"
#include "ComposedVersions.hpp"
#include "Engine.hpp"
#include "KeyNotation.hpp"
#include "ProgramConsole.hpp"
#include "Reference.hpp"

#include <chrono>
#include <utility>

namespace affresco::format {

namespace {

/// The document's version control as the engine sees it, a base so it is made before the engine.
struct ComposedHolder {
	/// Wraps the document's version control.
	/// @param versions It.
	explicit ComposedHolder(VersionControl& versions) : composed(versions) {}
	ComposedVersions composed; ///< The document with its features merged in (Composition.hpp).
};

/// How long createWindow() waits at most for the images the first screen asks for, so its first frame shows
/// them; a slower one arrives a frame later, as images do after it.
constexpr std::chrono::milliseconds firstFrameImageWait{400};

} // namespace

/// The runtime's private parts: the engine, out of the public header.
// NOLINTNEXTLINE(misc-multiple-inheritance): base-from-member, the holder is built before the engine that uses it
struct Runtime::Impl final : ComposedHolder, Engine {
	/// Builds the engine on the composed document.
	/// @param runtime The runtime.
	/// @param control The document's version control.
	/// @param baseDirectory Where relative paths start.
	Impl(Runtime& runtime, VersionControl& control, std::filesystem::path baseDirectory)
	    : ComposedHolder(control), Engine(runtime, composed, std::move(baseDirectory)) {}
	RuntimeConsole console{*this}; ///< See Runtime::console(); after the engine, so it goes first.
};

Runtime::Runtime(VersionControl& versions, std::filesystem::path baseDirectory)
    : impl_(std::make_unique<Impl>(*this, versions, std::move(baseDirectory))) {
	impl_->programs.load();
	impl_->document.readDerived();
	impl_->composed.setObserver(impl_.get());
	impl_->lenses.onChanged([this] { onLensesChanged(); });
	impl_->forms.onChanged([this] { onFormChanged(); });
}

Runtime::~Runtime() {
	impl_->portals.closeAll(); // their panels sit in the host's windows, which outlive the runtime
	setRunControl(nullptr);    // the run control outlives the runtime and would call into it
	impl_->composed.setObserver(nullptr);
	impl_->events.disconnectAll(); // the window and the panels it keeps would call into the runtime on their next event
	impl_->programs.dismissQuestion();           // and so would the answer to a question it asked
	if(impl_->window && impl_->webQuestion != 0) // and so would the answer to an openUrl question
		impl_->window->dismissConfirmation(std::exchange(impl_->webQuestion, 0));
	impl_->listening.shutDown();               // the microphone goes off, and its mark would call into the runtime
	impl_->picks.cancelRunning(impl_->window); // and so would the end of a pick it started
	impl_->scheduler.cancelAll();              // and its timers and deferred tasks would run on freed memory
	impl_->calls.cancelAll();                  // and what slow calls return would reach it
	impl_->serviceCalls.cancelAll();           // and so would what services return
	if(impl_->identity) impl_->identity->onStatus(nullptr); // and so would a sign-in
}

Engine& Runtime::engine() const noexcept { return *impl_; }

void Runtime::registerType(std::string name, Factory factory, std::vector<std::string> properties,
                           ApplyProperties apply) {
	auto own = std::make_shared<PropertySet>();
	for(std::string& property : properties) own->properties.push_back({std::move(property)});
	// Called when the values change; whatever it throws is reported at the node
	own->apply = [apply = std::move(apply)](Panel& panel, const json& values, const PropertyReader&,
	                                        const std::string& path) {
		if(!apply) return;
		try {
			apply(panel, values);
		} catch(const std::exception& error) {
			fail(path, error.what());
		}
	};
	impl_->types.add({std::move(name), "Registered by the application", std::move(factory), std::move(own), true});
	impl_->document.changeAppearance(); // panels of the type apply its new function at the next update
}

void Runtime::registerSurface(std::string name, SurfaceFactory factory, SurfaceOptions options) {
	impl_->types.surfaces()->insert_or_assign(std::move(name), RegisteredSurface{std::move(factory), options});
}

void Runtime::setPlaceholderTypes(bool enabled) { impl_->placeholderTypes = enabled; }

void Runtime::setPlaceholderCalls(bool enabled) { impl_->placeholderCalls = enabled; }

void Runtime::allowFileDialogs(bool allowed) { impl_->fileDialogsAllowed = allowed; }

void Runtime::allowOtherWindows(bool allowed) { impl_->otherWindowsAllowed = allowed; }

Window& Runtime::createWindow(Application& app) {
	const json& document = impl_->versions.document();
	const json settings = document.contains("window") ? object(document["window"], "window") : json::object();

	for(const auto& [key, value] : settings.items()) {
		if(key != "title" && key != "width" && key != "height" && key != "minWidth" && key != "minHeight" &&
		   key != "menuBar" && key != "focusRing" && key != "icon" && key != "keyLabels")
			fail("window." + key, "unknown property");
	}
	if(settings.contains("keyLabels") && !knownKeyNotation(string(settings["keyLabels"], "window.keyLabels")))
		fail("window.keyLabels", "expected \"platform\", \"mac\", \"pc\" or \"letters\"");

	Window& window =
	    app.createWindow(settings.contains("title") ? string(settings["title"], "window.title") : "AffrescoUI",
		                 settings.contains("width") ? integer(settings["width"], "window.width") : 800,
		                 settings.contains("height") ? integer(settings["height"], "window.height") : 600);
	window.setMinSize(settings.contains("minWidth") ? integer(settings["minWidth"], "window.minWidth") : 0,
	                  settings.contains("minHeight") ? integer(settings["minHeight"], "window.minHeight") : 0);

	impl_->document.images().setExecutor(&app); // decoded files arrive through the event loop from now on
	impl_->calls.setExecutor(&app);             // and so do the results of slow calls
	impl_->serviceCalls.setExecutor(&app);      // and of services
	impl_->otherWindows.setApplication(&app);   // the "windows" section opens its windows in it
	build(window);
	(void)impl_->document.images().finishPending(firstFrameImageWait); // the first frame shows the screen's images
	return window;
}

void Runtime::setImage(const std::string& name, const std::shared_ptr<const Bitmap>& bitmap) {
	impl_->document.images().setNamed(name, bitmap);
}

void Runtime::allowImageDirectory(const std::filesystem::path& directory) {
	impl_->document.images().allowDirectory(directory);
}

void Runtime::setAudio(std::shared_ptr<audio::Engine> engine) { impl_->audio.setEngine(std::move(engine)); }

std::shared_ptr<audio::Engine> Runtime::audio() const { return impl_->audio.engine(); }

bool Runtime::personPressing() const {
	return impl_->personPressing() && !impl_->asks.deciding(); // a reply handled during a press isn't the person's
}

void Runtime::setSpeech(std::shared_ptr<speech::Recogniser> recogniser) {
	impl_->listening.setRecogniser(std::move(recogniser));
}

void Runtime::setAudioSource(const std::string& name, std::shared_ptr<audio::Source> source) {
	impl_->audio.setSource(name, std::move(source));
}

void Runtime::allowAudioDirectory(const std::filesystem::path& directory) { impl_->audio.allowDirectory(directory); }

void Runtime::waitForImages() { impl_->document.images().finishPending(); }

void Runtime::build(Window& window) {
	Engine& engine = *impl_;
	engine.window = &window;
	engine.serviceCalls.load(); // the grants are in place by now
	engine.reconciler.reconcile("first");
	engine.events.connect(window);

	// "onLoad": once, after the first update
	const json& document = engine.versions.document();
	if(document.contains("onLoad"))
		engine.scheduler.defer(
		    engine.runner.later(document["onLoad"], window.root(), {{"type", "load"}}, noVariables(), "onLoad"));
}

Panel& Runtime::instantiate(std::string_view name, Panel& parent) {
	const json& document = impl_->versions.document();
	const std::string key(name);
	if(!document.contains("templates") || !document["templates"].contains(key))
		throw DocumentError("AffrescoUI screen: unknown template '" + key + "'");
	return impl_->reconciler.buildDetached(document["templates"][key], parent, "templates." + key);
}

void Runtime::onAction(std::string name, Action action) {
	impl_->nativeActions.insert_or_assign(std::move(name), std::move(action));
}

void Runtime::onCall(std::string name, Call call) {
	impl_->nativeCalls.insert_or_assign(std::move(name), std::move(call));
}

void Runtime::onAsyncCall(std::string name, AsyncCall call) {
	impl_->asyncCalls.insert_or_assign(std::move(name), std::move(call));
}

void Runtime::setExecutor(Executor* executor) noexcept {
	impl_->calls.setExecutor(executor);
	impl_->serviceCalls.setExecutor(executor);
}

void Runtime::setServices(services::Services* services) {
	impl_->serviceCalls.setServices(services);
	impl_->document.markVariableChanged("services");
	impl_->reconciler.requestStateUpdate();
}

void Runtime::setNetwork(network::Network* network) {
	impl_->connections.setNetwork(network);
	impl_->audio.setNetwork(network); // the sounds' URLs
	impl_->document.markVariableChanged("connections");
	impl_->reconciler.requestStateUpdate();
}

void Runtime::setLocale(std::string tag) {
	impl_->document.setHostLocale(std::move(tag));
	impl_->document.markGlobalChanged("locale"); // the locale is chosen again, and a new one updates everything
	impl_->reconciler.requestStateUpdate();
}

void Runtime::setIdentity(identity::Identity* identity) {
	if(impl_->identity) impl_->identity->onStatus(nullptr);
	impl_->identity = identity;
	if(identity)
		identity->onStatus([engine = impl_.get()] {
			engine->document.markVariableChanged("auth");
			engine->connections.authChanged();
			engine->document.markVariableChanged("connections");
			engine->reconciler.requestStateUpdate();
		});
	impl_->connections.declareSignIns();
	impl_->document.markVariableChanged("auth");
	impl_->document.markVariableChanged("connections");
	impl_->reconciler.requestStateUpdate();
}

void Runtime::setModel(std::string name, std::shared_ptr<DataModel> model) {
	impl_->models.set(std::move(name), std::move(model));
}

void Runtime::setDataStore(data::Store* store, const json* oldState) { impl_->data.setStore(store, oldState); }

data::Store& Runtime::dataStore() noexcept { return impl_->data.mainStore(); }

json Runtime::dataValue() {
	const json* value = impl_->data.variable();
	return value ? *value : json::object();
}

void Runtime::setDataAuthor(std::string author) { impl_->data.setAuthor(std::move(author)); }

void Runtime::allowDataDirectory(const std::filesystem::path& directory) { impl_->data.allowDirectory(directory); }

void Runtime::onUnhandledAction(UnhandledAction fallback) { impl_->unhandled = std::move(fallback); }

void Runtime::runAction(std::string_view name, Panel& sender, const json& event) {
	const Record* record = impl_->reconciler.recordOf(&sender);
	const SharedScope locals = record ? record->locals : noVariables();
	impl_->runner.handle(json(std::string(name)), sender, event, *locals, "runAction");
}

void Runtime::runHostAction(std::string_view name, Panel& sender, const json& event) {
	++impl_->hostRunning;
	try {
		runAction(name, sender, event);
	} catch(...) {
		--impl_->hostRunning;
		throw;
	}
	--impl_->hostRunning;
}

void Runtime::runOnce(const json& steps, const std::string& commit) {
	const std::string where = "commit " + commit.substr(0, 7) + ".run";
	const json event = {{"type", "run"}, {"commit", commit}};
	if(!impl_->window) {
		impl_->runner.handle(steps, impl_->unattached, event, *noVariables(), where);
		return;
	}
	impl_->scheduler.defer([engine = impl_.get(), alive = std::weak_ptr<bool>(impl_->alive), steps, event, where] {
		if(!alive.lock() || !engine->window) return;
		engine->runner.handle(steps, engine->window->root(), event, *noVariables(), where);
	});
}

void Runtime::setHandlersSuspended(bool suspended) noexcept { impl_->handlersSuspended = suspended; }

void Runtime::setVerifyUpdates(bool on) noexcept { impl_->verify.setOn(on); }

bool Runtime::hasAction(std::string_view name) const {
	const json& document = impl_->versions.document();
	return (document.contains("actions") && document["actions"].contains(std::string(name))) ||
	       impl_->programs.defines(name);
}

bool Runtime::receiveReply(const json& reply) { return impl_->asks.receive(reply); }

Window* Runtime::window() const noexcept { return impl_->window; }

const UpdateStatistics& Runtime::lastUpdate() const noexcept { return impl_->reconciler.statistics(); }

std::optional<std::span<const std::string>> Runtime::lastChanges() const noexcept { return impl_->frame.lastChanges(); }

json Runtime::inspect(const Panel& panel) {
	const Panel* built = &panel;
	const Record* record = impl_->reconciler.recordOf(built);
	for(; !record && built->parent(); record = impl_->reconciler.recordOf(built)) built = built->parent();
	if(!record) return nullptr;

	json bindings = json::object();
	for(const CompiledProperty& property : record->node->properties)
		if(property.value.dynamic()) bindings[property.key] = property.value.written();
	json handlers = json::array();
	for(const auto& [key, handler] : record->handlers.items()) handlers.push_back(key);
	json answer = {{"node", built->id().empty() ? record->path : "#" + built->id()},
	               {"type", record->type},
	               {"path", record->path}};
	if(record->bind) answer["bind"] = *record->bind;
	answer["bindings"] = std::move(bindings);
	answer["handlers"] = std::move(handlers);
	return answer;
}

json Runtime::source(std::string_view at) const { return sourceOf(*impl_, at); }

json Runtime::picks() const { return impl_->picks.current(); }

ProgramConsole& Runtime::console() noexcept { return impl_->console; }

Mirror& Runtime::mirror() noexcept { return impl_->mirror; }

Handover& Runtime::handover() noexcept { return impl_->handover; }

DeviceWrites& Runtime::deviceWrites() noexcept { return impl_->deviceWrites; }

void Runtime::setFileOf(std::function<FileOf(std::string_view pointer)> fileOf) { impl_->fileOf = std::move(fileOf); }

void Runtime::setWebOpener(std::function<bool(const std::string& url)> open) {
	impl_->openWebAddress = std::move(open);
}

void Runtime::allowReview(bool allowed) { impl_->mirror.allowReview(allowed); }

json Runtime::catalog() const { return format::catalog(*impl_); }

json Runtime::schema() const { return format::schema(*impl_); }

std::string Runtime::referenceTables(std::string_view markdown) const {
	return format::referenceTables(*impl_, markdown);
}

Panel* Runtime::find(std::string_view id) noexcept {
	return impl_->window ? impl_->window->root().findById(id) : nullptr;
}

Color Runtime::resolveColor(const json& value) const { return impl_->document.color(value, "color"); }

Color Runtime::color(std::string_view name) const { return impl_->document.namedColor(name); }

std::shared_ptr<const Font> Runtime::font(std::string_view name) const {
	auto found = impl_->document.findFont(name);
	if(!found) throw DocumentError("AffrescoUI screen: unknown font '" + std::string(name) + "'");
	return found;
}

} // namespace affresco::format
