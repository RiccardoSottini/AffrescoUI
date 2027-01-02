#pragma once

/// @file
/// A server program served: its store, its home, its sign-in, its telemetry and its listener, joined. What answers it
/// (a binding) or works for it (its workers) is a Part, joined to them in one place.

#include "Infrastructure.hpp"
#include "Neighbours.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/evidence/Recorder.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>
#include <affresco/live/Binding.hpp>
#include <affresco/server/Home.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/server/Watched.hpp>
#include <affresco/signin/SignIn.hpp>
#include <affresco/telemetry/TableSink.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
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
	json clients = json::object();                  ///< Its clients' documents by name, versioned with the server.
	/// Whom each client is for (`:for`), by its name.
	std::map<std::string, std::vector<std::string>, std::less<>> audiences{};
};
/// Reads an app's server. @param given The app's folder, or its `app.lisp`. @return It.
/// @throws server::ProgramError With every error of its program.
/// @throws std::runtime_error If it has no server, or can't be read.
[[nodiscard]] ServerApp readApp(const std::filesystem::path& given);

/// Writes a message for someone who is signed in, with the client they said they use; std::nullopt for none.
using Written = std::function<std::optional<json>(const server::Viewer& viewer, const std::string& client)>;

/// Answers a query every server has for whoever keeps it (server::Program::ownQueries()), from a job of the home.
using Own = std::function<json(const server::Program& program, const json& arguments, const server::Viewer& viewer)>;

/// What the parts of a server give each other. A part that gives something joins before those that take it.
struct Links {
	std::map<std::string, live::Verb> verbs{}; ///< Verbs besides the engine's, for every binding that takes more.
	/// Tells those who are connected something nobody asked for, from a job of the home; empty if nobody can be told.
	std::function<void(const Written& written)> tell{};
	/// Told by a binding with no `hello` what a caller asks for, as a contract names it (`queries.menu`), from a job of
	/// the home; may be empty.
	std::function<void(const server::Viewer& viewer, const std::string& item)> used{};
	/// The `program` of a version of the app, by its commit, from a job of the home; empty: no history is kept.
	std::function<std::optional<json>(const std::string& commit)> programAt{};
	/// Answers the queries every server has for whoever keeps it, by their names; one that isn't here is refused.
	std::map<std::string, Own> own{};
	/// The versions the models had at an earlier commit (live::Options::versions); may be empty.
	std::function<std::shared_ptr<const std::map<std::string, int>>(const std::string& commit)> versions{};
	decltype(live::Options::knowsUses) knowsUses{}; ///< Whether a client's list of uses is known; may be empty.
	decltype(live::Options::takesUses) takesUses{}; ///< Takes one; may be empty.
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
	/// Runs another program from now on (RFC 0009 section 10.6), from a job of the home: its records follow it, its
	/// watches are asked again, and every part goes on with it. It throws, and nothing has changed, if one can't.
	std::function<void(server::Server& server, std::shared_ptr<const server::Program> program)> change;
	Links& links;                 ///< What the parts give each other.
	std::filesystem::path folder; ///< The app's folder; empty for one that has none.
	/// What the server wrote of itself, to read: a connection of its own to the store's file, else the one in memory.
	std::shared_ptr<telemetry::Table> table;
	Neighbours* neighbours = nullptr; ///< The other processes on the store, or nullptr where it is this one's alone.
	/// How long a message is held without a sign of life: what a process that hung, and isn't gone, keeps to itself.
	std::chrono::milliseconds holds{60'000};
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
	/// Adds its routes again, for another program: the router takes the place of the one join() was given.
	/// @param program The program. @param routes Gets them. @throws std::exception If the program can't be served so.
	virtual void routes(const std::shared_ptr<const server::Program>& program, http::Router& routes) {
		(void)program;
		(void)routes;
	}
	/// Puts off what touches the records while the program changes, from a job of the home. @param most The longest
	/// wait. @return Whether nothing of it is under way now.
	virtual bool pause(std::chrono::milliseconds most) {
		(void)most;
		return true;
	}
	/// Goes on after pause(), from the same job. @param program What runs now: another program, or, when the change was
	/// refused, the one that ran.
	virtual void resume(const std::shared_ptr<const server::Program>& program) { (void)program; }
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
/// The program for the agents people use, over the Model Context Protocol, if `:serve` names it (`{:mcp "/mcp"}`):
/// joined after what it takes, asking() and changing(). @return It.
[[nodiscard]] std::unique_ptr<Part> agentsBinding();
/// The app asked in words, if `:ask` says who answers and the infrastructure provides them (modules/server/ask): the
/// verb `ask`, and `POST /api/ask`. Joined before the bindings, and after what takes proposals. @return It.
[[nodiscard]] std::unique_ptr<Part> asking();
/// The program's work: its workers, workflows and jobs, and its topics told to whoever watches them. It runs on a
/// thread of its own, with a server and a connection to the store of its own, so a call to another system that takes
/// long holds nobody who asks. @return It.
[[nodiscard]] std::unique_ptr<Part> work();
/// What the infrastructure promises of it (`:objectives`): looked at every two seconds, and said when one breaks, in
/// the log and to those who listen to the program's topic `objectiveBroken`, `:fields {:rule (string) :says (string)}`.
/// @return It.
[[nodiscard]] std::unique_ptr<Part> objectives();
/// The app changed while it runs: `propose`, `review` and `decide` (modules/server/change). Its history is beside the
/// store, and what it says is what runs (on a store that several processes share it changes nothing, and says so): @p
/// app gets the program of its newest version. Joined before the bindings.
/// @param app The app. @param infrastructure Where it runs.
/// @return It. @throws DocumentError If the history is damaged.
[[nodiscard]] std::unique_ptr<Part> changing(ServerApp& app, const Infrastructure& infrastructure);
/// Takes a public key as a person's: with its other half, on their own device, they sign what they decide. A server
/// that runs reads it at the next message.
/// @param infrastructure Where the app runs. @param person Their id. @param key `ed25519:` and 64 hex digits.
/// @return Why it isn't taken, or std::nullopt.
[[nodiscard]] std::optional<std::string> giveKey(const Infrastructure& infrastructure, const std::string& person,
                                                 const std::string& key);
/// Forgets one. @param infrastructure Where the app runs. @param person Whose. @param key It. @return false if it isn't
/// there.
[[nodiscard]] bool takeKeyBack(const Infrastructure& infrastructure, const std::string& person, const std::string& key);
/// The people's public keys. @param infrastructure Where the app runs. @return `{person: [key]}`.
[[nodiscard]] json keysOf(const Infrastructure& infrastructure);
/// People's own programs beside the server's (modules/server/spaces), if the app has a folder `spaces/` or its
/// `:spaces` says whose people may each have one. Their records are beside the store (spacesFolder()); on one that
/// several processes share they are refused by name, and the server says so as it starts. Joined before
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
	/// How it stays beside the others on a shared store. Its work is held four times as long as it is (Running::holds).
	Staying staying{};
};

/// A server that runs, until it is destroyed.
class Serving {
public:
	static constexpr std::chrono::seconds flushEvery{2}; ///< How often telemetry is written.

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
	/// See Running::change. @param server The server. @param program The program.
	void change(server::Server& server, const std::shared_ptr<const server::Program>& program);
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

	Infrastructure infrastructure_;                ///< Where it runs.
	telemetry::Telemetry telemetry_;               ///< What it says of itself.
	std::shared_ptr<server::Watched> watched_;     ///< Its calls, watched: the home's thread only.
	std::unique_ptr<data::Store> store_;           ///< Its records: the home's thread only.
	std::unique_ptr<evidence::Runs> calls_;        ///< Its recorded calls, or none: the home's thread only.
	std::unique_ptr<evidence::Recorder> recorder_; ///< What records them, or none: the home's thread only.
	std::int64_t callsTidied_ = 0;                 ///< When tidyCalls() last did: the home's thread only.
	std::size_t callsFailed_ = 0;                  ///< How many calls it has said weren't kept: the home's thread only.
	std::unique_ptr<Neighbours> neighbours_;       ///< The other processes on the store, or none.
	std::unique_ptr<server::Home> home_;           ///< The server.
	std::shared_ptr<signin::SignIn> signIn_;       ///< Who is who.
	json bindings_ = json::object();               ///< See Running::bindings.
	std::shared_ptr<const server::Program> program_; ///< What runs: the home's thread only.
	Links links_;                                    ///< See Running::links.
	std::vector<std::unique_ptr<Part>> parts_;       ///< What answers it and works for it.
	std::atomic<bool> stopping_{false};              ///< It takes no more.
	std::unique_ptr<http::Server> listener_;         ///< The address.
	std::mutex mutex_;                               ///< Guards over_.
	std::condition_variable ended_;                  ///< over_ changed.
	bool over_ = false;                              ///< Nothing more is written.
	std::thread flusher_;                            ///< See flushing().
};

} // namespace affresco::serving
