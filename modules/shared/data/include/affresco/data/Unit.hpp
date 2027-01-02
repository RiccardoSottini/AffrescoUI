#pragma once

/// @file
/// data::Unit: several writes that are kept whole or not at all, with a note of what ran and the messages it leaves for
/// others, for a server's commands (RFC 0009, section 3.4). An app with no server never opens one, and its store then
/// has none of these tables.

#include <affresco/data/Store.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::data {

/// What a unit's journal entry says besides its writes: who ran what, on whose behalf.
struct RunNote {
	std::string command{};     ///< What ran: `placeOrder`.
	std::string viewer{};      ///< For whom.
	std::string agent{};       ///< The agent it acted through, or "".
	std::string key{};         ///< The caller's key, or "": the same viewer's same key names this run again.
	std::string commit{};      ///< The program's commit.
	std::string trace{};       ///< The trace it was part of.
	std::string undo{};        ///< The token that takes it back, or "".
	json result = nullptr;     ///< What it answered.
	std::int64_t time = 0;     ///< When (set by the store).
	std::uint64_t version = 0; ///< The store's version after it (set by the store).
	std::int64_t group = 0;    ///< The group of its writes in the journal, or 0 if it wrote none (set by the store).
};

/// Something a unit leaves for others, written with it and delivered after it.
struct Message {
	std::string kind{};        ///< `queue`, `topic` or `workflow`.
	std::string name{};        ///< The queue, topic or workflow.
	std::string id{};          ///< Its id: the same each time it is delivered.
	json body = nullptr;       ///< What it says.
	std::string viewer{};      ///< For whom the unit ran.
	std::string trace{};       ///< The trace it is part of.
	std::int64_t due = 0;      ///< Not before this time, in ms since 1970.
	std::int64_t tries = 0;    ///< How often it was tried.
	std::string error{};       ///< Why the last try failed; with `aside`, why it was set aside.
	std::int64_t sequence = 0; ///< Its place in the order written (set by the store).
};

/// Several writes that are kept whole or not at all, and undone as one: the store's onChange is told once they are
/// kept. Only one is open at a time.
class Unit {
public:
	/// Opens one. @param store The store; outlives it.
	/// @throws DataError "io" if one is open already.
	explicit Unit(Store& store);
	/// Rolls it back, unless it was committed.
	~Unit();
	Unit(const Unit&) = delete;
	Unit& operator=(const Unit&) = delete;
	Unit(Unit&&) = delete;
	Unit& operator=(Unit&&) = delete;

	/// Takes back what an earlier unit wrote, as writes of this one.
	/// @param run The earlier unit's note.
	/// @param author Who does.
	/// @return The records written, as collection and id.
	/// @throws DataError "changed" if one of them was written since, or its group is gone from the journal.
	std::vector<std::pair<std::string, std::string>> takeBack(const RunNote& run, const std::string& author);
	/// Keeps it, with its note and its messages.
	/// @param run The note.
	/// @param messages The messages.
	/// @return The store's version now.
	std::uint64_t commit(RunNote run, const std::vector<Message>& messages);

private:
	struct State;                  ///< The transaction and the batch.
	Store& store_;                 ///< The store.
	std::unique_ptr<State> state_; ///< Open, until commit().
};

/// The store's version: it grows with each unit committed. @param store The store. @return It, 0 before the first.
[[nodiscard]] std::uint64_t versionOf(Store& store);
/// The run a viewer's key named. @param store The store. @param viewer The viewer. @param key The key.
/// @return It, or std::nullopt.
[[nodiscard]] std::optional<RunNote> runWithKey(Store& store, const std::string& viewer, const std::string& key);
/// The run an undo token names. @param store The store. @param token The token. @return It, or std::nullopt.
[[nodiscard]] std::optional<RunNote> runWithUndo(Store& store, const std::string& token);
/// The newest runs, newest first. @param store The store. @param limit At most this many. @return They.
[[nodiscard]] std::vector<RunNote> runs(Store& store, std::size_t limit);

/// Messages waiting to be delivered, oldest first.
/// @param store The store. @param now Those due by this time. @param limit At most this many. @return They.
[[nodiscard]] std::vector<Message> waiting(Store& store, std::int64_t now, std::size_t limit);
/// A message was delivered: it goes. @param store The store. @param sequence The message.
void delivered(Store& store, std::int64_t sequence);
/// A message couldn't be delivered: it is tried again later, or set aside for a person.
/// @param store The store. @param sequence The message. @param error Why. @param due When to try again; nothing: it is
/// set aside.
void postpone(Store& store, std::int64_t sequence, const std::string& error, std::optional<std::int64_t> due);
/// The messages set aside, newest first. @param store The store. @param limit At most this many. @return They.
[[nodiscard]] std::vector<Message> setAside(Store& store, std::size_t limit);

} // namespace affresco::data
