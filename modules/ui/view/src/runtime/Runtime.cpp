/// @file
/// format::Runtime: the public API, forwarding to the engine's subsystems (Engine.hpp).

#include "Catalog.hpp"
#include "ViewEngine.hpp"
#include "KeyNotation.hpp"
#include "Reference.hpp"

#include <chrono>
#include <utility>

namespace affresco::format {

namespace {

/// How long createWindow() waits at most for the images the first screen asks for, so its first frame shows
/// them; a slower one arrives a frame later, as images do after it.
constexpr std::chrono::milliseconds firstFrameImageWait{400};

} // namespace

Runtime::Runtime(VersionControl& versions, std::filesystem::path baseDirectory) : DocumentRuntime(versions) {
	auto engine = std::make_unique<ViewEngine>(*this, composed(), std::move(baseDirectory));
	view_ = engine.get();
	use(std::move(engine));
	view_->lenses.onChanged([this] { onLensesChanged(); });
	view_->forms.onChanged([this] { onFormChanged(); });
}

Runtime::~Runtime() {
	view_->portals.closeAll();     // their panels sit in the host's windows, which outlive the runtime
	view_->events.disconnectAll(); // the window and the panels it keeps would call into the runtime on their next event
	if(view_->window && view_->webQuestion != 0) // and so would the answer to an openUrl question
		view_->window->dismissConfirmation(std::exchange(view_->webQuestion, 0));
	view_->listening.shutDown();               // the microphone goes off, and its mark would call into the runtime
	view_->picks.cancelRunning(view_->window); // and so would the end of a pick it started
	view_->motion.cancelAll();                 // and the panels' own timers
	close();
}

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
	view_->types.add({std::move(name), "Registered by the application", std::move(factory), std::move(own), true});
	view_->document.changeAppearance(); // panels of the type apply its new function at the next update
}

void Runtime::registerSurface(std::string name, SurfaceFactory factory, SurfaceOptions options) {
	view_->types.surfaces()->insert_or_assign(std::move(name), RegisteredSurface{std::move(factory), options});
}

void Runtime::setPlaceholderTypes(bool enabled) { view_->placeholderTypes = enabled; }

void Runtime::allowFileDialogs(bool allowed) { view_->fileDialogsAllowed = allowed; }

void Runtime::allowOtherWindows(bool allowed) { view_->otherWindowsAllowed = allowed; }

Window& Runtime::createWindow(Application& app) {
	const json& document = view_->versions.document();
	const json settings = document.contains("window") ? object(document["window"], "window") : json::object();

	for(const auto& [key, value] : settings.items()) {
		if(key != "title" && key != "width" && key != "height" && key != "minWidth" && key != "minHeight" &&
		   key != "menuBar" && key != "focusRing" && key != "icon" && key != "keyLabels")
			fail("window." + key, "unknown property");
	}
	if(settings.contains("keyLabels") && !knownKeyNotation(string(settings["keyLabels"], "window.keyLabels")))
		fail("window.keyLabels", R"(expected "platform", "mac", "pc" or "letters")");

	Window& window =
	    app.createWindow(settings.contains("title") ? string(settings["title"], "window.title") : "AffrescoUI",
		                 settings.contains("width") ? integer(settings["width"], "window.width") : 800,
		                 settings.contains("height") ? integer(settings["height"], "window.height") : 600);
	window.setMinSize(settings.contains("minWidth") ? integer(settings["minWidth"], "window.minWidth") : 0,
	                  settings.contains("minHeight") ? integer(settings["minHeight"], "window.minHeight") : 0);

	view_->looks.images().setExecutor(&app);  // decoded files arrive through the event loop from now on
	setExecutor(&app);                        // and so do the results of slow calls and of services
	view_->otherWindows.setApplication(&app); // the "windows" section opens its windows in it
	build(window);
	(void)view_->looks.images().finishPending(firstFrameImageWait); // the first frame shows the screen's images
	return window;
}

void Runtime::setImage(const std::string& name, const std::shared_ptr<const Bitmap>& bitmap) {
	view_->looks.images().setNamed(name, bitmap);
}

void Runtime::allowImageDirectory(const std::filesystem::path& directory) {
	view_->looks.images().allowDirectory(directory);
}

void Runtime::setAudio(std::shared_ptr<audio::Engine> engine) { view_->audio.setEngine(std::move(engine)); }

std::shared_ptr<audio::Engine> Runtime::audio() const { return view_->audio.engine(); }

bool Runtime::personPressing() const {
	return view_->personPressing() && !view_->asks.deciding(); // a reply handled during a press isn't the person's
}

void Runtime::setSpeech(std::shared_ptr<speech::Recogniser> recogniser) {
	view_->listening.setRecogniser(std::move(recogniser));
}

void Runtime::setAudioSource(const std::string& name, std::shared_ptr<audio::Source> source) {
	view_->audio.setSource(name, std::move(source));
}

void Runtime::allowAudioDirectory(const std::filesystem::path& directory) { view_->audio.allowDirectory(directory); }

void Runtime::waitForImages() { view_->looks.images().finishPending(); }

void Runtime::build(Window& window) {
	view_->window = &window;
	start(window);
	view_->events.connect(window);
}

Panel& Runtime::instantiate(std::string_view name, Panel& parent) {
	const json& document = view_->versions.document();
	const std::string key(name);
	if(!document.contains("templates") || !document["templates"].contains(key))
		throw DocumentError("AffrescoUI screen: unknown template '" + key + "'");
	return view_->reconciler.buildDetached(document["templates"][key], parent, "templates." + key);
}

void Runtime::onAction(std::string name, Action action) {
	DocumentRuntime::onAction(
	    std::move(name), [view = view_, action = std::move(action)](Sender& sender) { action(view->panelOf(sender)); });
}

void Runtime::onUnhandledAction(UnhandledAction fallback) {
	if(!fallback) return DocumentRuntime::onUnhandledAction({});
	DocumentRuntime::onUnhandledAction(
	    [view = view_, fallback = std::move(fallback)](const std::string& action, Sender& sender) {
		    fallback(action, view->panelOf(sender));
	    });
}

void Runtime::setNetwork(network::Network* network) {
	view_->audio.setNetwork(network); // the sounds' URLs
	DocumentRuntime::setNetwork(network);
}

void Runtime::setVerifyUpdates(bool on) noexcept { view_->verify.setOn(on); }

Window* Runtime::window() const noexcept { return view_->window; }

const UpdateStatistics& Runtime::lastUpdate() const noexcept { return view_->reconciler.statistics(); }

std::optional<std::span<const std::string>> Runtime::lastChanges() const noexcept { return view_->frame.lastChanges(); }

json Runtime::inspect(const Panel& panel) {
	const Panel* built = &panel;
	const Record* record = view_->reconciler.recordOf(built);
	for(; !record && built->parent(); record = view_->reconciler.recordOf(built)) built = built->parent();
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

json Runtime::source(std::string_view at) const { return sourceOf(*view_, at); }

json Runtime::picks() const { return view_->picks.current(); }

Handover& Runtime::handover() noexcept { return view_->handover; }

void Runtime::setFileOf(std::function<FileOf(std::string_view pointer)> fileOf) { view_->fileOf = std::move(fileOf); }

void Runtime::setWebOpener(std::function<bool(const std::string& url)> open) {
	view_->openWebAddress = std::move(open);
}

json Runtime::catalog() const { return format::catalog(*view_); }

json Runtime::schema() const { return format::schema(*view_); }

std::string Runtime::referenceTables(std::string_view markdown) const {
	return format::referenceTables(*view_, markdown);
}

Panel* Runtime::find(std::string_view id) noexcept {
	return view_->window ? view_->window->root().findById(id) : nullptr;
}

Color Runtime::resolveColor(const json& value) const { return view_->document.color(value, "color"); }

Color Runtime::color(std::string_view name) const { return view_->document.namedColor(name); }

std::shared_ptr<const Font> Runtime::font(std::string_view name) const {
	auto found = view_->looks.findFont(name);
	if(!found) throw DocumentError("AffrescoUI screen: unknown font '" + std::string(name) + "'");
	return found;
}

} // namespace affresco::format
