#pragma once

/// @file
/// A running server: one entry point for every binding, for its workers and for its cases (README.md, RFC 0009
/// section 5).

#include <affresco/server/Answer.hpp>
#include <affresco/server/Environment.hpp>
#include <affresco/server/Program.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::server {

/// What a watch is told.
struct Change {
	std::uint64_t number = 0;       ///< The same for all who are told the same: a binding writes it out once for them.
	std::uint64_t version = 0;      ///< The version of the records now.
	json patch = nullptr;           ///< What changed in the answer, as a JSON Patch; null for the first answer.
	json value = nullptr;           ///< The first answer, and each event of a topic.
	std::optional<Refusal> ended{}; ///< The watch has ended, and why: its query is gone or changed, or it was refused.
};

/// What a worker, a job, a workflow or a route's body may do besides running commands. The package that runs them
/// implements it; a call it doesn't has a sentence saying so.
class Work {
public:
	Work() = default;
	virtual ~Work() = default;
	Work(const Work&) = delete;
	Work& operator=(const Work&) = delete;
	Work(Work&&) = delete;
	Work& operator=(Work&&) = delete;

	/// `(request "payments.charge" :with {...})`: calls a connection's operation.
	/// @param operation `payments.charge`. @param with What it is given. @return Its answer.
	/// @throws std::runtime_error With a sentence, if it fails.
	virtual json request(const std::string& operation, const json& with);
	/// A workflow's step that has finished before. @param step Its name. @return Its result, or std::nullopt.
	virtual std::optional<json> finished(const std::string& step);
	/// A workflow's step has just finished: its result is to be kept before the next begins.
	/// @param step Its name. @param result Its result.
	virtual void finish(const std::string& step, const json& result);
	/// `(step-key)`: the key of the step that runs, the same each time it is tried. @param step The step. @return It.
	virtual std::string stepKey(const std::string& step);
};

/// A body to run that isn't a command's: a worker's, a job's, a workflow's or a route's.
struct WorkCall {
	const Definition* definition = nullptr; ///< Which.
	std::vector<json> arguments;            ///< Its parameters' values, in order: the message, the request.
	Viewer viewer;                          ///< Who it runs as (Server::acting()).
	std::string key;                        ///< The message's id: a command it runs has it in its key, so runs once.
	std::string trace;                      ///< The trace it is part of.
	std::string takeBack;                   ///< A workflow's step to take back instead of running it on, or "".
};

/// A record another process wrote.
struct WrittenElsewhere {
	std::string model; ///< Its model.
	std::string id;    ///< The record.
	json was;          ///< Before, or null.
	json it;           ///< After, or null once deleted.
};

/// A record that doesn't hold what must.
struct Unheld {
	std::string rule;  ///< The rule.
	std::string model; ///< The record's model.
	std::string id;    ///< The record.
};

/// A running server. Not thread-safe: one thread calls it, or one at a time.
class Server {
public:
	/// Starts one: the stores follow the program's models.
	/// @param program The program.
	/// @param environment What it is handed.
	/// @throws ProgramError If a model names a store the environment doesn't have.
	/// @throws data::DataError If the records can't follow the models.
	Server(std::shared_ptr<const Program> program, Environment environment);
	~Server();
	Server(const Server&) = delete;
	Server& operator=(const Server&) = delete;
	Server(Server&&) = delete;
	Server& operator=(Server&&) = delete;

	/// The program it runs. @return It.
	[[nodiscard]] const Program& program() const noexcept;
	/// The program it runs, for whoever keeps it longer than the server does. @return It.
	[[nodiscard]] std::shared_ptr<const Program> running() const noexcept;
	/// The version of the records now. @return It.
	[[nodiscard]] std::uint64_t version() const;
	/// Swaps in another program, at a commit, between two calls. The records follow its models; every watch is asked
	/// again and told what differs, or that it ended (Behind) if its query is gone.
	/// @param program The program.
	/// @throws ProgramError As the constructor. Nothing changed then.
	/// @throws data::DataError As the constructor. Nothing changed then.
	void use(std::shared_ptr<const Program> program);

	/// Reads or runs: the whole pipeline (who, shape, before, may, run, hold, write, tell).
	/// @param viewer Who asks.
	/// @param request What.
	/// @return The answer. It throws nothing for what a request holds.
	[[nodiscard]] Answer call(const Viewer& viewer, const Request& request);
	/// Watches a query, or a topic.
	/// @param viewer Who asks.
	/// @param request Verb::Watch and what.
	/// @param connection The connection, whose watches are counted together.
	/// @param told Called for each change, from within call(), use() or tell(); it must not call the server back.
	/// @param id Gets the watch's number, for unwatch().
	/// @return The first answer, or the refusal. With `since` equal to the version now, the answer has no value: what
	/// the caller has is still so.
	[[nodiscard]] Answer watch(const Viewer& viewer, const Request& request, const std::string& connection,
	                           std::function<void(const Change&)> told, std::uint64_t& id);
	/// Ends a watch. @param id Its number.
	void unwatch(std::uint64_t id);
	/// Ends the watches of those whose grant has ended, was taken back, or no longer gives a role it gave: they are
	/// told so (RefusalKind::SignIn). Nothing is told to them after that in any case; this is for the moment it
	/// happens.
	void endGrants();
	/// From now on a write is answered before everybody who watches is told, where that takes long: the rest waits for
	/// tellMore(), so that whoever calls meanwhile is served in between. For whoever calls that (Home).
	void tellLater() noexcept;
	/// Tells some of those who wait for it. @return Whether others are left.
	bool tellMore();
	/// Ends every watch of a connection: it closed, or its viewer signed out. @param connection The connection.
	void leave(const std::string& connection);
	/// Takes back a run whose command has an `:undo`, while it may be. Only who ran it may.
	/// @param viewer Who asks. @param token Result::undo. @param key The caller's key. @return The answer.
	[[nodiscard]] Answer undo(const Viewer& viewer, const std::string& token, const std::string& key);

	/// Tells the watches of what another process wrote. @param models The models written.
	void wrote(const std::vector<std::string>& models);
	/// Tells the watches of what another process wrote, where it is known record by record: those whose question it
	/// can't change aren't asked again. @param records They.
	void wroteRecords(const std::vector<WrittenElsewhere>& records);
	/// Tells those who watch a topic, and may hear it, of an event: what delivers a message of the kind `topic` calls.
	/// @param topic The topic. @param event Its fields. @param id The event's id, for the programs beside this one.
	void tell(const std::string& topic, const json& event, const std::string& id = "");
	/// Publishes an event that no call did: something noticed beside them, as an objective that broke. It is kept as a
	/// command's is, and handed to everyone who listens (`kind` `topic`, modules/server/work). Between two calls only.
	/// @param topic The topic. @param event Its fields.
	/// @return Why not, if the program has no such topic or its `:fields` are others; std::nullopt once it is kept.
	/// @throws data::DataError If the store fails.
	std::optional<Refusal> publish(const std::string& topic, json event);

	/// The records that don't hold, as they are now, what rules say must (`:always`, `:never`). A run is judged on the
	/// records it writes; a rule that reads others can stop holding of one that nobody wrote.
	/// @param rules The rules' names. One about a write itself (`was`, `(deleted? it)`) or about who asks has no answer
	/// here: don't name it.
	/// @return They, in the order of the rules.
	/// @throws std::runtime_error If a rule's code fails.
	[[nodiscard]] std::vector<Unheld> unheld(const std::set<std::string>& rules);

	/// The roles a viewer has: those its way of signing in gives, whose record says so where a role needs one.
	/// @param viewer The viewer, its roles not read.
	/// @return They.
	[[nodiscard]] std::vector<std::string> rolesOf(const Viewer& viewer);
	/// A viewer as every call sees them at this moment: with the roles their records and their grants leave them.
	/// @param viewer Who, with the grant they came with. @return They; with no role if what let them in has ended.
	[[nodiscard]] Viewer asNow(const Viewer& viewer);
	/// Whether a viewer, their roles as asNow() gives them, is offered a command: the program's, or, by a name such as
	/// `kitchen/addPrep`, one of a program that stands beside it. @param viewer Who. @param command It. @return true if
	/// so.
	[[nodiscard]] bool offers(const Viewer& viewer, const std::string& command);
	/// Whether somebody may hear a topic, and an event of it is for them. @param viewer Who. @param topic The topic.
	/// @param event Its fields. @return true if so.
	[[nodiscard]] bool hears(const Viewer& viewer, const std::string& topic, const json& event);
	/// Puts programs beside its own (Environment::beside). Before the first call that names one. @param beside They.
	void stand(std::shared_ptr<Beside> beside);
	/// The viewer a piece of work runs as (`:as owner`). @param definition The worker, job, workflow or route.
	/// @param agent The agent that called a route, or "": what runs for it reads no private field, whatever its role.
	/// @return It: that role, and the work's name as its id.
	[[nodiscard]] static Viewer acting(const Definition& definition, const std::string& agent = "");
	/// Runs a body that isn't a command's. It writes no record itself: `(run ...)` runs a command as the viewer;
	/// `enqueue`, `publish` and `start` are kept for delivery at once.
	/// @param call What to run.
	/// @param work What it may do besides.
	/// @return Its value, or the refusal that ended it.
	[[nodiscard]] Answer perform(const WorkCall& call, Work& work);
	/// Checks values against typed arguments, as a call's are: a route's body, a message of a queue.
	/// @param arguments The arguments.
	/// @param values The values; those with a default are put in.
	/// @param at Their place, for the refusal: `with`.
	/// @return The refusal, or std::nullopt.
	[[nodiscard]] static std::optional<Refusal> checkShape(const std::vector<Argument>& arguments, json& values,
	                                                       const std::string& at);

	struct Impl; ///< What it holds (Runtime.hpp).

private:
	std::unique_ptr<Impl> impl_; ///< It.
};

} // namespace affresco::server
