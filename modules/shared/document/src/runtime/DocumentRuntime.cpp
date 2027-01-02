/// @file
/// format::DocumentRuntime: a document that runs, forwarding to the engine's subsystems (Engine.hpp).

#include "affresco/document/DocumentRuntime.hpp"

#include "ComposedVersions.hpp"
#include "Engine.hpp"
#include "ProgramConsole.hpp"

#include <utility>

namespace affresco::format {

DocumentRuntime::DocumentRuntime(VersionControl& versions) : composed_(std::make_unique<ComposedVersions>(versions)) {}

DocumentRuntime::DocumentRuntime(VersionControl& versions, std::filesystem::path baseDirectory)
    : DocumentRuntime(versions) {
	use(std::make_unique<Engine>(*this, *composed_, std::move(baseDirectory)));
}

// NOLINTNEXTLINE(bugprone-exception-escape): only throws if memory runs out, which ends the program anyway
DocumentRuntime::~DocumentRuntime() { close(); }

void DocumentRuntime::use(std::unique_ptr<Engine> engine) {
	engine_ = std::move(engine);
	console_ = std::make_unique<RuntimeConsole>(*engine_);
	engine_->programs.load();
	engine_->document.readDerived();
	composed_->setObserver(engine_.get());
}

// NOLINTNEXTLINE(bugprone-exception-escape): only throws if memory runs out, which ends the program anyway
void DocumentRuntime::close() {
	if(!engine_) return;
	setRunControl(nullptr); // the run control outlives the runtime and would call into it
	composed_->setObserver(nullptr);
	engine_->programs.dismissQuestion(); // and so would the answer to a question it asked
	engine_->scheduler.cancelAll();      // and its timers and deferred tasks would run on freed memory
	engine_->calls.cancelAll();          // and what slow calls return would reach it
	engine_->serviceCalls.cancelAll();   // and so would what services return
	if(engine_->identity) engine_->identity->onStatus(nullptr); // and so would a sign-in
	console_.reset();
	engine_.reset();
}

VersionControl& DocumentRuntime::composed() const noexcept { return *composed_; }

void DocumentRuntime::start(Loop& loop) {
	Engine& engine = *engine_;
	engine.loop = &loop;
	engine.serviceCalls.load(); // the grants are in place by now
	engine.showAll("first");

	// "onLoad": once, after the first update
	const json& document = engine.versions.document();
	if(document.contains("onLoad"))
		engine.scheduler.defer(
		    engine.runner.later(document["onLoad"], engine.rootSender(), {{"type", "load"}}, noVariables(), "onLoad"));
}

void DocumentRuntime::onAction(std::string name, Action action) {
	engine_->nativeActions.insert_or_assign(std::move(name), std::move(action));
}

void DocumentRuntime::onUnhandledAction(UnhandledAction fallback) { engine_->unhandled = std::move(fallback); }

Shapes& DocumentRuntime::shapes() noexcept { return engine_->shapes; }

void DocumentRuntime::setPlaceholderCalls(bool enabled) { engine_->placeholderCalls = enabled; }

void DocumentRuntime::onCall(std::string name, Call call) {
	engine_->nativeCalls.insert_or_assign(std::move(name), std::move(call));
}

void DocumentRuntime::onAsyncCall(std::string name, AsyncCall call) {
	engine_->asyncCalls.insert_or_assign(std::move(name), std::move(call));
}

void DocumentRuntime::setExecutor(Executor* executor) noexcept {
	engine_->calls.setExecutor(executor);
	engine_->serviceCalls.setExecutor(executor);
}

void DocumentRuntime::setServices(services::Services* services) {
	engine_->serviceCalls.setServices(services);
	engine_->document.markVariableChanged("services");
	engine_->requestStateUpdate();
}

void DocumentRuntime::setNetwork(network::Network* network) {
	engine_->connections.setNetwork(network);
	engine_->document.markVariableChanged("connections");
	engine_->requestStateUpdate();
}

void DocumentRuntime::setServerAddress(std::string address) {
	engine_->connections.setServerAddress(std::move(address));
}

void DocumentRuntime::setLocale(std::string tag) {
	engine_->document.setHostLocale(std::move(tag));
	engine_->document.markGlobalChanged("locale"); // the locale is chosen again, and a new one updates everything
	engine_->requestStateUpdate();
}

void DocumentRuntime::setIdentity(identity::Identity* identity) {
	if(engine_->identity) engine_->identity->onStatus(nullptr);
	engine_->identity = identity;
	if(identity)
		identity->onStatus([engine = engine_.get()] {
			engine->document.markVariableChanged("auth");
			engine->connections.authChanged();
			engine->document.markVariableChanged("connections");
			engine->requestStateUpdate();
		});
	engine_->connections.declareSignIns();
	engine_->connections.servers().identityChanged();
	engine_->document.markVariableChanged("auth");
	engine_->document.markVariableChanged("connections");
	engine_->requestStateUpdate();
}

void DocumentRuntime::setModel(std::string name, std::shared_ptr<DataModel> model) {
	engine_->models.set(std::move(name), std::move(model));
}

void DocumentRuntime::setDataStore(data::Store* store, const json* oldState) {
	engine_->data.setStore(store, oldState);
}

data::Store& DocumentRuntime::dataStore() noexcept { return engine_->data.mainStore(); }

json DocumentRuntime::dataValue() {
	const json* value = engine_->data.variable();
	return value ? *value : json::object();
}

void DocumentRuntime::setDataAuthor(std::string author) { engine_->data.setAuthor(std::move(author)); }

void DocumentRuntime::allowDataDirectory(const std::filesystem::path& directory) {
	engine_->data.allowDirectory(directory);
}

void DocumentRuntime::runAction(std::string_view name, Sender& sender, const json& event) {
	const SharedScope locals = engine_->localsOf(sender);
	engine_->runner.handle(json(std::string(name)), sender, event, *locals, "runAction");
}

void DocumentRuntime::runAction(std::string_view name, const json& event) {
	runAction(name, engine_->rootSender(), event);
}

void DocumentRuntime::runHostAction(std::string_view name, Sender& sender, const json& event) {
	++engine_->hostRunning;
	try {
		runAction(name, sender, event);
	} catch(...) {
		--engine_->hostRunning;
		throw;
	}
	--engine_->hostRunning;
}

void DocumentRuntime::runOnce(const json& steps, const std::string& commit) {
	const std::string where = "commit " + commit.substr(0, 7) + ".run";
	const json event = {{"type", "run"}, {"commit", commit}};
	if(!engine_->loop) {
		engine_->runner.handle(steps, engine_->rootSender(), event, *noVariables(), where);
		return;
	}
	engine_->scheduler.defer([engine = engine_.get(), alive = std::weak_ptr<bool>(engine_->alive), steps = steps,
	                          event = event, where = where] {
		if(!alive.lock() || !engine->loop) return;
		engine->runner.handle(steps, engine->rootSender(), event, *noVariables(), where);
	});
}

void DocumentRuntime::setHandlersSuspended(bool suspended) noexcept { engine_->handlersSuspended = suspended; }

bool DocumentRuntime::hasAction(std::string_view name) const {
	const json& document = engine_->versions.document();
	return (document.contains("actions") && document["actions"].contains(std::string(name))) ||
	       engine_->programs.defines(name);
}

bool DocumentRuntime::receiveReply(const json& reply) { return engine_->asks.receive(reply); }

ProgramConsole& DocumentRuntime::console() noexcept { return *console_; }

Mirror& DocumentRuntime::mirror() noexcept { return engine_->mirror; }

DeviceWrites& DocumentRuntime::deviceWrites() noexcept { return engine_->deviceWrites; }

void DocumentRuntime::allowReview(bool allowed) { engine_->mirror.allowReview(allowed); }

/* Commands as tools */

void DocumentRuntime::setRunControl(RunControl* control) {
	Engine& engine = this->engine();
	if(engine.runControl) engine.runControl->onChanged.disconnect(engine.runsChanged);
	engine.runsChanged = 0;
	engine.runControl = control;
	if(control) engine.runsChanged = control->onChanged.connect([&engine] { engine.proposalsChanged(); });
	engine.document.globalsChanged(); // the "runs" and "runGrants" variables
	engine.requestReconcile();
}

json DocumentRuntime::commandList() const { return engine().commandCatalog.list(); }

std::optional<json> DocumentRuntime::command(std::string_view name) const { return engine().commandCatalog.find(name); }

CommandReach DocumentRuntime::commandReach(std::string_view name) const { return engine().commandCatalog.reach(name); }

std::optional<std::string> DocumentRuntime::checkCommandArguments(std::string_view name, json& arguments) const {
	return engine().commandCatalog.checkArguments(name, arguments);
}

CommandOutcome DocumentRuntime::runCommandAs(const CommandRun& run) { return engine().commandRuns.run(run); }

CommandOutcome DocumentRuntime::undoCommandRun(int run) { return engine().commandRuns.undo(run); }

} // namespace affresco::format
