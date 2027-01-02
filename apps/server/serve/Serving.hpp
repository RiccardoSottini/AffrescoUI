#pragma once

/// @file
/// A server program served: its store, its home, its sign-in, its telemetry and its listener, joined. What answers it
/// (a binding) or works for it (its workers) is a Part, joined to them in one place.

#include "Infrastructure.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/evidence/Recorder.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>
#include <affresco/live/Binding.hpp>
#include <affresco/server/Home.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/server/Watched.hpp>
#include <affresco/signin/SignIn.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace affresco::serving {

/// An app's server, as its files say it.
struct ServerApp {
	std::filesystem::path folder;                   ///< The app's folder.
	std::string id;                                 ///< Its id.
	std::shared_ptr<const server::Program> program; ///< Its server.
};
/// Reads an app's server. @param given The app's folder, or its `app.lisp`. @return It.
/// @throws server::ProgramError With every error of its program.
/// @throws std::runtime_error If it has no server, or can't be read.
[[nodiscard]] ServerApp readApp(const std::filesystem::path& given);

/// What the parts of a server give each other. A part that gives something joins before those that take it.
struct Links {
	std::map<std::string, live::Verb> verbs{}; ///< Verbs besides the engine's, for every binding that takes more.
};

/// What is running, for a part to join. Everything in it outlives the part.
struct Running {
	const Infrastructure& infrastructure;           ///< Where it runs.
	std::shared_ptr<const server::Program> program; ///< The program it begins with.
	server::Home& home;                             ///< The server's thread: calls go here.
	data::Store& store;                             ///< The records: only from a job of the home.
	server::Watched& watched;               ///< Who hears of messages left: before the first call only, or from a job.
	std::shared_ptr<signin::SignIn> signIn; ///< Who is who.
	telemetry::Telemetry& telemetry;        ///< Where to say things.
	std::function<std::int64_t()> clock;    ///< The time its calls see: what is due is due by it.
	http::Router& routes;                   ///< Gets the part's routes.
	/// The bindings that are served, by their names in `:serve`: what `/.well-known/affrescoui` lists.
	json& bindings;
	Links& links;                 ///< What the parts give each other.
	std::filesystem::path folder; ///< The app's folder; empty for one that has none.
};

/// Something that answers a server's callers, or works for it: a binding, the work engine.
class Part {
public:
	Part() = default;
	virtual ~Part() = default;
	Part(const Part&) = delete;
	Part& operator=(const Part&) = delete;
	Part(Part&&) = delete;
	Part& operator=(Part&&) = delete;
	/// Joins: adds its routes, begins its threads. Before the first request. @param running What is there.
	virtual void join(Running& running) = 0;
	/// The server is stopping, and still answers: tells whoever watches to go elsewhere, takes no new work.
	virtual void stopping() {}
	/// Waits until what it had begun is done, after stopping(). @param most The longest wait.
	/// @return Whether it was in time.
	virtual bool settle(std::chrono::milliseconds most) {
		(void)most;
		return true;
	}
};

/// The live binding, if `:serve` names it (`{:live "/live"}`). @return It.
[[nodiscard]] std::unique_ptr<Part> liveBinding();
/// The HTTP and GraphQL bindings, if `:serve` names them (`{:http "/api" :graphql "/graphql"}`), and the program's own
/// routes. @return They.
[[nodiscard]] std::unique_ptr<Part> httpBinding();
/// The program's work: its workers, workflows and jobs, and its topics told to whoever watches them. It runs on a
/// thread of its own, with a server and a connection to the store of its own, so a call to another system that takes
/// long holds nobody who asks. @return It.
[[nodiscard]] std::unique_ptr<Part> work();
/// People's own programs beside the server's (modules/server/spaces), if the app has a folder `spaces/` or its
/// `:spaces` says whose people may each have one. Their records are beside the store (spacesFolder()). Joined before
/// the live binding, which takes `space` with it. @return It.
[[nodiscard]] std::unique_ptr<Part> spacesBeside();
/// Where the spaces of a server are kept. @param store The file of its records: `osteria.sqlite`.
/// @return The folder: `osteria.spaces`; empty for a store in memory.
[[nodiscard]] std::filesystem::path spacesFolder(const std::filesystem::path& store);
/// The parts a server has when nobody says which. @return They.
[[nodiscard]] std::vector<std::unique_ptr<Part>> usualParts();

/// How an app is served.
struct Options {
	Infrastructure infrastructure{}; ///< Where it runs.
	json given =
	    nullptr;       ///< Records to begin with, `{model: [record]}`: put in a store that has none of these models'.
	bool lines = true; ///< Whether log lines go to standard output.
	signin::Options signIn{};              ///< How long sessions last.
	http::Limits limits{};                 ///< What the listener takes; a message's size is the program's `:bodyKb`.
	std::function<std::int64_t()> clock{}; ///< The time its calls see, in ms since 1970; empty for the real one.
};

/// A server that runs, until it is destroyed.
class Serving {
public:
	/// Starts it: when this returns, it answers.
	/// @param app The app. @param options How. @param parts What answers it and works for it.
	/// @throws std::exception If its records can't follow it, or the address can't be listened on.
	Serving(const ServerApp& app, Options options, std::vector<std::unique_ptr<Part>> parts = usualParts());
	/// Stops it, politely if stop() was called before.
	~Serving();
	Serving(const Serving&) = delete;
	Serving& operator=(const Serving&) = delete;
	Serving(Serving&&) = delete;
	Serving& operator=(Serving&&) = delete;

	/// The address to open it at. @return It.
	[[nodiscard]] std::string url() const;
	/// Its port. @return It.
	[[nodiscard]] std::uint16_t port() const;
	/// Who is who. @return It.
	[[nodiscard]] signin::SignIn& signIn() noexcept { return *signIn_; }
	/// The server's thread. @return It.
	[[nodiscard]] server::Home& home() noexcept { return *home_; }
	/// What it says of itself. @return It.
	[[nodiscard]] telemetry::Telemetry& telemetry() noexcept { return telemetry_; }
	/// Stops politely (RFC 0009 section 12.4): it is no longer ready, its watchers are told to move, the runs under way
	/// are finished, and what is known of them is written. @return Whether all of it was in time (`:drain`).
	bool stop();

private:
	/// Makes the server, on its thread. @param app The app. @param given Options::given.
	/// @param clock Options::clock. @return It.
	std::unique_ptr<server::Server> made(const ServerApp& app, const json& given,
	                                     const std::function<std::int64_t()>& clock);
	/// Records what is asked of the server (Infrastructure::recordCalls). Without a file to keep it in, it says so, and
	/// the server serves all the same. @param environment What the server is handed. @param commit The program's.
	/// @return It, watched.
	server::Environment recorded(server::Environment environment, const std::string& commit);
	/// Forgets, once a minute, the recorded calls past their time, and says if some couldn't be kept: from a job.
	/// @param now The time, in ms since 1970.
	void tidyCalls(std::int64_t now);
	/// Looks for the value of each secret the program names (Infrastructure::everySecret). @param program The program.
	/// @throws std::runtime_error If one is missing and none may be. It holds the name.
	void lookForSecrets(const server::Program& program);
	/// Adds the engine's own routes. @param program The program. @param routes Gets them.
	void addRoutes(const server::Program& program, http::Router& routes);
	/// Writes telemetry every few seconds, until it is over.
	void flushing();

	Infrastructure infrastructure_;            ///< Where it runs.
	telemetry::Telemetry telemetry_;           ///< What it says of itself.
	std::shared_ptr<server::Watched> watched_; ///< Its calls, watched: the home's thread only.
	std::unique_ptr<data::Store> store_;       ///< Its records: the home's thread only.
	std::unique_ptr<evidence::Runs> calls_;    ///< Its recorded calls, or none: the home's thread only.
	std::unique_ptr<evidence::Recorder> recorder_; ///< What records them, or none: the home's thread only.
	std::int64_t callsTidied_ = 0;                 ///< When tidyCalls() last did: the home's thread only.
	std::size_t callsFailed_ = 0;                  ///< How many calls it has said weren't kept: the home's thread only.
	std::unique_ptr<server::Home> home_;       ///< The server.
	std::shared_ptr<signin::SignIn> signIn_;   ///< Who is who.
	json bindings_ = json::object();           ///< See Running::bindings.
	Links links_;                              ///< See Running::links.
	std::vector<std::unique_ptr<Part>> parts_; ///< What answers it and works for it.
	std::atomic<bool> stopping_{false};        ///< It takes no more.
	std::unique_ptr<http::Server> listener_;   ///< The address.
	std::mutex mutex_;                         ///< Guards over_.
	std::condition_variable ended_;            ///< over_ changed.
	bool over_ = false;                        ///< Nothing more is written.
	std::thread flusher_;                      ///< See flushing().
};

} // namespace affresco::serving
