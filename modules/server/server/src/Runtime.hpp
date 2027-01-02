#pragma once

/// @file
/// What a running server holds, and one run of its program: the records it read through the rules, what it wrote, and
/// what it is asked to do. The pipeline is in Server.cpp, the rules in Access.cpp, queries in Asking.cpp, commands in
/// Running.cpp, what a run and a viewer may take in Pacing.cpp, watches in Watching.cpp and the program's words in
/// Host.cpp.

#include "Conditions.hpp"
#include "Older.hpp"

#include "affresco/server/Server.hpp"

#include <affresco/lisp/Interpreter.hpp>

#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server {

/// A refusal on its way out of a run, through the interpreter.
class Refused : public std::exception {
public:
	/// Made of one. @param refusal It.
	explicit Refused(Refusal refusal) : refusal_(std::move(refusal)) {}
	/// The refusal. @return It.
	[[nodiscard]] const Refusal& refusal() const noexcept { return refusal_; }
	/// Its sentence. @return It.
	[[nodiscard]] const char* what() const noexcept override { return refusal_.message.c_str(); }

private:
	Refusal refusal_; ///< See refusal().
};

/// A record by its model and id.
using RecordName = std::pair<std::string, std::string>;

/// What a read looked at, to tell which writes can change its answer.
struct Look {
	std::string model; ///< The model.
	std::string id;    ///< One record, or "" for those `where` finds.
	json where{};      ///< The conditions.
};

/// A record a run wrote.
struct Written {
	json was; ///< Before the run, or null.
	json it;  ///< Now, or null once deleted.
};

/// What stands for all that a program read of the server it stands beside, among the models it looked at (Look::model).
inline constexpr std::string_view outsideModel = "/";

/// What the program may do in a run.
enum class Doing : std::uint8_t {
	Reading, ///< A query or a middleware: it changes nothing.
	Writing, ///< A command.
	Working  ///< A worker, a job, a workflow or a route: it runs commands.
};

/// Someone a chain of grants goes through before the viewer. What they may do bounds what the viewer may, even where a
/// rule asks for a role that was left out on the way, or for an agent.
struct Holder {
	std::vector<std::string> roles;                          ///< Their roles.
	json viewer;                                             ///< They, as rules and code read them.
	std::map<std::string, std::vector<const Rule*>> letting; ///< See Session::letting.
};

/// One run of the program, or of part of it, for a viewer.
struct Session {
	Viewer viewer;                                             ///< Who asks.
	json viewerJson;                                           ///< It, as rules and code read it.
	std::string action = "read";                               ///< `read`, or the command.
	Doing doing = Doing::Reading;                              ///< What it may do.
	std::string trace;                                         ///< The trace.
	std::string binding;                                       ///< The way the call came, or "".
	std::shared_ptr<const std::map<std::string, int>> knows{}; ///< See Request::knows.
	json said = json::object();                                ///< What its span says besides.
	std::set<std::string> noted;                               ///< The rules said to have let it, once each.
	std::int64_t now = 0;                                      ///< The time, the same for the whole run.
	bool asSystem = false;              ///< What must hold is worked out: the rules of who may don't apply.
	std::map<RecordName, json> records; ///< Records read, as stored; null: there is none.
	std::map<std::string, std::vector<const Rule*>> letting; ///< The rules that apply, by model.
	std::map<RecordName, Written> written;                   ///< What it wrote.
	std::vector<data::Message> messages;                     ///< What it published, enqueued and started.
	std::vector<Look> looks;                                 ///< What it looked at.
	std::optional<Refusal> refused; ///< Why it can't end well, whatever the program does about it.
	json facts = json::object();    ///< What `it` and `was` are.
	bool deleted = false;           ///< `(deleted? it)`.
	int depth = 0;                  ///< Queries that read queries.
	Work* work = nullptr;           ///< Working: what it may do besides.
	const WorkCall* call = nullptr; ///< Working: what runs.
	std::string step;               ///< Working: the step that runs, `charge`, or `charge.undo` as it is taken back.
	std::set<std::string> steps;    ///< Working: the steps it came to.
	std::size_t acts = 0;           ///< Working: what this step ran and left, for their keys.
	std::string nodeModel;          ///< Whose record a node that was read is.
	std::shared_ptr<const Standing> standing; ///< The grants the viewer came with, or nullptr without one.
	bool ended = false;                       ///< They no longer stand: the viewer is nobody here.
	std::vector<Holder> holders;              ///< Those the last grant came through, the first one first.

	/// Whether the viewer's grants let the run do something. @param what `read`, or a command. @return true if so.
	[[nodiscard]] bool allows(std::string_view what) const { return !standing || standing->allows(what); }
	/// Goes on with something else, whose rules are others. @param what `read`, or a command. @return What it did.
	std::string turnTo(std::string what) {
		letting.clear();
		for(Holder& holder : holders) holder.letting.clear();
		return std::exchange(action, std::move(what));
	}
	/// A caller's key as the journal keeps it: each grant has keys of its own, a second one of the same person's too,
	/// and so has an agent, so that naming another's gets nothing: the answer kept under it may hold what this one
	/// isn't given.
	/// @param key The caller's. @return It.
	[[nodiscard]] std::string ownKey(const std::string& key) const {
		if(key.empty()) return key;
		return key + (viewer.agent.empty() ? "" : " agent/" + viewer.agent) +
		       (viewer.grant.empty() ? "" : " " + viewer.grant);
	}
};

/// A run counted against the viewer's grants, given back unless it is kept.
class Spent {
public:
	/// Counts it. @param environment Who keeps the grants. @param run The run. @throws Refused If none is left.
	Spent(const Environment& environment, const Session& run);
	~Spent();
	Spent(const Spent&) = delete;
	Spent& operator=(const Spent&) = delete;
	Spent(Spent&&) = delete;
	Spent& operator=(Spent&&) = delete;
	/// The run was kept: it counts.
	void keep() noexcept { grants_ = nullptr; }

private:
	Grants* grants_ = nullptr; ///< Who counted it, or nullptr.
	std::string grant_;        ///< The grant.
};

/// A watched query, shared by the viewers who are given the same answer.
struct Group {
	Viewer viewer;           ///< One of them.
	Request request;         ///< What they ask.
	json value;              ///< The answer now.
	std::vector<Look> looks; ///< What it looked at.
	std::size_t watches = 0; ///< How many watch it.
	bool due = false;        ///< A write touched it, and those who watch it aren't told yet.
};

/// One watch.
struct Watch {
	std::string connection;                  ///< Whose.
	std::string group;                       ///< Its group's key, or "" for a topic.
	std::string topic;                       ///< The topic, or "".
	Viewer viewer;                           ///< Who.
	std::function<void(const Change&)> told; ///< Who is told.
};

/// What a Server holds.
struct Server::Impl {
	std::shared_ptr<const Program> program;                ///< The program.
	Environment environment;                               ///< What it is handed.
	std::unique_ptr<lisp::Interpreter> interpreter;        ///< Where the program is loaded.
	Session* session = nullptr;                            ///< The run, or nullptr between two.
	std::map<std::string, std::deque<std::int64_t>> paces; ///< When each viewer ran, in the last minute.
	bool later = false;                                    ///< See Server::tellLater().
	std::map<std::string, Group> groups;                   ///< Watched queries, by what makes them the same.
	std::map<std::uint64_t, Watch> watches;                ///< The watches, by number.
	std::uint64_t lastWatch = 0;                           ///< The number given last.
	std::map<std::string, std::size_t> watching;           ///< How many watch each query and topic.
	std::uint64_t lastChange = 0;                          ///< The number of the last thing told (Change::number).
	/// Roles that records give, by who they are: the version of the records they were read at, and they.
	std::map<std::string, std::pair<std::uint64_t, std::vector<std::string>>> rolesKnown;
	std::vector<std::string> rolesElsewhere; ///< What Environment::roles said last.
	std::int64_t endings = 0; ///< Grants::endings() when the watches were last looked at.
	std::int64_t nextEnd = 0; ///< When the first grant of a watch ends, in ms since 1970; 0: none does.

	data::Evaluator evaluate = migrationCode();          ///< Runs the migrations' code, for olderOf().
	std::map<std::pair<std::string, int>, Older> olders; ///< The ways back found so far, by model and version.

	// Asking.cpp
	/// The way back to a model as the caller knows it. @param model The model. @return It, or nullptr if the caller
	/// knows it as it is.
	const Older* olderOf(const std::string& model);

	/// Makes a run the current one while it lives, with a budget of its own.
	class Entered {
	public:
		/// Enters. @param impl The server. @param session The run.
		Entered(Impl& impl, Session& session);
		~Entered();
		Entered(const Entered&) = delete;
		Entered& operator=(const Entered&) = delete;
		Entered(Entered&&) = delete;
		Entered& operator=(Entered&&) = delete;

	private:
		Impl& impl_;          ///< The server.
		Session* before_;     ///< The run around it, or nullptr.
		lisp::Budget budget_; ///< What that one had left.
		std::int64_t until_;  ///< And until when.
	};
	std::int64_t until = 0; ///< When the current run is over time, as worked() counts it; 0: never.

	// Pacing.cpp
	/// Stops a run that is over its time. Lisp is stopped by itself: this is for the questions asked of the store, and
	/// what is done for each record. @throws Refused If it is.
	void checkTime() const;
	/// Counts a run of a viewer. @param viewer Who. @throws Refused If it runs too often.
	void checkPace(const Viewer& viewer);
	/// Checks that a caller's pull follows each name once at each level: each time is a question of its own.
	/// @param pull It. @param at Its place. @throws Refused If it doesn't.
	static void checkPull(const json& pull, const std::string& at);
	/// A pull so that two that ask for the same are equal. @param pull One that checkPull() let through. @return It.
	static json tidyPull(const json& pull);

	// Server.cpp
	/// Loads a program into an interpreter with the server's words. @param from The program. @return It.
	std::unique_ptr<lisp::Interpreter> loaded(const Program& from);
	/// The store of a program's models. @param of The program. @return It.
	/// @throws ProgramError If the environment has none, or they are in more than one.
	[[nodiscard]] Records& storeOf(const Program& of) const;
	/// The store. @return It.
	[[nodiscard]] Records& records() const { return storeOf(*program); }
	/// A run for a viewer. @param viewer Who. @param trace The trace, or "" for a new one. @return It.
	[[nodiscard]] Session sessionFor(const Viewer& viewer, const std::string& trace) const;
	/// A run for a viewer, narrowed to what their grants allow at this moment. Every call, watch, event and undo begins
	/// here, so that nothing a grant holds back depends on when they signed in. @param viewer Who.
	/// @param trace The trace, or "" for a new one. @return It; Session::ended if they may do nothing.
	[[nodiscard]] Session begun(const Viewer& viewer, const std::string& trace);
	/// See Server::rolesOf(). @param viewer Who. @return They.
	std::vector<std::string> rolesGiven(const Viewer& viewer);
	/// rolesGiven(), remembered until something is written. @param viewer Who. @return They, until the next call.
	const std::vector<std::string>& rolesNow(const Viewer& viewer);
	/// Runs what may refuse or fail, and answers with what came of it. @param run The run. @param what What is running,
	/// for the span. @param about The definition's sentence. @param body It.
	/// @return The answer.
	Answer answered(Session& run, const std::string& what, const std::string& about,
	                const std::function<Result()>& body) const;
	/// Tells the observer of something small, if there is one. @param what It. @param outcome How it went.
	/// @param numbers Its numbers.
	void note(const std::string& what, const std::string& outcome, const json& numbers = json::object()) const;
	/// Tells the observer of a rule that lets the run do something, once. @param rule It.
	void noteRule(const Rule& rule) const;
	/// Counts those who watch. @param name The query or the topic. @param more How many more; negative for fewer.
	void countWatches(const std::string& name, int more);
	/// Checks what every call must pass before anything reads it: sign-in and size. @param viewer Who. @param request
	/// What.
	/// @throws Refused If it doesn't.
	void checkCall(const Viewer& viewer, const Request& request) const;
	/// The arguments checked, with their defaults, and every record they name one the viewer may see.
	/// @param arguments What is taken. @param values What is given. @throws Refused If they don't fit.
	void checkArguments(const std::vector<Argument>& arguments, json& values);
	/// Runs the middleware that stands before a call. @param verb The verb. @param definition What is called.
	/// @param arguments What it takes. @param values What it is given; a middleware may change them.
	/// @throws Refused If one refuses.
	void before(Verb verb, const Definition& definition, const std::vector<Argument>& arguments, json& values);

	/// Runs a command: what call() does, and `(run ...)` in a piece of work. @param viewer Who. @param asked What.
	/// @return The answer.
	Answer runCommand(const Viewer& viewer, const Request& asked);
	/// Reads a query or a node: what call() does. @param viewer Who. @param request What. @return The answer.
	Answer readQuery(const Viewer& viewer, const Request& request);

	// Host.cpp
	/// Gives an interpreter the server's words. @param to The interpreter.
	void defineWords(lisp::Interpreter& to);
	/// Calls a function of the program. @param function Its name. @param arguments Its arguments. @return Its value.
	/// @throws Refused If something refused. @throws lisp::LispError If it fails.
	json run(const std::string& function, const std::vector<json>& arguments) const;
	/// A value as JSON the program can read. @param value It. @return A view of it.
	lisp::Value given(json value) const;
	/// Reads a query of the server this program stands beside, as the run's viewer. @param name It. @return Its value.
	/// @throws Refused As that server refuses it.
	json fromOutside(const std::string& name) const;
	/// The key of what a piece of work does next: the same each time it is tried, so that it is done once.
	/// @return It, or "" for work with no key of its own.
	std::string nextKey() const;
	/// Does what a step does, or answers from what is remembered. @param arguments `%step`'s. @return Its result.
	lisp::Value step(std::span<const lisp::Value> arguments) const;

	// Access.cpp
	/// A record as it is stored. @param model The model. @param id The record. @return It, or null.
	const json& fetch(const std::string& model, const std::string& id) const;
	/// Reads records into the run at once. @param model The model. @param ids Their ids.
	void fetchAll(const std::string& model, const std::vector<std::string>& ids) const;
	/// The rules that let the viewer do what the run does with a model: read it, or what its command says.
	/// @param model The model. @return They.
	const std::vector<const Rule*>& rulesFor(const std::string& model) const;
	/// Whether the viewer, and everyone their grant came through, may do something: a grant never lets more through
	/// than whoever gave it had. The rules are asked again for them only where a program tells them apart.
	/// @param may Asks for whoever the session is at the moment. @return Whether all of them may.
	bool everyHolder(const std::function<bool()>& may) const;
	/// Whether a field is kept from the run: a private one, while it runs for an agent. What a rule or a role is worked
	/// out on is the whole record still (Session::asSystem): only whether it holds is ever told.
	/// @param model The model. @param name The field. @return true if so.
	[[nodiscard]] bool withheld(const Model& model, const std::string& name) const;
	/// A record with only what the run is given: the one place where a stored record becomes what the program's code,
	/// or a caller, reads. @param model Its model. @param record It, as stored. @param fields visible()'s. @return It.
	[[nodiscard]] json given(const Model& model, const json& record, const std::set<std::string>& fields) const;
	/// The fields of a record the run may read. @param model The model. @param record It, as stored.
	/// @return Their names (`*`: all), or std::nullopt if it may not read it at all.
	std::optional<std::set<std::string>> visible(const std::string& model, const json& record);
	/// visible(), by the rules alone, for whoever the session is at the moment. @param model The model.
	/// @param record It. @return See visible().
	std::optional<std::set<std::string>> shownBy(const std::string& model, const json& record);
	/// Whether a rule lets the session's viewer write a record so. @param model The model. @param was Before, or null.
	/// @param it After, or null. @param fields The fields written. @param nearest Gets the rule that came closest.
	/// @return Whether one does.
	bool letsWrite(const std::string& model, const json& was, const json& it, const std::set<std::string>& fields,
	               const Rule*& nearest);
	/// A record with only the fields the run may read, and the other ends of its references. @param model The model.
	/// @param id The record. @return It, or null.
	json readable(const std::string& model, const std::string& id);
	/// The rules as conditions of a store's query. @param model The model.
	/// @return They; std::nullopt when no record can match.
	std::optional<json> whereMay(const std::string& model) const;
	/// whereMay(), by the rules alone. @param model The model. @return See whereMay().
	std::optional<json> whereRules(const std::string& model) const;
	/// Whether a record is within what the viewer's grants are about. @param model The model. @param record It.
	/// @return true if so, or without a grant.
	bool granted(const std::string& model, const json& record);
	/// Reads the records that rules' paths lead to, at once. @param model The model. @param records The records.
	void prepare(const std::string& model, const std::vector<json>& records) const;
	/// What a condition is worked out on. @param model The record's model. @param it The record. @return It.
	Facts factsOf(const std::string& model, const json& it);
	/// Checks that the run may write a record so. @param model The model. @param was Before, or null.
	/// @param it After, or null. @param fields The fields written.
	/// @throws Refused If no rule lets it.
	void mayWrite(const std::string& model, const json& was, const json& it, const std::set<std::string>& fields);
	/// Checks what must hold of everything the run wrote. @throws Refused With the rule that doesn't.
	void checkHolds();
	/// Whether a record holds what a rule says must. @param rule The rule. @param model The record's model.
	/// @param was Before the run, or null. @param it Now, or null once deleted. @return false if it doesn't.
	bool heldBy(const Rule& rule, const std::string& model, const json& was, const json& it);
	/// Adds the other ends of a record's references, for code. @param model The model. @param record The record.
	void addRelations(const std::string& model, json& record);

	// Asking.cpp
	/// Answers a query. @param query It. @param arguments Its arguments. @param pull What the caller takes, or null.
	/// @return Its value.
	json ask(const Query& query, const json& arguments, const Pull* pull);
	/// The records a query in the form of a shape finds, that some rule may let through. @param query The query.
	/// @param arguments Its arguments. @return They.
	std::vector<json> found(const Query& query, const json& arguments) const;
	/// Takes what a pull says of records the run has read. @param model Their model. @param found They, as stored.
	/// @param pull What to take, or nullptr for all their fields. @return Each one's, null where it may not be seen.
	std::vector<json> shaped(const std::string& model, const std::vector<json>& found, const Pull* pull);
	/// Adds a field to what a call takes, by the name the caller knows it by.
	/// @param pull What it takes so far. @param model The records' model. @param name The name. @param within What the
	/// query offers, or nullptr. @param place Where it is said. @throws Stop If it isn't given.
	void take(Pull& pull, const Model& model, const std::string& name, const Pull* within, const std::string& place);
	/// Reads what a caller takes of an answer. @param model The model. @param value What it wrote.
	/// @param within The query's own pull, or nullptr. @param at The place. @return It.
	/// @throws Refused Missing, for what no rule gives the viewer.
	Pull pulled(const Model& model, const json& value, const Pull* within, const std::string& at);
	/// Reads one name of a caller's pull that goes further. @param model The model. @param name The name.
	/// @param value What to take there. @param within What the query gives. @param at Its place. @return It.
	Pull pulledThrough(const Model& model, const std::string& name, const json& value, const Pull* within,
	                   const std::string& at);
	// Own.cpp
	/// Answers one of Program::ownQueries(). @param query It. @param arguments Its arguments. @return Its value.
	json own(const Query& query, const json& arguments);
	// Asking.cpp
	/// Reads one record by its id. @param id It. @param pull What the caller takes, or null. @return It.
	json node(const std::string& id, const json& pull);
	/// Reads or watches. @param request What. @return The value.
	json read(const Request& request);

	// Running.cpp
	/// Runs a command as the current run. @param command It. @param request The request. @return The result.
	Result command(const Command& command, const Request& request);
	/// Inserts. @param model The model. @param fields The fields. @return The record.
	json insert(const std::string& model, json fields);
	/// Updates. @param model The model. @param id The record. @param fields The fields. @return The record.
	json update(const std::string& model, const std::string& id, const json& fields);
	/// Deletes. @param model The model. @param id The record.
	void remove(const std::string& model, const std::string& id);
	/// Notes a write. @param model The model. @param id The record. @param was Before. @param it After.
	void wrote(const std::string& model, const std::string& id, const json& was, const json& it) const;
	/// Leaves a message for others. @param kind `queue`, `topic` or `workflow`. @param name Which. @param body What.
	void leave(const std::string& kind, const std::string& name, json body) const;
	/// Keeps the open unit. @param note What ran. @return The version.
	std::uint64_t commit(const data::RunNote& note) const;

	// Watching.cpp
	/// Tells the watches whose answer writes changed. @param written What was written; nullptr: anything may have been.
	/// @param models The models written, when `written` is nullptr.
	void tellWatches(const std::map<RecordName, Written>* written, const std::vector<std::string>* models);
	/// Asks a watched query again, and tells what differs. @param key The group. @return false if it ended.
	bool askAgain(const std::string& key);
	/// Tells a group's watches what differs in its answer, if anything does. @param key The group. @param group It.
	/// @param result The answer now. @return How many were told, and how large the patch is, for the observer.
	json tellGroup(const std::string& key, Group& group, const Result& result);
	/// Asks the groups that are due again, until a turn's time has passed. @return Whether some are left.
	bool tellDue();
	/// Checks that a viewer may watch something else. @param viewer Who. @throws Refused If they watch enough.
	void checkWatched(const Viewer& viewer) const;
	/// Whether a viewer may hear a topic there is. @param viewer Who. @param topic The topic. @return true if so.
	[[nodiscard]] bool hears(const Viewer& viewer, const std::string& topic);
	/// Joins a watch of a query to those who are given the same answer, read if it is the first. @param request What is
	/// watched. @param viewer Who. @param watch Gets its group. @param result Gets the answer.
	void joinGroup(const Request& request, const Viewer& viewer, Watch& watch, Result& result);
	/// The run a token takes back, if the viewer of the run under way may still do that. @param token It. @return It.
	/// @throws Refused If not.
	data::RunNote undoable(const std::string& token);
	/// Whether a middleware stands before a call. @param middleware It. @param verb What is asked. @param name Of what.
	/// @return true if so.
	[[nodiscard]] bool standsBefore(const Middleware& middleware, Verb verb, const std::string& name) const;
	/// Whether an event of a topic is for a viewer who may hear it, by the topic's `:when`. @param viewer Who.
	/// @param topic The topic. @param event Its fields. @return true if so.
	bool isFor(const Viewer& viewer, const std::string& topic, const json& event);
	/// The stopwatch, without the time the store kept it waiting. @return It, in microseconds.
	[[nodiscard]] std::int64_t worked() const;
	/// Whether a grant of a watch may have ended since the watches were last looked at. @return false if surely not.
	[[nodiscard]] bool grantsMoved() const;
	/// Ends the watches whose grant has ended. @param roles Whether a record that gives a role may have changed.
	void endGrants(bool roles);
	/// Ends the watches of topics that are gone, or not for their viewers now.
	void endTopics();
	/// Ends a group's watches. @param key The group. @param why Why.
	void endGroup(const std::string& key, const Refusal& why);
};

/// Refuses. @param kind Why. @param message The sentence. @param at The place. @throws Refused Always.
[[noreturn]] void refuse(RefusalKind kind, std::string message, std::string at = "");
/// The answer for what isn't there, or isn't there for this viewer: nothing tells the two apart.
/// @param at The place. @throws Refused Always.
[[noreturn]] void refuseMissing(const std::string& at);
/// Whether a record may be one that conditions find. @param where The conditions. @param record The record.
/// @return false only if it surely isn't.
[[nodiscard]] bool mayMatch(const json& where, const json& record);

} // namespace affresco::server
