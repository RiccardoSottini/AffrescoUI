#pragma once

/// @file
/// Runs recorded as they happen, to ask another program the same (RFC 0009 section 10.5, Replay): a call's arguments,
/// its viewer, what it read, the time and the new ids. What may hold a private field is never recorded.

#include <affresco/data/Sqlite.hpp>
#include <affresco/evidence/Reads.hpp>
#include <affresco/server/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace affresco::evidence {

/// A call as it happened.
struct Recorded {
	std::string id;                ///< Its number in the store.
	std::int64_t at = 0;           ///< When, in ms since 1970.
	server::Viewer viewer;         ///< Who called.
	server::Request request;       ///< What.
	std::vector<std::string> ids;  ///< The new ids it was given, in order.
	json records = json::object(); ///< The records it read, as they were before it: `{model: {id: record}}`.
	json asked = json::array();    ///< What it asked of the store: `{"from", "ids"}` or `{"from", "query", "whole"}`.
	json answer;                   ///< What it was answered: `{"value"}` or `{"kind", "rule", "at"}`.
	json wrote = json::array();    ///< What it wrote and left for others.

	/// It as it is kept. @return It.
	[[nodiscard]] json toJson() const;
	/// Reads one. @param kept toJson()'s. @return It. @throws DocumentError If it isn't one.
	[[nodiscard]] static Recorded fromJson(const json& kept);
};

/// Where recorded runs are kept: a SQLite file of their own, beside the server's records, or memory. A file that isn't
/// there is made, and its table with the first run. One thread at a time; another process, or another thread with a
/// Runs of its own, may read the file while a server writes it.
class Runs {
public:
	/// How long, and how many. Whichever comes first: the oldest go.
	struct Keep {
		std::int64_t ms = 7LL * 24 * 3600000;       ///< How long a run is kept.
		std::size_t most = 10000;                   ///< The most kept.
		std::size_t bytes = std::size_t{64} << 20U; ///< The most all of them may take, as text.
	};
	static constexpr std::size_t mostBytes = std::size_t{1} << 20U; ///< Of one run: a larger one isn't kept.

	/// Opens it. @param file The file, or empty for memory. @param keep How long.
	/// @throws data::DataError If it can't be opened, or isn't a SQLite file.
	Runs(const std::filesystem::path& file, Keep keep);
	/// Opens it, to be kept as long as usual. @param file As above.
	explicit Runs(const std::filesystem::path& file = {}) : Runs(file, Keep()) {}

	/// Keeps one, and forgets what is past its time or too much. @param run It. @throws data::DataError If it can't.
	void add(const Recorded& run);
	/// Forgets what is past its time: for a server nobody calls. @param now The time, in ms since 1970.
	/// @throws data::DataError If it can't.
	void tidy(std::int64_t now);
	/// The runs, newest first. @param most The most of them. @return They.
	[[nodiscard]] std::vector<Recorded> newest(std::size_t most) const;
	/// One of them. @param id Its number. @return It. @throws DocumentError If it is gone.
	[[nodiscard]] Recorded one(const std::string& id) const;
	/// How many there are. @return It.
	[[nodiscard]] std::size_t size() const;

private:
	/// How many there are, and what they take.
	struct Held {
		std::size_t runs = 0;  ///< How many.
		std::size_t bytes = 0; ///< Their texts' sizes.
	};
	/// Forgets what is past its time, or too much. @param now The time.
	/// @param held What there is. @return What is left.
	Held forget(std::int64_t now, Held held);
	/// Counts them. @return What there is.
	[[nodiscard]] Held count() const;

	mutable data::sql::Database database_; ///< The file.
	Keep keep_;                            ///< How long.
	bool made_ = false;                    ///< Whether the table is there.
	Held held_;                            ///< What there is, as this one left it.
};

/// Records a server's calls.
///
/// It is made first, and wraps the environment the server is given: `Recorder recorder(runs);
/// Server server(program, recorder.around(environment));`. Every Server::call() is then recorded, whoever makes it.
/// Not recorded: a watch, a call refused `limit`, one answered from its key, one whose definitions name a private field
/// of a model they reach, and one that read more than Recorder::mostRecords. It belongs to the server's thread.
class Recorder {
public:
	static constexpr std::size_t mostRecords = 1000; ///< That one run read, to be recorded.

	/// Starts one. @param runs Where they are kept; outlives this. @param every Records one call in this many.
	explicit Recorder(Runs& runs, std::size_t every = 1);
	~Recorder();
	Recorder(const Recorder&) = delete;
	Recorder& operator=(const Recorder&) = delete;
	Recorder(Recorder&&) = delete;
	Recorder& operator=(Recorder&&) = delete;

	/// The environment to give the server. @param environment The real one. @return It, watched. This outlives it.
	[[nodiscard]] server::Environment around(server::Environment environment);
	/// How many calls weren't recorded because they may hold what is private. @return It.
	[[nodiscard]] std::size_t withheld() const noexcept;
	/// How many couldn't be kept: the file failed. It changes no answer. @return It.
	[[nodiscard]] std::size_t failed() const noexcept;

	struct Impl; ///< What it holds.

private:
	std::unique_ptr<Impl> impl_; ///< It.
};

} // namespace affresco::evidence
