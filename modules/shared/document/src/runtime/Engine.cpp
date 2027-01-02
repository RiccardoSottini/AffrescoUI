/// @file
/// format::Engine: a document that runs, and what it answers where nothing shows it.

#include "Engine.hpp"
#include "Contributions.hpp"
#include "Settings.hpp"
#include "SketchRecords.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <string_view>
#include <system_error>

namespace affresco::format {

Engine::Engine(DocumentRuntime& runtime, VersionControl& vcs, std::filesystem::path baseDirectory)
    : owner(runtime), versions(vcs), unhandled([](const std::string& action, const Sender& sender) {
	      log(LogLevel::Warning,
		      "AffrescoUI screen: no handler for action '" + action + "' (from '" + sender.senderId() + "')");
      }),
      document(*this, std::move(baseDirectory)), scheduler(*this), runner(*this), programs(*this), models(*this),
      connections(*this), serviceCalls(*this), asks(*this), calls(*this) {
	addContributionVariables(*this);
	addSettingsVariables(*this);
	document.addVariable("services", [this] { // {name: {state, error, restarts, folder}} (RFC 0002)
		return serviceCalls.services() ? serviceCalls.services()->status() : json::object();
	});
	document.addVariable("connections", [this] { return connections.status(); }); // {name: {online, pending, ...}}
	document.addVariable("connection", [this] { return connections.servers().variable(); }); // {server: {state, ...}}
	document.addVariable("auth", [this] { // {name: {state, account, expires, ...}}: never a token
		return identity ? identity->status() : json::object();
	});
	connections.onStatus([this] {
		document.markVariableChanged("connections");
		requestStateUpdate();
	});
	document.addVariable("requests", [this] { return asks.list(); }); // the person's requests ("ask") and replies
	document.addVariable("peers", [this] {                            // [{author, role}]: who is connected
		if(mirror.on()) return mirror.peers();
		const json coordination = versions.coordination();
		return coordination.contains("peers") ? coordination["peers"] : json::array();
	});
	document.addVariable("runs", [this] { // [run]: the runs peers asked for, waiting or done, oldest first
		json runs = json::array();
		for(const RunRecord& run : runControl ? runControl->runs() : std::vector<RunRecord>())
			runs.push_back(toJson(run));
		return runs;
	});
	document.addVariable("runGrants", [this] { // [grant]: what "always" allowed, oldest first
		json grants = json::array();
		for(const Grant& grant : runControl ? runControl->grants() : std::vector<Grant>())
			grants.push_back(toJson(grant));
		return grants;
	});
	peersChanged = versions.onReviewChanged.connect([this] { proposalsChanged(); });
}

Engine::~Engine() { versions.onReviewChanged.disconnect(peersChanged); }

void Engine::report(const std::string& message) {
	log(LogLevel::Error, message);
	owner.onError(message);
}

void Engine::reportRefused(const std::string& message) {
	static constexpr std::array<std::string_view, 4> chosenByTheHost{
	    "the host allows", "the host gives this screen no network", "isn't a host this app may connect to",
	    "the host doesn't let this screen"};
	if(std::ranges::any_of(chosenByTheHost, [&](std::string_view part) { return message.contains(part); }))
		log(LogLevel::Info, message);
	else report(message);
}

double Engine::now() const noexcept { return loop ? loop->clock().seconds() : SteadyClock().seconds(); }

Sender* Engine::senderFor(Sender* sender) noexcept {
	if(standing(sender)) return sender;
	return loop ? &rootSender() : nullptr;
}

/* Updates */

void Engine::requestStateUpdate() { queueUpdate(); }

void Engine::requestReconcile(std::string_view reason) {
	document.requestUpdate(reason);
	queueUpdate();
}

void Engine::updateNow() { update(false, {}); }

void Engine::showAll(std::string_view reason) { update(true, reason); }

void Engine::queueUpdate() {
	if(queued_ || !loop) return;
	queued_ = true;
	scheduler.defer([this] {
		if(!queued_) return;
		try {
			update(false, {});
		} catch(const DocumentError& error) {
			report(error.what());
		}
	});
}

// As the interface's updates (Reconciler::update(), UpdateFrame), with no panel to walk
void Engine::update(bool full, std::string_view reason) {
	if(!loop) return;
	queued_ = false;
	const Mirror::UpdateScope mirrored(mirror); // first: it puts back what isn't this device's to write
	const DeviceWrites::UpdateScope fromDevices(deviceWrites);
	const auto start = std::chrono::steady_clock::now();
	const DocumentContext::BudgetScope budget(document);
	StateChanges changes = document.takeChanges();
	const std::string_view requested = document.takeFullReason();
	if(full) changes.addAll();
	const bool first = counters_.updates == 0;
	counters_ = {.updates = counters_.updates + 1, .milliseconds = counters_.milliseconds};
	if(changes.all) document.globalsChanged();
	document.hostValues().updateStarted();
	const std::string screen = document.screen();
	document.keepScreen(versions.document());
	if(document.screen() != screen) document.markGlobalChanged("screen");
	static_cast<void>(document.updateTheme());
	static_cast<void>(document.updateLocale());
	const StateChanges marked = document.takeChanges(); // they belong to this update
	if(marked.all) changes.addAll();
	for(const std::string& place : marked.paths) changes.add(place);
	counters_.full = changes.all;
	if(changes.all)
		counters_.fullReason = first ? "first" : full ? reason : requested.empty() ? "too many changes" : requested;
	tracker.update(changes);
	if(!handlersSuspended) watches.watch(rootSender());
	counters_.milliseconds =
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	owner.onUpdated();
}

/* What only an interface knows */

SharedScope Engine::localsOf(const Sender& sender) const {
	static_cast<void>(sender);
	return noVariables();
}

// NOLINTNEXTLINE(performance-unnecessary-value-param): an interface keeps it
std::uint64_t Engine::confirm(const Question& question, std::function<void(bool yes)> answered) {
	static_cast<void>(question);
	static_cast<void>(answered);
	return 0;
}

json Engine::nodeGeometry(std::string_view id) const {
	static_cast<void>(id);
	return nullptr;
}

json Engine::contextValue() {
	return {{"focus", nullptr}, {"focusPath", json::array()}, {"textInputFocus", false},
	        {"overlay", false}, {"chord", nullptr},           {"platform", platformName()}};
}

json Engine::lensItems(std::string_view address, std::string_view part, const Scope& locals, const std::string& where) {
	static_cast<void>(part);
	static_cast<void>(locals);
	fail(where, "nothing shows \"" + std::string(address) + "\" through a lens");
}

void Engine::writeLens(Sender& sender, const Scope& locals, const std::string& where) {
	static_cast<void>(sender);
	static_cast<void>(locals);
	fail(where, "nothing is shown through a lens");
}

std::function<void()> Engine::readLooks(const json& read, const NumberTable& numbers) {
	static_cast<void>(read);
	static_cast<void>(numbers);
	return {};
}

bool Engine::fileAllowed(const std::filesystem::path& file) const {
	std::error_code error;
	const std::filesystem::path folder = std::filesystem::weakly_canonical(document.baseDirectory(), error);
	if(error || folder.empty()) return false;
	const std::filesystem::path path = std::filesystem::weakly_canonical(file, error);
	return !error && std::ranges::mismatch(folder, path).in1 == folder.end();
}

const json* Engine::pickRecord(std::string_view id) const {
	static_cast<void>(id);
	return nullptr;
}

json Engine::pickRecords(std::span<const std::string> ids) const {
	static_cast<void>(ids);
	return json::array();
}

json Engine::landedOn(const json& sketch, std::span<const std::string> touches) { return landed(sketch, touches, {}); }

} // namespace affresco::format
