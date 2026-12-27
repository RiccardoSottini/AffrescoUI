/// @file
/// affresco::Screen::Impl: how the screen's modules are put together, its "persist" state file and its peers.

#include "ScreenImpl.hpp"
#include "StateFile.hpp"
#include "Reads.hpp"
#include "DeviceMarks.hpp"
#include "DeviceWrites.hpp"
#include "features/FeaturesService.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/net/SignIn.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <sstream>

namespace affresco {

Screen::Impl::Impl(json document, std::filesystem::path baseDirectory)
    : screenFolder(baseDirectory), repository(rules, std::move(document)),
      runtime(repository, std::move(baseDirectory)) {
	runtime.setRunControl(&runs);
	// A commit's "run" steps (a merged proposal's), once, on the live screen; a restore or a revert carries none
	repository.onCommit.connect([this](const CommitInfo& commit) {
		if(commit.run.is_array() && !commit.run.empty() && !images.rendering()) runtime.runOnce(commit.run, commit.id);
	});
	runtime.onEvent.connect([this](const json& event) {
		if(images.rendering()) return; // from a proposal drawn for a picture: it didn't happen
		broadcast(event);
		events(event.dump());
	});
	runtime.onError.connect([this](const std::string& message) {
		broadcast({{"type", "error"}, {"message", message}, {"revision", repository.head().number}});
	});
	runtime.onSend.connect([this](const std::string& name, const json& message) { send(name, message); });
	runtime.onConnect.connect([this](const std::string& name) {
		if(const auto it = channels.find(name); it != channels.end()) {
			if(!it->second.socket && !it->second.remote) open(it->second);
		} else {
			runtime.onError("AffrescoUI screen: connect: no channel '" + name + "' in \"channels\"");
		}
	});
	runtime.onUpdated.connect([this] { save(); });
	runtime.onAsk.connect([this](const json& request) { askAgents(request); });
	runtime.setFileOf([this](std::string_view pointer) {
		const std::string owner = sources.ownerOf(pointer);
		return format::FileOf{detail::shownName(owner, entryFile, screenFolder),
		                      detail::sharedFile(owner, screenFolder)};
	});
	runtime.setWebOpener([](const std::string& url) { return net::openWebAddress(url); }); // after the person's yes
	repairs.onMessage.connect([this](const json& message) {
		for(const auto& peer : peers) sendRepairs(*peer, message);
	});
	rules.setServices(&services);
	rules.setData(&runtime.dataStore()); // a change to the models dry-runs on a copy of the records first
	runtime.setServices(&services);
	services.add(detail::makeFeaturesProvider(features, repository, alive));

	socketDirectory = Screen::defaultSocketDirectory();
}

void Screen::Impl::askAgents(const json& request) {
	if(images.rendering()) return;
	if(askHome) return askHome(request);
	if(request.value("type", "") != "request") { // a cancel: for whoever is connected
		broadcast(request);
		return;
	}
	if(peers.empty()) {
		(void)takeReply({{"request", request["id"]}, {"error", "no agent is connected"}});
		return;
	}
	// One agent answers: the last connected (an MCP server the person started wins over the host's own); every other
	// peer, a client, still sees it
	const auto agent = std::ranges::find_if(peers.rbegin(), peers.rend(),
	                                        [](const auto& peer) { return peer->session->author() == "agent"; });
	json withoutPicks = request; // a peer limited to parts of the document doesn't learn where the person pointed
	withoutPicks.erase("picks");
	for(const auto& peer : peers)
		if(agent == peers.rend() || peer->session->author() != "agent" || peer == *agent)
			peer->session->send(repository.readable(peer->session->author()) ? withoutPicks : request);
}

bool Screen::Impl::takeReply(const json& reply) { return (answered && answered(reply)) || runtime.receiveReply(reply); }

Screen::Impl::~Impl() {
	*alive = false;
	servers.clear();
	peerServers.clear();
	if(Window* window = runtime.window()) // the reconnect timers point at the screen
		for(const auto& [name, channel] : channels)
			if(channel.retry) window->cancelTimer(channel.retry);
	channels.clear();
}

void Screen::Impl::warnOfFindings() const {
	for(const std::string& finding : rules.findings(repository.document(), repository.state()))
		affresco::log(LogLevel::Warning, "AffrescoUI screen: " + finding);
}

/* Persistence */

const Screen::Impl::PersistedPaths& Screen::Impl::currentPersistedPaths() const {
	static const json none = json::array(); // a document without "persist" persists nothing
	const json& document = repository.document();
	const auto found = document.find("persist");
	const json& list = found == document.end() ? none : *found;
	if(list == persistedPaths.list) return persistedPaths; // the same list: no parse, no allocation
	PersistedPaths paths{.list = list, .pointers = {}, .keys = {}};
	for(const json& path : list) {
		std::string pointer;
		const std::string rest = path.get<std::string>().substr(6); // after "state."
		for(std::size_t start = 0; start <= rest.size();) {
			const std::size_t dot = std::min(rest.find('.', start), rest.size());
			pointer += "/" + rest.substr(start, dot - start);
			start = dot + 1;
		}
		paths.pointers.emplace_back(pointer);
		paths.keys.push_back(paths.pointers.back().to_string());
	}
	persistedPaths = std::move(paths); // only once all of it was read: a list that throws is read again next time
	return persistedPaths;
}

const std::vector<json::json_pointer>& Screen::Impl::persisted() const { return currentPersistedPaths().pointers; }

namespace {

/// Where a state file keeps which of its places another device wrote (DeviceMarks): no place's key, which start with
/// '/'.
constexpr auto marksKey = "~devices";

} // namespace

json Screen::Impl::persistedState() {
	json result = json::object();
	const PersistedPaths& paths = currentPersistedPaths();
	for(std::size_t index = 0; index < paths.pointers.size(); ++index)
		if(repository.state().contains(paths.pointers[index]))
			result[paths.keys[index]] = repository.state()[paths.pointers[index]];
	if(paths.pointers.empty()) return result;
	leaveOutStart(result);
	if(json marks = runtime.deviceWrites().marks().stateMarks(); !marks.is_null()) result[marksKey] = std::move(marks);
	return result;
}

namespace {

/// Reads a whole file at its size, in one buffer: the bytes a stream copied through `rdbuf()` would give (the
/// same text mode), without its copies.
/// @param file The file.
/// @return Its text; empty when it can't be opened.
std::string readWhole(const std::filesystem::path& file) {
	std::ifstream in(file);
	std::string text;
	if(!in) return text;
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(file, error);
	if(!error && size > 0) {
		text.resize(static_cast<std::size_t>(size));
		in.read(text.data(), static_cast<std::streamsize>(text.size()));
		text.resize(static_cast<std::size_t>(in.gcount())); // fewer in text mode on Windows, or if it shrank
	}
	if(in) text.append(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); // if it grew
	return text;
}

} // namespace

void Screen::Impl::load() {
	if(persisted().empty()) return;
	json file;
	try {
		file = parseUntrusted(readWhole(stateFile));
		// NOLINTNEXTLINE(bugprone-empty-catch): the screen keeps its own state, as the comment below says
	} catch(const std::exception&) { // json::parse_error, or DocumentError if it nests too deeply
	                                 // Not a state file this screen wrote: the screen keeps its own state, as before
	}
	json rejected = json::object();
	if(file.is_object())
		for(const auto& pointer : persisted()) {
			const std::string key = pointer.to_string();
			if(!file.contains(key)) continue;
			if(std::optional<std::string> problem = persistedMismatch(pointer, file[key])) {
				rejected[key] = {{"value", file[key]}, {"problem", std::move(*problem)}};
				continue; // the document's own value stays: the side file keeps this one
			}
			repository.state()[pointer] = file[key];
		}
	if(file.is_object() && file.contains(marksKey)) runtime.deviceWrites().marks().addMarks(file[marksKey]);
	if(!rejected.empty()) keepRejected(rejected);
	saved = persistedState();
}

void Screen::Impl::save() {
	if(stateFile.empty()) return; // no state file: a screen from fromString()
	const std::vector<std::string>& keys = currentPersistedPaths().keys;
	if(keys.empty()) return;
	if(!saveDue) { // only when a persisted place, or a place around or inside one, changed
		const auto changes = runtime.lastChanges();
		if(changes && std::ranges::none_of(*changes, [&keys](const std::string& changed) {
			   return std::ranges::any_of(
			       keys, [&changed](const std::string& key) { return format::overlaps(key, changed); });
		   }))
			return;
	}
	saveDue = true;
	if(images.rendering()) return;           // a proposal's state, shown only for a picture
	if(repository.previewedCommit()) return; // a past version's persist list and state, saved when it ends
	json now = persistedState();
	saveDue = false;
	if(now == saved) return;
	std::error_code error;
	std::filesystem::create_directories(stateFile.parent_path(), error);
	if(!detail::writeStateFile(stateFile, now.dump(2) + '\n')) {
		std::ostringstream message; // a path prints quoted, as it always has
		message << "AffrescoUI screen: could not write " << stateFile;
		affresco::log(LogLevel::Error, message.str());
		saveDue = true; // tried again after the next update
		return;
	}
	saved = std::move(now);
}

/* Peers */

void Screen::Impl::broadcast(const json& message, const Peer* except) {
	std::string line; // written once, for the first peer it goes to: every peer gets the same bytes
	for(const auto& peer : peers) {
		if(peer.get() == except) continue;
		if(line.empty()) line = channel::Session::lineOf(message);
		peer->session->sendText(line);
	}
}

void Screen::Impl::sendRepairs(const Peer& peer, json message) const {
	if(repository.readable(peer.session->author())) {
		if(message.contains("repair"))
			for(const char* key : {"revisions", "proof", "failed"}) message["repair"].erase(key);
		if(message.contains("changeSets"))
			for(json& row : message["changeSets"]) row.erase("reason");
	}
	peer.session->send(message);
}

Screen::Impl::Peer& Screen::Impl::add(Channel& channel, std::unique_ptr<Channel> owned, std::string author) {
	auto peer = std::make_unique<Peer>();
	peer->owned = std::move(owned);
	peer->channel = &channel;
	peer->session = std::make_unique<channel::Session>(
	    channel, repository, std::move(author), [this] { return runtime.catalog(); }, &images);
	peer->session->setFileChanges([this](const json& request) { return fileChanges(request); });
	peer->session->setPicks([this] { return runtime.picks(); });
	peer->session->setSource([this](const std::string& at) { return runtime.source(at); });
	peer->session->setCollections([this] { return collectionsForPeers(); });
	// getDocument's "form": the one the window's size picks, the person's pin aside; for a document with forms only
	peer->session->setForm([this] { return runtime.forms().empty() ? std::string() : runtime.formBySize(); });
	peer->session->setCommands(commandsAllowed ? &commands : nullptr);
	peer->session->setUsage([this](bool clear) -> std::optional<json> {
		if(!runtime.usage.enabled()) return std::nullopt;
		if(clear) runtime.usage.clear();
		return runtime.usage.summary(repository.document(), format::Usage::now());
	});

	// A request in plain words from one peer (e.g. the user's client) is for the others (e.g. an AI agent)
	peer->session->onRelay.connect([this, sender = peer.get()](const json& message) {
		if(message.value("type", std::string()) == "repair")
			return repairs.handle(message, [this, sender](const json& answer) { sendRepairs(*sender, answer); });
		if(message.value("type", std::string()) == "reply" && takeReply(message)) return; // the screen's
		if(peers.size() < 2) {
			sender->session->send({{"type", "error"},
			                       {"message", "nobody else is connected to receive this " +
			                                       message.value("type", std::string("message"))},
			                       {"id", message.value("id", json())}});
			return;
		}
		broadcast(message, sender);
	});
	if(const std::optional<json> open = repairs.openRequest()) sendRepairs(*peer, *open);
	peers.push_back(std::move(peer));
	return *peers.back();
}

void Screen::Impl::adopt(Executor& mainThread, std::unique_ptr<Channel> connection, std::string name) {
	Channel& channel = *connection;
	Peer& peer = add(channel, std::move(connection), std::move(name));
	channel.onClosed.connect([this, &mainThread, peer = &peer] {
		mainThread.post([this, peer, guard = alive] {
			if(*guard) remove(peer);
		});
	});
}

void Screen::Impl::remove(const Peer* peer) {
	std::erase_if(peers, [peer](const auto& p) { return p.get() == peer; });
}

} // namespace affresco
