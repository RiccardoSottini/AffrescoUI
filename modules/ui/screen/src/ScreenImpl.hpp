#pragma once

#include "ScreenSources.hpp"

/// @file
/// affresco::Screen::Impl, the screen's modules and peers, shared by the files that make up affresco::Screen.

#include "affresco/Screen.hpp"
#include "commands/ScreenCommands.hpp"
#include "pictures/OffscreenImages.hpp"

#include "affresco/channel/Session.hpp"
#include "affresco/channel/Sockets.hpp"
#include "affresco/data/Store.hpp"
#include "affresco/format/Rules.hpp"
#include "affresco/format/Runtime.hpp"
#include "affresco/net/EditorServer.hpp"
#include "affresco/net/RemotePeers.hpp"
#include "affresco/vcs/ChangeSetRepair.hpp"
#include "affresco/vcs/Repository.hpp"
#include "affresco/vcs/Runs.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace detail {

/// The executor of the Screen's network: it forwards to the Screen's current executor, which the host may set
/// after the network is made. What is posted before that waits: a server on the same computer may answer while the
/// screen is still being read. Threads: post() from any, set() from the main thread.
class RelayExecutor final : public Executor {
public:
	/// Forwards a task to the current executor. Before the first one it is kept for it; once that one is gone, dropped.
	/// @param task The task.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		if(target_) target_->post(std::move(task));
		else if(!given_) early_.push_back(std::move(task));
	}
	/// Sets the executor tasks go to, and gives it those that waited for one.
	/// @param target The executor, or nullptr.
	void set(Executor* target) noexcept {
		const std::scoped_lock lock(mutex_);
		target_ = target;
		if(!target_) return;
		given_ = true;
		for(std::function<void()>& task : std::exchange(early_, {})) target_->post(std::move(task));
	}

private:
	std::mutex mutex_;                         ///< Guards the rest.
	Executor* target_ = nullptr;               ///< See set().
	bool given_ = false;                       ///< An executor was set once.
	std::vector<std::function<void()>> early_; ///< What was posted before.
};

} // namespace detail

/// The modules and the peers.
///
/// Declaration order is construction order: the services, the rules, then the repository that uses them, then the
/// runtime and the peers that use the repository (destroyed the other way round; servers stop before their peers go,
/// and the runtime lets go of the services before they end).
struct Screen::Impl {
	/// A program connected to the screen.
	struct Peer {
		std::unique_ptr<Channel> owned;            ///< Its channel, if it came through a socket.
		Channel* channel = nullptr;                ///< Its channel.
		std::unique_ptr<channel::Session> session; ///< Its protocol session.
	};

	/// A channel the file declares: a program the screen talks to over a local socket, or a remote peer.
	struct DeclaredChannel {
		std::string name;                               ///< Its name in the file: actions "<name>:<type>".
		std::filesystem::path path;                     ///< The socket.
		double reconnectMs = 0.0;                       ///< Wait before connecting again (0: never).
		std::unique_ptr<channel::SocketChannel> socket; ///< While connected.
		std::uint64_t retry = 0;                        ///< The reconnect timer, if waiting.
		std::string url;                 ///< A remote peer's ws:// or wss:// address instead of the socket, or "".
		std::string token;               ///< The token for url, from the host (never from the document).
		std::unique_ptr<Channel> remote; ///< While connected to url.
		std::string refused;             ///< Why the socket may not be connected (confineChannels()), or "".
		bool closedRun = false;          ///< "<name>:closed" ran since it last opened (or was first tried): not again.
	};

	format::Features features;                           ///< Catalogues and publishers (RFC 0004); outlives the rest.
	std::optional<format::AppManifest> app;              ///< The app it was loaded from (Screen::fromApp()).
	detail::SourceMap sources;                           ///< Which file each entry came from (fileChanges()).
	std::string entryFile = "screen";                    ///< The screen's own file's name (fileChanges()).
	std::filesystem::path screenFolder;                  ///< Where relative paths are resolved from.
	services::ServiceRegistry services;                  ///< What "services" may use (RFC 0002).
	detail::RelayExecutor relay;                         ///< The network's executor.
	std::unique_ptr<net::Client> network;                ///< See Screen::network(); outlives the runtime.
	std::unique_ptr<net::SignIn> signIn;                 ///< The connections' "auth"; outlives the runtime.
	std::shared_ptr<audio::Engine> audio;                ///< See Screen::audio(); posts to relay.
	std::unique_ptr<data::Store> store;                  ///< The records' file (setDataFile()); outlives the runtime.
	format::Rules rules;                                 ///< The format's rules.
	vcs::Repository repository;                          ///< Document, state, history, review.
	vcs::ChangeSetRepairs repairs{repository, "screen"}; ///< Installed change sets and their repairs.
	vcs::Runs runs{repository, rules};                   ///< Who may run the commands as peers; outlives the runtime.
	format::Runtime runtime;                             ///< Panels and actions.
	detail::OffscreenImages images{repository, runtime}; ///< Pictures for peers ("render").
	detail::ScreenCommands commands{runtime, runs, repository, images}; ///< The commands as tools for peers.
	std::vector<std::unique_ptr<Peer>> peers;                           ///< Connected programs.
	std::vector<std::unique_ptr<channel::SocketServer>> servers;        ///< From listen().
	std::vector<std::unique_ptr<net::PeerServer>> peerServers;          ///< From listenWebSocket().
	std::unique_ptr<net::EditorServer> editor; ///< From listenEditor(); after the runtime, so it stops first.
	Signal<const std::string&> events;         ///< "emit" events, as JSON text.
	/// Takes a reply to a request of another device (DeviceHome), and says whether it was one; empty without devices.
	std::function<bool(const json& reply)> answered;
	/// Where requests to the assistant go instead of the agents: the app's home (DeviceMirror); empty for a home.
	std::function<void(const json& request)> askHome;
	std::shared_ptr<bool> alive = std::make_shared<bool>(true); ///< Guards removals still queued after destruction.

	Executor* executor = nullptr;                    ///< For channels (set by startChannels()).
	std::filesystem::path socketDirectory;           ///< Where relative channel sockets are.
	bool channelsAllowed = true;                     ///< Screen::allowChannels().
	bool commandsAllowed = true;                     ///< Screen::allowCommandRuns().
	bool channelsConfined = false;                   ///< Screen::confineChannels().
	std::map<std::string, DeclaredChannel> channels; ///< From "channels".
	std::filesystem::path stateFile;                 ///< Where "persist" paths are kept.
	json saved;                                      ///< What was last loaded or written there.
	bool saveDue = false; ///< A change wasn't saved yet (a write failed, or came while a picture was drawn).

	/// The language an app started in for who opened it (Screen::preferLocale()): in the state, but not their choice.
	struct LanguageStart {
		json::json_pointer place; ///< Where the state has it.
		json value;               ///< It.
	};
	std::optional<LanguageStart> languageStart; ///< Until they choose another.

	/// The document's "persist" list read once: kept until the document's list differs, so save(), which runs
	/// after every update, doesn't parse it each time.
	struct PersistedPaths {
		json list;                                ///< The "persist" list they were built from (null before the first).
		std::vector<json::json_pointer> pointers; ///< See persisted().
		std::vector<std::string> keys;            ///< Each pointer as text, as the state file and changes name it.
	};
	mutable PersistedPaths persistedPaths; ///< Filled by currentPersistedPaths(); mutable as a cache of the document.

	/// Builds the modules and forwards runtime events and errors to every peer.
	/// @param document The screen.
	/// @param baseDirectory Where relative paths are resolved from.
	/// @throws DocumentError If the screen is invalid.
	Impl(json document, std::filesystem::path baseDirectory);

	/// A change as a reviewer reads it (Screen::fileChanges()).
	/// @param request What to show.
	/// @return The change, file by file.
	/// @throws DocumentError If there is no such proposal or commit.
	[[nodiscard]] json fileChanges(const json& request) const;
	/// What each list of the screen holds, as getDocument's "collections" gives it to peers: at most 64 collections,
	/// each `{address, count, kind, fields: [{name, type}], roles, group, record, lens}`, from the shapes the runtime
	/// infers now and the lens the person sees it through. Names, and the outer rows' titles as a group's labels, each
	/// at most 256 bytes; never the items' values.
	/// @return The list.
	[[nodiscard]] json collectionsForPeers() const;

	Impl(const Impl&) = delete;            ///< Callbacks hold `this`: it never copies.
	Impl& operator=(const Impl&) = delete; ///< Callbacks hold `this`: it never copies.
	Impl(Impl&&) = delete;                 ///< Callbacks hold `this`: it never moves (the Screen moves its pointer).
	Impl& operator=(Impl&&) = delete;      ///< Callbacks hold `this`: it never moves.

	/// Stops the servers and the reconnect timers before the peers and modules go.
	~Impl();

	/// Logs what the screen refers to but doesn't define, as warnings: the screen still opens. Called when it
	/// is first built, once the application has registered its actions.
	void warnOfFindings() const;

	/* Channels (ScreenChannels.cpp) */

	/// Runs a channel's action if the file has it ("host:committed" for a "committed" message on "host").
	/// @param action The action.
	/// @param event Its event.
	void run(const std::string& action, const json& event);

	/// Runs a declared channel's "<name>:closed", once per closing: when it was open, or on the first try, and
	/// not on every failed retry after (an app with no host would run it every few seconds for nothing).
	/// @param channel The channel.
	/// @param message Why, for the event.
	void closed(DeclaredChannel& channel, const std::string& message);

	/// Connects a declared channel; on failure runs "<name>:closed" (closed()) and tries again later if it
	/// should (never when it is refused).
	/// @param channel The channel.
	void open(DeclaredChannel& channel);

	/// Sets where a channel the file declares connects: its peer address, or its socket in the socket directory,
	/// or why it is refused (Screen::allowChannels(), Screen::confineChannels()).
	/// @param channel The channel.
	/// @param address Its "socket".
	void place(DeclaredChannel& channel, const std::string& address) const;

	/// Connects a declared channel to its socket or remote peer; on failure runs "<name>:closed".
	/// @param channel The channel, with no connection.
	/// @return Whether it connected.
	bool tryConnect(DeclaredChannel& channel);

	/// Runs a newly connected channel's actions: "<name>:open" now, "<name>:<type>" for each message, and
	/// "<name>:closed" (then a reconnect, if it should) when it closes.
	/// @param channel The channel, connected.
	void watch(DeclaredChannel& channel);

	/// Schedules a reconnect, if the channel has "reconnect".
	/// @param channel The channel.
	void retry(DeclaredChannel& channel);

	/// Sends a message on a declared channel ("send" steps); if it isn't connected, runs "<name>:error".
	/// @param name The channel.
	/// @param message The message.
	void send(const std::string& name, const json& message);

	/* Persistence */

	/// The "persist" paths as JSON Pointers into the state: "state.habits" is "/habits".
	/// @return The pointers, valid until the document's "persist" list changes.
	[[nodiscard]] const std::vector<json::json_pointer>& persisted() const;

	/// The "persist" paths, rebuilt only when the document's list differs from the one they were built from.
	/// @return The paths, valid until the document's "persist" list changes.
	[[nodiscard]] const PersistedPaths& currentPersistedPaths() const;

	/// The persisted part of the live state.
	/// @return {pointer: value}.
	json persistedState();

	/// Has the place that chooses the app's language start as one (ScreenLanguage.cpp), unless it was chosen before.
	/// @param tag The language, checked.
	void startIn(const std::string& tag);
	/// Whether the state file has a value for a place.
	/// @param place The place.
	/// @return true if so.
	[[nodiscard]] bool chosenBefore(const json::json_pointer& place) const;
	/// Takes the language the app only started in out of what is kept.
	/// @param kept persistedState()'s value.
	void leaveOutStart(json& kept);

	/// Reads the state file into the live state (the paths it has).
	void load();

	/// Writes the persisted part of the state if it changed since it was loaded or last written.
	void save();

	/// Why a value kept on disk no longer fits the document's "stateTypes" (ScreenData.cpp).
	/// @param pointer Its place in the state.
	/// @param value The value.
	/// @return The problem, or std::nullopt if it fits (or has no declared type).
	[[nodiscard]] std::optional<std::string> persistedMismatch(const json::json_pointer& pointer,
	                                                           const json& value) const;

	/// Keeps the values kept on disk that no longer fit in `<name>.state.rejected.json`, beside the state
	/// file, so none is lost: the screen opens with its defaults for them (ScreenData.cpp).
	/// @param rejected `{pointer: {"value", "problem"}}`.
	void keepRejected(const json& rejected) const;

	/* Peers */

	/// Sends a message to every peer.
	/// @param message The message.
	/// @param except A peer to skip (may be nullptr).
	void broadcast(const json& message, const Peer* except = nullptr);

	/// Passes on what the person asks the agents from inside the app ("ask" steps): one agent answers, the last
	/// connected; a cancel goes to everyone.
	/// @param request The request or the cancel.
	void askAgents(const json& request);

	/// Takes a reply to a request made here, or on a device the app is open on.
	/// @param reply The reply.
	/// @return Whether it answers one.
	bool takeReply(const json& reply);

	/// Sends a peer a message about change set repairs. One whose data rules let it read only some paths gets it
	/// without the revisions, proof and failures, which can show the values hidden from it.
	/// @param peer The peer.
	/// @param message A repair request, or the repairs' status.
	void sendRepairs(const Peer& peer, json message) const;

	/// Adds a peer and relays its "request"/"reply" messages to the others.
	/// @param channel Its channel.
	/// @param owned Its channel, if the screen owns it (may be null).
	/// @param author The name it is authored as.
	/// @return The peer.
	Peer& add(Channel& channel, std::unique_ptr<Channel> owned, std::string author);

	/// Adds a peer whose channel the screen owns, and removes it once its channel closes.
	/// @param mainThread Runs the removal after the signal that says so has finished.
	/// @param connection The channel.
	/// @param name The name it is authored as.
	void adopt(Executor& mainThread, std::unique_ptr<Channel> connection, std::string name);

	/// Removes a peer that went away.
	/// @param peer The peer.
	void remove(const Peer* peer);
};

} // namespace affresco
