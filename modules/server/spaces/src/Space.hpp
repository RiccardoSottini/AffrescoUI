#pragma once

/// @file
/// One space: its records, its versions, the server its program runs on, its work and what it costs.

#include "Kept.hpp"
#include "Text.hpp"

#include <affresco/server/Server.hpp>
#include <affresco/server/Works.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace affresco::spaces {

inline constexpr const char* whoseName = "space/whose"; ///< Where a person's space keeps whose it is.

/// Whose a space is.
struct Whose {
	std::string key;             ///< What names it among all: `kitchen`, `my/ana`.
	std::string name;            ///< What its people call it: `kitchen`, `my`.
	std::string role;            ///< Their role in it: the server's own, or `me`.
	std::string person{};        ///< The one it is of, or "" for everyone of the role.
	std::string way{};           ///< How they signed in: where their roles come from.
	json names = json::object(); ///< What their sign-in named.

	/// Whether it is one person's. @return true if so.
	[[nodiscard]] bool alone() const noexcept { return !person.empty(); }
};

/// What a space's program is built with. @param whose Whose it is. @param shared The server it stands beside.
/// @param options What the spaces were handed. @param commit The version. @return It.
[[nodiscard]] Making makingOf(const Whose& whose, const server::Server& shared, const Options& options,
                              std::string commit);

/// What a space used of its hour.
struct Hour {
	std::int64_t number = 0;       ///< Which hour, since 1970.
	std::size_t runs = 0;          ///< Its runs.
	std::size_t changes = 0;       ///< The changes of its program asked for.
	std::int64_t microseconds = 0; ///< The server's time.
};

/// One space. It is only ever entered once at a time: what moves the shared server while it runs is seen to after.
class Space {
public:
	/// Opens it, and runs its newest version; `why()` says what keeps it from running.
	/// @param shared The server it stands beside. @param options What the spaces are handed. @param whose Whose it is.
	/// @param file Its database; empty: in memory. @param slot Its number among the spaces, 1 or more.
	/// @throws data::DataError If the database can't be opened.
	Space(server::Server& shared, const Options& options, Whose whose, const std::filesystem::path& file,
	      std::uint64_t slot);
	~Space();
	Space(const Space&) = delete;
	Space& operator=(const Space&) = delete;
	Space(Space&&) = delete;
	Space& operator=(Space&&) = delete;

	/// Whose it is. @return It.
	[[nodiscard]] const Whose& whose() const noexcept { return whose_; }
	/// Its versions; only if its database could be read (kept()). @return They, or nullptr.
	[[nodiscard]] Kept* kept() noexcept { return kept_.get(); }
	/// Why it doesn't run, its owner's switch aside. @return A sentence, or "".
	[[nodiscard]] const std::string& why() const noexcept { return why_; }
	/// What keeps a call from it now. @return The refusal, or std::nullopt.
	[[nodiscard]] std::optional<server::Refusal> stopped() const;
	/// What it costs. @return `{"records", "bytes", "runs", "ms", "failures", "waiting"}`: the runs and the time of
	/// this hour.
	[[nodiscard]] json cost();

	/// Runs a version's files in place of what runs, keeping nothing. @param files They.
	/// @param commit What names them. @throws server::ProgramError Or data::DataError: what ran still does.
	void run(const Files& files, const std::string& commit);
	/// Makes files its newest version, and runs them. @param version It. @throws As run().
	void change(Version version);
	/// Takes the app's own files, unless its people have changed theirs. @param files They.
	void seed(const Files& files);
	/// Switches it on or off: its watches end, and its work waits. @param on Whether it runs.
	void setOn(bool on);
	/// Keeps whose it is, for a server that starts again. @param whose `{"person", "way", "names"}`.
	void keepWhose(const json& whose);
	/// Counts a change asked for. @return false if the hour has had them all.
	[[nodiscard]] bool mayChange();

	/// Asks its server something, in its time. @param question It. @param runs Whether it is a run, which is counted.
	/// @return The answer, or why there is none.
	[[nodiscard]] server::Answer within(const std::function<server::Answer(server::Server&)>& question,
	                                    bool runs = false);
	/// Watches. @param viewer Who. @param request What. @param connection The connection. @param told Who is told.
	/// @param id Gets its number, which no other space's has. @return The answer.
	[[nodiscard]] server::Answer watch(const server::Viewer& viewer, const server::Request& request,
	                                   const std::string& connection, std::function<void(const server::Change&)> told,
	                                   std::uint64_t& id);
	/// Ends a watch. @param id Its number.
	void unwatch(std::uint64_t id);
	/// Ends a connection's watches. @param connection It.
	void leave(const std::string& connection);
	/// Whether somebody is offered a command. @param viewer Who, as in its program. @param command It. @return true if
	/// so.
	[[nodiscard]] bool offers(const server::Viewer& viewer, const std::string& command);
	/// Somebody as its program sees them. @param viewer One of its people. @return They.
	[[nodiscard]] server::Viewer inside(const server::Viewer& viewer) const;

	/// The shared server's records, grants or program have moved.
	void moved();
	/// Something happened: a message is left for each of its workers that hears it, if its people may.
	/// @param topic The topic. @param event Its fields. @param id Its id, or "".
	void told(const std::string& topic, const json& event, const std::string& id);
	/// Does some of what waits. @return Whether there is more to do now.
	bool turn();
	/// When there is work next. @return The time, in ms since 1970, or std::nullopt.
	[[nodiscard]] std::optional<std::int64_t> next();

private:
	class Ear;
	class Lent;
	struct Told;

	/// Whom its work runs as: its people, by what the shared server says of them now. @return They; no role: nobody.
	[[nodiscard]] server::Viewer acting() const;
	/// Somebody as the shared server is asked by this space: with no role but those that let them into it, since others
	/// wrote what it asks, and read what it keeps. @param viewer They. @return Them, with those roles.
	[[nodiscard]] server::Viewer asItsPeople(server::Viewer viewer) const;
	/// What it has used of this hour. @return It.
	Hour& hour();
	/// Whether the hour is used up. @return true if so.
	bool spent();
	/// Begins its server. @param program What it runs.
	void begin(std::shared_ptr<const server::Program> program);
	/// Ends its server and its watches. @param why What they are told.
	void end(const server::Refusal& why);
	/// Does something with its server, entered and timed. @param act It.
	void enter(const std::function<void()>& act);
	/// What moved() left for after a run.
	void catchUp();

	server::Server& shared_;                               ///< The server it stands beside.
	const Options& options_;                               ///< What the spaces are handed.
	Whose whose_;                                          ///< See whose().
	std::uint64_t slot_;                                   ///< What its watches' numbers start with.
	std::unique_ptr<data::Store> store_;                   ///< Its records.
	std::unique_ptr<Kept> kept_;                           ///< See kept().
	std::shared_ptr<Ear> ear_;                             ///< What its server says.
	std::shared_ptr<const server::Program> with_;          ///< The shared program it was built with.
	std::unique_ptr<server::Server> server_;               ///< It, running; or none.
	std::unique_ptr<server::Works> works_;                 ///< Its work.
	std::map<std::uint64_t, std::shared_ptr<Told>> tolds_; ///< Who watches, by the number in its own server.
	std::string why_;                                      ///< See why().
	Hour hour_{};                                          ///< See hour().
	int entered_ = 0;                                      ///< Whether its server runs something now.
	bool moved_ = false;                                   ///< Whether moved() came meanwhile.
	bool stale_ = false; ///< Whether what its watches read of the shared server may have changed.
};

} // namespace affresco::spaces
