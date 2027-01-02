#pragma once

/// @file
/// Several processes on one store (Where::isShared(); RFC 0009 sections 10.6 and 12.3): who is there, whether a process
/// that comes with other models may begin, and what the others wrote and published since.
///
/// Each process keeps a row with a lease, which it renews. When one is silent for longer, what it had taken to do
/// (Delivery.hpp) is free for the others at once, where its messages' holder begins with its id. Its models are in it,
/// so that a program that changes them beside another one that is serving either fits with it or waits until it is
/// gone.

#include <affresco/data/Delivery.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace affresco::data {

/// A process that serves a store.
struct SharedProcess {
	std::string id{};       ///< Its own, new each time it starts.
	std::string name{};     ///< Which of the infrastructure's it is: `web`.
	std::string commit{};   ///< Its program's commit.
	json models = nullptr;  ///< Its models, as Store::follow() takes them.
	bool waiting = false;   ///< It waits until others are gone, and serves nobody.
	std::int64_t since = 0; ///< When it came, in ms since 1970.
	std::int64_t until = 0; ///< Its lease: from then on, it is gone.
};

/// Whether a process may begin beside those that are there.
enum class Arrival : std::uint8_t {
	Follows,      ///< It may: the records follow its models, which the others can go on with.
	ReadsThrough, ///< It may: the records have newer models that hold its own; it writes what those need too.
	Waits,        ///< Not yet: its models would break the records for a process that is there.
	Refused       ///< Not while they are there: theirs broke the records for it.
};
/// What a process is told when it comes.
struct Arrived {
	Arrival how = Arrival::Follows;      ///< Whether it may begin.
	std::string why{};                   ///< What keeps it, in a sentence, or "".
	std::vector<SharedProcess> others{}; ///< Those that are there.
};

/// Comes to a store: the process's row is kept, and those whose lease ran out are forgotten. Where nobody else is, what
/// dead ones held is free.
/// @param store The store. @param process Which; `since` and `until` set. @param now The time.
/// @return Whether it may begin.
[[nodiscard]] Arrived arrive(Store& store, const SharedProcess& process, std::int64_t now);
/// Says how a store follows models from now on (Store::follow()): with Arrival::ReadsThrough, it takes them for its own
/// and leaves the records, which have newer ones; what it writes from then on fits those too.
/// @param store The store. @param through Whether it does so.
void readThrough(Store& store, bool through);
/// Renews a process's lease, and forgets those whose own ran out. @param store The store. @param id Its id.
/// @param now The time. @param until The lease.
/// @return false if its row is gone: others took it for dead, and it has to come again.
[[nodiscard]] bool renew(Store& store, const std::string& id, std::int64_t now, std::int64_t until);
/// Who holds a message: a new name each time, which says whose it is. @param process The process's id. @param once A
/// new unguessable text. @return Claim::holder.
[[nodiscard]] std::string holderOf(const std::string& process, const std::string& once);
/// A process goes. @param store The store. @param id Its id.
void leave(Store& store, const std::string& id);
/// The processes that are there, oldest first. @param store The store. @param now The time. @return They.
[[nodiscard]] std::vector<SharedProcess> processesOf(Store& store, std::int64_t now);

/// Something published to every process's listeners.
struct Published {
	std::string name; ///< The topic.
	json body{};      ///< Its event.
};
/// Hands an event to every process (newsSince()). @param store The store. @param event It. @param now The time.
void publish(Store& store, const Published& event, std::int64_t now);

/// How far a process has heard.
struct HeardTo {
	std::uint64_t version = 0;  ///< The last unit.
	std::int64_t published = 0; ///< The last event.
};
/// A record that a unit wrote.
struct WrittenUnit {
	std::uint64_t version = 0; ///< The unit.
	std::string collection{};  ///< The record's collection.
	std::string id{};          ///< The record.
	json before = nullptr;     ///< It before, or null.
	json after = nullptr;      ///< It after, or null.
};
/// What happened since.
struct News {
	std::vector<WrittenUnit> written{}; ///< What units wrote, oldest first.
	bool tooMany = false;               ///< More was written than is told: ask everything again.
	std::vector<Published> events{};    ///< What was published, oldest first. Every unit it came from is in `written`.
};
/// How far the store is now: what a process that begins has heard. @param store The store. @return It.
[[nodiscard]] HeardTo heardNow(Store& store);
/// What units of any connection wrote, and what was published, since. @param store The store.
/// @param heard How far was heard; moved on to now. @return It.
[[nodiscard]] News newsSince(Store& store, HeardTo& heard);
/// Whether a unit was this store's own: who wrote it has told its watches. @param store The store.
/// @param version The unit. @return true if it was, among the last thousand.
[[nodiscard]] bool wroteItself(Store& store, std::uint64_t version);

inline constexpr std::size_t toldAtOnce = 512;          ///< The most writes told one by one.
inline constexpr std::int64_t publishedKeepMs = 600000; ///< How long an event is there to be heard.

} // namespace affresco::data
