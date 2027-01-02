#pragma once

/// @file
/// People's own programs on a server (README.md, RFC 0009 section 11). A space is a small server program with records
/// of its own, beside the program everyone shares: `kitchen/addPrep` names a command of the kitchen's. It runs as its
/// people and never as more: what it reads and does of the shared server goes through that server's one entry point, as
/// whoever asks.

#include <affresco/server/Answer.hpp>
#include <affresco/server/Beside.hpp>
#include <affresco/server/Grants.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::spaces {

/// What the spaces of one server may use of it. They hold for each space, but the first.
struct Limits {
	std::size_t spaces = 256;                  ///< The spaces there may be.
	std::size_t programBytes = 64U << 10U;     ///< Its files together.
	std::size_t files = 32;                    ///< Its files.
	std::size_t versions = 100;                ///< The versions of its program kept; the oldest go first.
	std::size_t changesPerHour = 60;           ///< The changes of its program, asked for by anyone.
	std::size_t records = 10000;               ///< Its records, of all its models.
	std::size_t recordBytes = 16U << 10U;      ///< One record, as JSON.
	std::uintmax_t fileBytes = 64ULL << 20ULL; ///< Its database, the journal in it.
	std::size_t runsPerHour = 2000;            ///< Its runs, those of its work among them.
	std::int64_t msPerHour = 60'000;           ///< The server's time it takes: answers, watches and work.
	std::int64_t runMs = 100;                  ///< One call's time, if the server's own limit isn't lower.
	std::size_t waiting = 1000;                ///< The messages waiting for its workers.
	std::size_t turn = 8;                      ///< The messages one turn sees to.
};

/// What spaces are handed.
struct Options {
	/// The app's `spaces/`: a folder there, named as a role of the server, holds the program that the people of that
	/// role start with. Only the roles with a folder, and those of `teams`, have a space together. Empty: none.
	std::filesystem::path folder{};
	std::set<std::string> teams{}; ///< Roles that may have a space together with no folder: they begin it.
	std::set<std::string> alone{}; ///< Roles whose people may each have a space of their own, called `my`.
	std::filesystem::path kept{};  ///< Where the records and the programs are kept, a file each; empty: in memory.
	std::function<std::int64_t()> clock;       ///< The time, in ms since 1970. Required.
	std::function<std::string()> ids;          ///< A new unguessable text. Required.
	std::function<std::int64_t()> stopwatch{}; ///< Real time in microseconds; none: no time is counted.
	std::shared_ptr<server::Grants> grants{};  ///< The server's own (Environment::grants).
	std::function<void()> wake{};              ///< Asks for a turn() soon. It never waits, and doesn't call back.
	Limits limits{};                           ///< What they may use.
};

/// The spaces beside one server. Called on that server's thread, as the server is.
class Spaces final : public server::Beside {
public:
	/// Opens them: those of the folder, and those kept. One whose program can't run is there, says why, and answers
	/// nothing. @param shared The server; outlives them. @param options What they are handed.
	/// @throws std::runtime_error If where they are kept can't be used.
	Spaces(server::Server& shared, Options options);
	~Spaces() override;
	Spaces(const Spaces&) = delete;
	Spaces& operator=(const Spaces&) = delete;
	Spaces(Spaces&&) = delete;
	Spaces& operator=(Spaces&&) = delete;

	[[nodiscard]] server::Answer call(server::Server& server, const server::Viewer& viewer,
	                                  const server::Request& request) override;
	[[nodiscard]] server::Answer watch(server::Server& server, const server::Viewer& viewer,
	                                   const server::Request& request, const std::string& connection,
	                                   std::function<void(const server::Change&)> told, std::uint64_t& id) override;
	[[nodiscard]] server::Answer undo(server::Server& server, const server::Viewer& viewer, const std::string& token,
	                                  const std::string& key) override;
	[[nodiscard]] bool offers(server::Server& server, const server::Viewer& viewer,
	                          const std::string& command) override;
	void unwatch(std::uint64_t id) override;
	void leave(const std::string& connection) override;
	void told(server::Server& server, const std::string& topic, const json& event, const std::string& id) override;
	void moved(server::Server& server) override;

	/// Does what waits: the work of each space, a few messages at a time, and its watches that read the shared server.
	/// @return Whether there is more to do now.
	bool turn();
	/// When there is work to do next, if nothing new comes meanwhile. @return The time, in ms since 1970;
	/// std::nullopt for never.
	[[nodiscard]] std::optional<std::int64_t> next() const;

	/// What people ask about spaces themselves, whichever way they came:
	///
	/// | `do` | With | Who |
	/// |---|---|---|
	/// | `list` | | everyone: their own; the owner: all of them, and what they cost |
	/// | `show` | `space` | its people and the owner: its program, its versions and what was proposed |
	/// | `change` | `space`, `base`, `about`, `files` | its people; from an agent, it waits for them |
	/// | `accept`, `reject` | `space`, `hash` | its people: what an agent proposed |
	/// | `restore` | `space`, `version` | its people: an earlier version, as a new one |
	/// | `switch` | `space`, `on` | the owner |
	/// | `adopt` | `space`, `area` | the owner: what to propose so that the server has what it made; nothing changes |
	///
	/// The owner is who may review the server's own changes (`:permissions :reviewers`). Nobody who holds only a part
	/// of somebody's rights (a grant with `:may` or `:when`) changes anything, and no agent decides.
	/// @param viewer Who asks. @param asked It. Untrusted.
	/// @return The answer.
	[[nodiscard]] server::Answer ask(const server::Viewer& viewer, const json& asked);
	/// What is wrong with the spaces now, for a log: each that can't run, and why. @return Sentences.
	[[nodiscard]] std::vector<std::string> problems() const;

	struct Impl; ///< What they hold.

private:
	std::unique_ptr<Impl> impl_; ///< It.
};

} // namespace affresco::spaces
