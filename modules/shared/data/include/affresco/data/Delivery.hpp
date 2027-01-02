#pragma once

/// @file
/// The messages a data::Unit left in a store, for whatever delivers them (RFC 0009, section 3.7): taken by one process
/// at a time under a lease, tried again, set aside for a person, with the finished steps of a workflow and the clock of
/// the jobs beside them.
///
/// Every change of a taken message is refused, by returning false, once its lease ran out and another took it: whoever
/// is told so stops, for the other is doing the work.

#include <affresco/data/Unit.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace affresco::data {

/// How messages are taken.
struct Claim {
	std::vector<std::string> kinds{};  ///< The kinds taken: `queue`, `topic`...
	std::vector<std::string> except{}; ///< The names not taken, of any kind: queues nobody reads.
	std::int64_t now = 0;              ///< Those due by this time, in ms since 1970, which nobody holds.
	std::int64_t until = 0;            ///< The lease: from then on, another may take it.
	std::string holder{}; ///< Whose it is: new for each claim, or a message taken twice is told apart by none.
};

/// Takes the oldest message that is due. One with an `order` waits for those of its name and order before it, unless
/// they were set aside.
/// @param store The store. @param claim How. @return It, or std::nullopt.
[[nodiscard]] std::optional<Message> take(Store& store, const Claim& claim);
/// Holds a taken message for longer. @param store The store. @param message It. @param until The lease.
/// @return false if it is no longer held.
[[nodiscard]] bool hold(Store& store, const Message& message, std::int64_t until);
/// Puts a taken message back, as it was. @param store The store. @param message It.
/// @return false if it is no longer held.
bool putBack(Store& store, const Message& message);
/// A taken message was delivered: it goes, with its steps. @param store The store. @param message It.
/// @return false if it is no longer held.
bool delivered(Store& store, const Message& message);
/// A taken message couldn't be delivered, and is tried again. @param store The store. @param message It.
/// @param error Why. @param due When. @return false if it is no longer held.
bool postpone(Store& store, const Message& message, const std::string& error, std::int64_t due);
/// A taken message is given up on: it stays for a person to read and send again. @param store The store.
/// @param message It. @param error Why. @return false if it is no longer held.
bool giveUp(Store& store, const Message& message, const std::string& error);
/// A taken workflow failed: it goes back, and from its next turn on its steps are taken back. @param store The store.
/// @param message It. @param why Why. @return false if it is no longer held.
bool turnBack(Store& store, const Message& message, const std::string& why);
/// An event goes to those who listen, each on its own: one message of the kind `heard` for each, in place of it.
/// @param store The store. @param message The event, taken. @param listeners Their names.
/// @param order Their messages' `order`. @return false if it is no longer held.
bool fanOut(Store& store, const Message& message, const std::vector<std::string>& listeners, const std::string& order);

/// A step of a workflow that has finished.
struct FinishedStep {
	std::string name;    ///< Its name.
	json result{};       ///< Its result.
	std::int64_t at = 0; ///< Its place in the order they finished in.
};

/// Keeps a step's result, for good, and forgets the tries it took. @param store The store. @param message The workflow,
/// taken. @param step The step.
/// @param result Its result. @return false if the workflow is no longer held: nothing was kept.
[[nodiscard]] bool keepStep(Store& store, const Message& message, const std::string& step, const json& result);
/// The finished steps of a workflow. @param store The store. @param id The workflow's message.
/// @return They, in the order they finished in.
[[nodiscard]] std::vector<FinishedStep> stepsOf(Store& store, const std::string& id);
/// A step was taken back: it goes. @param store The store. @param message The workflow, taken. @param step The step.
/// @return false if it is no longer held.
bool dropStep(Store& store, const Message& message, const std::string& step);

/// Messages nobody has delivered, taken or not, oldest first.
/// @param store The store. @param now Those due by this time. @param limit At most this many. @return They.
[[nodiscard]] std::vector<Message> waiting(Store& store, std::int64_t now, std::size_t limit);
/// The messages set aside, newest first. @param store The store. @param limit At most this many. @return They.
[[nodiscard]] std::vector<Message> setAside(Store& store, std::size_t limit);
/// Sends a message set aside again, its tries forgotten. @param store The store. @param sequence The message.
/// @param now When. @param id A new id, for a workflow that was taken back and begins anew; "" goes on where it was.
/// @return false if there is no such message.
bool sendAgain(Store& store, std::int64_t sequence, std::int64_t now, const std::string& id = "");
/// When the next message can be taken. @param store The store. @param claim What would be taken: its kinds, and the
/// names it leaves. @return The time, or std::nullopt if none waits.
[[nodiscard]] std::optional<std::int64_t> nextDue(Store& store, const Claim& claim);

/// How long a queue is.
struct QueueLength {
	std::size_t messages = 0;             ///< How many wait or are being worked on.
	std::optional<std::int64_t> oldest{}; ///< When the oldest was written; std::nullopt for an empty queue.
};
/// Measures a queue. @param store The store. @param name The queue. @return It.
[[nodiscard]] QueueLength lengthOf(Store& store, const std::string& name);

/// The last time a job was due and was seen to. @param store The store. @param job The job. @return It, or std::nullopt
/// for a job the store has never seen.
[[nodiscard]] std::optional<std::int64_t> lastDue(Store& store, const std::string& job);
/// Sees to a job's due time, once whoever asks: only the first to name a time later than the last leaves its message.
/// @param store The store. @param job The job. @param due The time. @param message What to leave, or nullptr for
/// nothing: a job seen for the first time starts from now. @return Whether this call was the first.
bool fire(Store& store, const std::string& job, std::int64_t due, const Message* message);

} // namespace affresco::data
