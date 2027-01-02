/// @file
/// affresco::DeviceMirror: the connection to an app's home, and the screen opened from it. What changes on either side
/// is in MirrorChanges.cpp.

#include "MirrorState.hpp"

#include "Mirror.hpp"

#include "affresco/core/Assets.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/format/Devices.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace affresco {

using namespace devices;

DeviceMirror::DeviceMirror(std::unique_ptr<Channel> channel, Opened onOpened, std::filesystem::path shared)
    : state_(std::make_shared<State>(*this, std::move(onOpened), std::move(shared))) {
	state_->connect(std::move(channel));
}

DeviceMirror::~DeviceMirror() = default;

Screen* DeviceMirror::screen() noexcept { return state_->opened ? state_->screen.get() : nullptr; }

std::string DeviceMirror::appName() const { return state_->app; }

void DeviceMirror::reconnect(std::unique_ptr<Channel> channel) { state_->connect(std::move(channel)); }

/* The connection */

void DeviceMirror::State::connect(std::unique_ptr<Channel> next) {
	takeBack();
	ready = false;
	taken = 0;
	inbox.clear();
	expected = fetching = false;
	parts = Assembler(maxMessageBytes);
	last = std::exchange(channel, std::move(next));
	line = std::make_shared<int>(0);
	const std::weak_ptr<int> here = line;
	const std::weak_ptr<State> self = weak_from_this();
	channel->onMessage.connect([self, here](const std::string& text) {
		const std::shared_ptr<State> state = self.lock();
		if(state && !here.expired()) state->receive(text);
	});
	channel->onClosed.connect([self, here] {
		const std::shared_ptr<State> state = self.lock();
		if(state && !here.expired()) state->closed();
	});
	json hello = {{"type", "hello"},
	              {"protocol", protocolVersion},
	              {"mirror", token},
	              {"can", json::array({canContinue, canShowPart})}};
	if(opened && !stale) hello["known"] = {{"home", home}, {"head", head}, {"seq", seq}, {"part", part.has_value()}};
	send(hello);
}

void DeviceMirror::State::closed() {
	line.reset();
	ready = false;
	takeBack();
	owner.onClosed();
}

void DeviceMirror::State::receive(const std::string& text) {
	try {
		std::optional<json> message = parts.take(text);
		if(!message) return;
		if(textOf(*message, "type") == "file") {
			std::optional<std::string> piece;
			if(message->contains("data")) piece = decodeBase64(textOf(*message, "data"), FileLimits::chunkBytes);
			fetching = false;
			files.take(textOf(*message, "sha256"), numberOf(*message, "offset"), piece);
			if(fetch()) return;
		} else {
			inbox.push_back(std::move(*message));
		}
		proceed();
	} catch(const std::exception& error) {
		fail(error.what());
	}
}

void DeviceMirror::State::proceed() {
	if(std::exchange(taking, true)) return; // a message that led here goes on with the rest itself
	const std::weak_ptr<int> here = line;
	try {
		while(!inbox.empty() && !here.expired()) {
			if(!take(inbox.front())) break;
			if(here.expired()) break; // it led to another channel, or to none
			inbox.pop_front();
			expected = false;
			send({{"type", "got"}, {"count", ++taken}});
		}
	} catch(...) {
		taking = false;
		throw;
	}
	taking = false;
}

bool DeviceMirror::State::take(const json& message) {
	if(!std::exchange(expected, true)) static_cast<void>(files.expect(member(message, "files")));
	if(files.next()) {
		if(message.contains("files")) fetch();
		return false;
	}
	const std::string type = textOf(message, "type");
	if(type == "snapshot") {
		make(message);
	} else if(type == "bye") {
		fail(textOf(message, "reason"));
	} else if(type == "show") {
		show(message);
	} else if(type == "continue") {
		goOn(message);
	} else if(impl) { // else of a screen that couldn't be made
		takeOfApp(type, message);
	}
	return true;
}

void DeviceMirror::State::takeOfApp(std::string_view type, const json& message) {
	if(type == "records") {
		collectRecords();
		replicate(textOf(message, "collection"), member(message, "put"), json(), member(message, "first") == true);
	} else if(type == "ready") {
		open();
	} else if(type == "resumed") {
		ready = true;
		flush();
	} else if(type == "changes") {
		if(!stale) apply(message);
	} else if(type == "reply") {
		answer(message);
	} else if(type == "proposal") {
		decided(message);
	}
}

bool DeviceMirror::State::fetch() {
	const auto next = files.next();
	if(!next) return false;
	if(std::exchange(fetching, true)) return true;
	send({{"type", "file"}, {"sha256", next->first}, {"offset", next->second}});
	return true;
}

void DeviceMirror::State::send(const json& message) const {
	if(channel && line) sendMessage(*channel, message);
}

void DeviceMirror::State::fail(const std::string& reason) {
	affresco::log(LogLevel::Warning, "AffrescoUI devices: " + reason);
	line.reset();
	ready = false;
	inbox.clear();
	owner.onFailed(reason);
}

void DeviceMirror::State::again(const std::string& reason) {
	affresco::log(LogLevel::Info, "AffrescoUI devices: the app is asked for again: " + reason);
	if(std::exchange(stale, true)) return;
	dropWaiting();
	send(json::object({{"type", "again"}}));
}

/* The screen */

namespace {

/// Takes out of a state what the app's features keep there: composing the app refuses a state that already has a
/// feature's name.
/// @param document The app's document.
/// @param state Its state.
/// @return What was taken, by feature.
json takeFeatureStates(const json& document, json& state) {
	json taken = json::object();
	const auto features = document.find("features");
	if(features == document.end() || !features->is_object() || !state.is_object()) return taken;
	for(const auto& [name, record] : features->items())
		if(const auto found = state.find(name); found != state.end()) {
			taken[name] = std::move(*found);
			state.erase(found);
		}
	return taken;
}

} // namespace

void DeviceMirror::State::make(const json& message) {
	if(numberOf(message, "protocol") != static_cast<std::uint64_t>(protocolVersion))
		throw DocumentError("this app and this device are of different versions: update the older one");
	dropWaiting();
	ready = opened = stale = landing = false;
	homeContinues = can(message, canContinue);
	seeking.reset();
	pinned.reset(); // the next screen's forms are its own
	json state = member(message, "state");
	if(home == textOf(message, "home") && head == textOf(message, "head")) keepOwn(state);
	home = textOf(message, "home");
	head = textOf(message, "head");
	app = textOf(message, "app");
	seq = numberOf(message, "seq");
	json document = member(message, "document");
	const json ofFeatures = takeFeatureStates(document, state);
	document["state"] = std::move(state);
	impl = nullptr;
	screen.reset();
	try {
		screen = std::make_unique<Screen>(Screen::fromString(document.dump(), files.appFolder()));
	} catch(const std::exception& error) {
		if(member(message, "limited") != true) throw;
		throw DocumentError(std::string("the app's rules keep a part it needs from this device: ") + error.what());
	}
	impl = screen->impl_.get();
	impl->repository.state().update(ofFeatures);
	confine(*screen);
	screen->setLocale(textOf(message, "locale"));
	for(const AssetInfo& asset : impl->repository.assets())
		if(auto bytes = files.asset(asset.sha256)) static_cast<void>(impl->repository.keepBytes(std::move(*bytes)));

	const std::weak_ptr<State> self = weak_from_this();
	impl->repository.follow(
	    [self](const json& revision) {
		    const std::shared_ptr<State> open = self.lock();
		    return open ? open->forward(revision) : RevisionResult{RevisionStatus::Rejected, 0, {}, 0, "closed"};
	    },
	    member(message, "authors"));
	shared = format::sharedPlaces(impl->repository.document());
	values = json::object();
	for(const std::string& root : shared)
		if(const json* value = valueAt(impl->repository.state(), root)) put(values, {root, *value});
	shown = values;
	impl->runtime.mirror().set({shared,
	                            [self](const format::MirroredWrites& writes) {
		                            if(const std::shared_ptr<State> open = self.lock()) open->wrote(writes);
	                            },
	                            [self](const std::string& notice) {
		                            if(const std::shared_ptr<State> open = self.lock()) open->owner.onNotice(notice);
	                            }});
	impl->runtime.mirror().setPeers(member(message, "agents"));
	data::Store& store = impl->runtime.mirror().records();
	store.setIdPrefix(randomName().substr(0, 12) + "-");
	recordsAt = store.changes();
}

void DeviceMirror::State::keepOwn(json& state) const {
	if(!impl || !state.is_object()) return;
	for(const auto& [key, value] : impl->repository.state().items()) {
		const auto begins = state.find(key);
		if(begins == state.end() || key.find_first_of("/~") != std::string::npos)
			continue; // a place writes it otherwise
		const std::string place = "/" + key;
		if(std::ranges::none_of(shared, [&](const std::string& root) { return isWithin(root, place); }))
			*begins = value;
	}
}

void DeviceMirror::State::confine(Screen& made) {
	made.allowChannels(false);
	made.allowFileDialogs(false);
	made.allowOtherWindows(false);
	made.allowCommandRuns(false);
	made.allowImageDirectory(files.root());
	impl->runtime.allowAudioDirectory(files.root());
	impl->runtime.setServices(nullptr);
	const std::weak_ptr<State> self = weak_from_this();
	impl->askHome = [self](const json& request) {
		if(const std::shared_ptr<State> state = self.lock()) state->ask(request);
	};
	impl->runtime.onUpdated.connect([self] {
		const std::shared_ptr<State> state = self.lock();
		if(!state || !state->impl) return;
		state->collectRecords();
		state->flush();
		if(state->seeking) state->findPart();
	});
	impl->runtime.onAloneGone.connect([self] {
		if(const std::shared_ptr<State> state = self.lock(); state && state->part) state->findPart();
	});
}

void DeviceMirror::State::open() {
	opened = true;
	try {
		if(onOpened) onOpened(*screen);
	} catch(const std::exception& error) {
		opened = false;
		impl = nullptr;
		fail(error.what());
		return;
	}
	ready = true;
	flush();
	if(part) findPart();
	if(!going.is_null()) goOn(std::exchange(going, nullptr));
}

RevisionResult DeviceMirror::State::forward(const json& revision) {
	RevisionResult result{RevisionStatus::Rejected, 0, {}, 0, {}};
	json sending = {{"message", textOf(revision, "message")}, {"patch", member(revision, "patch")}};
	if(revision.contains("assets")) sending["assets"] = revision["assets"];
	if(!ready) {
		result.error = "the computer this app is open on isn't connected: try again when it is";
	} else if(!sending["patch"].is_array()) {
		result.error = "this change can't be made from this device";
	} else if(sending.dump(-1, ' ', false, json::error_handler_t::replace).size() > HomeLimits::revisionBytes) {
		result.error = "this change is too large to send from this device";
	} else {
		send({{"type", "change"}, {"n", ++edits}, {"head", head}, {"revision", std::move(sending)}});
		result.status = RevisionStatus::Proposed;
		result.revision = impl->repository.head().number;
		return result;
	}
	owner.onNotice(result.error);
	return result;
}

void DeviceMirror::State::decided(const json& message) {
	const std::string status = textOf(message, "status");
	const std::string error = textOf(message, "error");
	if(status == "proposed") owner.onNotice("Your change waits for approval on the computer this app is open on.");
	else if(status == "accepted" || status == "applied") owner.onNotice("Your change was accepted.");
	else owner.onNotice("Your change wasn't accepted" + (error.empty() ? std::string(".") : ": " + error));
}

void DeviceMirror::State::ask(const json& request) {
	const bool asks = textOf(request, "type") == "request";
	if(!asks) {
		send({{"type", "cancel"}, {"request", member(request, "request")}});
		return;
	}
	const char* problem = !ready                            ? "the computer this app is open on isn't connected"
	                      : request.contains("attachments") ? "files can't be sent from this device yet"
	                                                        : nullptr;
	if(problem) {
		static_cast<void>(impl->runtime.receiveReply({{"request", member(request, "id")}, {"error", problem}}));
		return;
	}
	json message = {{"type", "ask"}, {"id", member(request, "id")}, {"text", member(request, "text")}};
	for(const char* detail : {"options", "picks"})
		if(request.contains(detail)) message[detail] = request[detail];
	asking.push_back(textOf(request, "id"));
	send(message);
}

void DeviceMirror::State::answer(const json& reply) {
	if(member(reply, "done") != false) std::erase(asking, textOf(reply, "request"));
	static_cast<void>(impl->runtime.receiveReply(reply));
}

} // namespace affresco
