/// @file
/// The words a server gives its program (HostWords.hpp): what they do in a run (Runtime.hpp).

#include "HostWords.hpp"
#include "Runtime.hpp"
#include "affresco/server/Zones.hpp"

#include <algorithm>
#include <cstdio>
#include <format>
#include <utility>

namespace affresco::server {

namespace {

/// What a run that was refused, or failed, tells the interpreter: it ends the run, whatever the program does.
constexpr std::string_view stopWords = "this run was refused";

/// A word's arguments: those before the first keyword, and the pairs after it.
struct WordArguments {
	std::vector<lisp::Value> values;          ///< In order.
	std::map<std::string, lisp::Value> named; ///< By keyword.

	/// Reads them. @param arguments They, as the program gives them.
	explicit WordArguments(std::span<const lisp::Value> arguments) {
		std::size_t at = 0;
		while(at < arguments.size() && arguments[at].kind() != lisp::Kind::Keyword) values.push_back(arguments[at++]);
		for(; at + 1 < arguments.size(); at += 2) named.emplace(std::string(arguments[at].text()), arguments[at + 1]);
	}
};

/// Fails as the program's own mistake. @param message What is wrong.
[[noreturn]] void wrong(const std::string& message) { refuse(RefusalKind::Failed, message); }

/// A text the program gives, or a record's id. @param arguments The word's. @param at Which. @param what What it is.
/// @return It.
std::string textAt(const WordArguments& arguments, std::size_t at, const std::string& what) {
	if(at >= arguments.values.size()) wrong(what + " is missing");
	const lisp::Value& value = arguments.values[at];
	if(value.kind() == lisp::Kind::Map) {
		const lisp::Value id = value.lookup("id"); // a record stands for its id
		if(id.kind() == lisp::Kind::String) return std::string(id.text());
	}
	if(value.kind() != lisp::Kind::String && value.kind() != lisp::Kind::Symbol && value.kind() != lisp::Kind::Keyword)
		wrong(what + " is a text");
	return std::string(value.text());
}

/// The time zone a word names. @param arguments The word's. @return It, or UTC.
std::string zoneOf(const WordArguments& arguments) {
	const auto zone = arguments.named.find("zone");
	return zone == arguments.named.end() ? "UTC" : std::string(zone->second.text());
}

/// The time on the wall of a zone. @param moment The time. @param zone The zone. @return It.
WallTime wallOf(std::int64_t moment, const std::string& zone) {
	const std::optional<std::int64_t> offset = zoneOffset(zone, moment);
	if(!offset) wrong("this machine knows no time zone \"" + zone + "\"");
	return wallTime(moment, *offset);
}

/// How much of the budget reading a value costs: about its bytes. @param value It. @return Them.
std::size_t weightOf(const json& value) {
	if(value.is_string()) return value.get_ref<const std::string&>().size() + 16;
	std::size_t weight = 16;
	if(value.is_structured())
		for(const json& member : value) weight += weightOf(member) + (value.is_object() ? 16 : 0);
	return weight;
}

} // namespace

lisp::Value Server::Impl::given(json value) const {
	if(value.is_null()) return {};
	const std::size_t weight = weightOf(value);
	lisp::Budget left = interpreter->budget();
	if(left.bytes < weight || left.operations < weight / 16)
		refuse(RefusalKind::Limit, "This reads more than one run may.");
	left.bytes -= weight;
	left.operations -= weight / 16;
	interpreter->setBudget(left);
	return interpreter->viewJson(std::make_shared<const json>(std::move(value)));
}

json Server::Impl::run(const std::string& function, const std::vector<json>& arguments) const {
	const std::optional<lisp::Value> found = interpreter->global(function);
	if(!found) refuse(RefusalKind::Failed, "The program has no \"" + function + "\".");
	std::vector<lisp::Value> values;
	values.reserve(arguments.size());
	for(const json& argument : arguments) values.push_back(given(argument));
	return interpreter->toTree(interpreter->call(*found, values));
}

lisp::Value Server::Impl::step(std::span<const lisp::Value> arguments) const {
	if(session->doing != Doing::Working || !session->work || arguments.size() != 3)
		wrong("a step belongs to a workflow");
	const std::string name(arguments[0].text());
	if(!session->step.empty()) wrong("the step " + name + " is inside the step " + session->step);
	if(!session->steps.insert(name).second)
		wrong("two steps are called " + name + ", and one would answer for the other");
	const bool back = session->call->takeBack == name;
	const std::size_t outside = std::exchange(session->acts, 0); // a step answered from memory counts nothing
	session->step = back ? name + ".undo" : name;
	std::optional<json> result = session->work->finished(name);
	if(!result && !session->call->takeBack.empty())
		wrong("the step " + session->call->takeBack + " isn't where it was, so it can't be taken back");
	if(back) {
		if(!arguments[2].isNil()) {
			const std::vector<lisp::Value> before = {given(result.value_or(json()))};
			(void)interpreter->call(arguments[2], before);
		}
		refuse(RefusalKind::Behind, std::string(stopWords)); // taken back: the rest of the workflow doesn't run
	}
	if(!result) {
		result = interpreter->toTree(interpreter->call(arguments[1], {}));
		session->work->finish(name, *result);
	}
	session->step.clear();
	session->acts = outside;
	return given(std::move(*result));
}

std::string Server::Impl::nextKey() const {
	return session->call->key.empty() ? "" : session->call->key + "." + session->step + std::to_string(++session->acts);
}

json Server::Impl::fromOutside(const std::string& name) const {
	session->looks.push_back({.model = std::string(outsideModel), .id = "", .where = json::object()});
	Request request;
	request.name = name;
	request.trace = session->trace;
	const Answer answer = environment.outside(session->viewer, request);
	if(const auto* refusal = std::get_if<Refusal>(&answer)) throw Refused(*refusal);
	return std::get<Result>(answer).value;
}

namespace {

/// A word that does something. Given the server, the interpreter and its arguments.
using WordCall = lisp::Value (*)(Server::Impl&, lisp::Interpreter&, std::span<const lisp::Value>);

/// Fails in a workflow, outside its steps: it runs again from the top after a stop, so whatever may answer otherwise
/// the second time belongs in a step, whose answer is remembered. @param run The run. @param word The word.
void expectStep(const Session& run, const std::string& word) {
	if(run.doing == Doing::Working && run.step.empty() && run.call->definition->kind == "defworkflow")
		wrong("in a workflow, " + word + " belongs in a step");
}

// NOLINTBEGIN(misc-const-correctness): every word below is a WordCall, which is given the server to change
/// `%read`: `viewer.table`, `data.menu`, `it.state`. @param server The server. @param arguments The word's. @return Its
/// value.
lisp::Value readWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> arguments) {
	const std::string path(arguments.empty() ? "" : arguments[0].text());
	std::vector<std::string> names;
	for(std::size_t from = 0; from <= path.size();) {
		const std::size_t dot = std::min(path.find('.', from), path.size());
		names.push_back(path.substr(from, dot - from));
		from = dot + 1;
	}
	const std::string root = names.front();
	names.erase(names.begin());
	const Session& run = *server.session;
	if(root == "viewer") return server.given(valueAt(run.viewerJson, names));
	if(root == "it" || root == "was") return server.given(valueAt(run.facts.value(root, json()), names));
	expectStep(run, "data");
	if(names.empty()) wrong("data is read by a query's name: data.menu");
	const auto query = server.program->queries().find(names.front());
	const bool own = query != server.program->queries().end();
	if(!own && !server.environment.outside) wrong("there is no query \"" + names.front() + "\"");
	const json value =
	    own ? server.ask(query->second, json::object(), nullptr) : server.fromOutside(names.front());
	names.erase(names.begin());
	return server.given(valueAt(value, names));
}

/// `(record "orders" id)`: one record, with the other ends of its references. @param server The server. @param
/// arguments The word's. @return Its value.
lisp::Value recordWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> arguments) {
	expectStep(*server.session, "(record ...)");
	const WordArguments given(arguments);
	const std::string model = textAt(given, 0, "the model");
	if(!server.program->models().contains(model)) wrong("there is no model \"" + model + "\"");
	if(given.values.size() < 2 || given.values[1].isNil()) return {};
	return server.given(server.readable(model, textAt(given, 1, "the record's id")));
}

/// Fails unless a command runs. @param server The server. @param word The word.
void expectWriting(const Server::Impl& server, const char* word) {
	if(server.session->doing != Doing::Writing || server.session->asSystem)
		wrong(std::string("(") + word + " ...) writes a record, and only a command does: run one");
}

/// The fields a write is given. @param to The interpreter. @param given The word's arguments. @return They.
json fieldsOf(lisp::Interpreter& to, const WordArguments& given) {
	const auto fields = given.named.find("fields");
	return fields == given.named.end() ? json() : to.toTree(fields->second);
}

/// The record a write is about. @param given The word's arguments. @return Its id.
std::string idOf(const WordArguments& given) {
	const auto id = given.named.find("id");
	if(id == given.named.end() || id->second.kind() != lisp::Kind::String) wrong("the record's :id is missing");
	return std::string(id->second.text());
}

/// `(insert "orders" :fields {...})`: a new record. @param server The server. @param to The program. @param arguments
/// The word's. @return Its value.
lisp::Value insertWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	expectWriting(server, "insert");
	const WordArguments given(arguments);
	return server.given(server.insert(textAt(given, 0, "the model"), fieldsOf(to, given)));
}

/// `(update-record "orders" :id id :fields {...})`: a record changed. @param server The server. @param to The program.
/// @param arguments The word's. @return Its value.
lisp::Value updateWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	expectWriting(server, "update-record");
	const WordArguments given(arguments);
	return server.given(server.update(textAt(given, 0, "the model"), idOf(given), fieldsOf(to, given)));
}

/// `(delete "lines" :id id)`: a record gone. @param server The server. @param arguments The word's. @return Its value.
lisp::Value deleteWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> arguments) {
	expectWriting(server, "delete");
	const WordArguments given(arguments);
	server.remove(textAt(given, 0, "the model"), idOf(given));
	return {};
}

/// What a word leaves for others: a message, the empty object if it says none. @param to The program.
/// @param given The word's arguments. @return It.
json messageOf(lisp::Interpreter& to, const WordArguments& given) {
	return given.values.size() < 2 ? json::object() : to.toTree(given.values[1]);
}

/// `publish`, `enqueue` and `start`. @tparam kind What is left. @param server The server. @param to The program.
/// @param arguments The word's. @return Nothing.
template <int kind>
lisp::Value leaveWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	static constexpr std::array names = {"topic", "queue", "workflow"};
	if(server.session->doing == Doing::Reading || server.session->asSystem)
		wrong("a query tells nobody and starts nothing: only a command, or work, does");
	expectStep(*server.session, std::string("what leaves for a ") + names[kind]);
	const WordArguments given(arguments);
	server.leave(names[kind], textAt(given, 0, "its name"), messageOf(to, given));
	return {};
}

/// `(run markPaid {...})`: a command, from work. @param server The server. @param to The program. @param arguments The
/// word's. @return Its value.
lisp::Value runWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	const WordArguments given(arguments);
	const std::string name = textAt(given, 0, "the command");
	const Session& run = *server.session;
	if(run.doing != Doing::Working)
		wrong("(run " + name + " ...) is for work: a command is one transaction, so call the function that does it");
	expectStep(run, "(run " + name + " ...)");
	Request request;
	request.verb = Verb::Run;
	request.name = name;
	request.with = messageOf(to, given);
	request.trace = run.trace;
	const auto key = given.named.find("key");
	if(key != given.named.end() && key->second.kind() == lisp::Kind::String) request.key = key->second.text();
	else request.key = server.nextKey();
	const bool own = !server.environment.outside || server.program->commands().contains(name);
	const Answer answer =
	    own ? server.runCommand(run.viewer, request) : server.environment.outside(run.viewer, request);
	if(const auto* refusal = std::get_if<Refusal>(&answer)) throw Refused(*refusal);
	return server.given(std::get<Result>(answer).value);
}

/// `(now)`: the time the call began, in ms since 1970. @param server The server. @return Its value.
lisp::Value nowWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> /*arguments*/) {
	expectStep(*server.session, "(now)");
	return lisp::Value::integer(server.session->now);
}

/// `(today :zone "Europe/Rome")`: the day on a calendar there. @param server The server. @param to The program. @param
/// arguments The word's. @return Its value.
lisp::Value todayWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	expectStep(*server.session, "(today)");
	const WallTime wall = wallOf(server.session->now, zoneOf(WordArguments(arguments)));
	return to.makeString(std::format("{:04}-{:02}-{:02}", wall.year, wall.month, wall.day));
}

/// `(hour (now) :zone "Europe/Rome")`: the hour on a clock there. @param server The server. @param arguments The
/// word's. @return Its value.
lisp::Value hourWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> arguments) {
	const WordArguments given(arguments);
	expectStep(*server.session, "(hour)");
	const bool said = !given.values.empty() && given.values[0].isNumber();
	const std::int64_t moment = said ? static_cast<std::int64_t>(given.values[0].asDouble()) : server.session->now;
	return lisp::Value::integer(wallOf(moment, zoneOf(given)).hour);
}

/// `(refuse)`: a middleware lets the call go no further. @return Its value.
lisp::Value refuseWord(Server::Impl& /*server*/, lisp::Interpreter& /*to*/,
                       std::span<const lisp::Value> /*arguments*/) {
	refuse(RefusalKind::Rule, ""); // the middleware that says so gives its sentence
}

/// `(log :info "A payment arrived." {...})`: a line for whoever runs the server. @param server The server. @param to
/// The program. @param arguments The word's. @return Its value.
lisp::Value logWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	if(arguments.size() < 2 || arguments[0].kind() != lisp::Kind::Keyword) wrong("(log :info \"A sentence.\" {...})");
	const json fields = arguments.size() > 2 ? to.toTree(arguments[2]) : json::object();
	const std::string message(arguments[1].text().substr(0, 1024));
	if(server.environment.observer)
		server.environment.observer->logged(std::string(arguments[0].text()), message, fields, server.session->trace);
	return {};
}

/// `(request "payments.charge" :with {...})`: a connection's operation, from work. @param server The server. @param to
/// The program. @param arguments The word's. @return Its value.
lisp::Value requestWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> arguments) {
	if(!server.session->work) wrong("a command calls no other system: enqueue it, or start a workflow");
	const WordArguments given(arguments);
	const auto with = given.named.find("with");
	const std::string name = textAt(given, 0, "the operation");
	expectStep(*server.session, "(request \"" + name + "\" ...)");
	return server.given(
	    server.session->work->request(name, with == given.named.end() ? json::object() : to.toTree(with->second)));
}

/// `(step-key)`: the same each time a step, or a worker's message, is tried. @param server The server. @param to The
/// program. @return Its value.
lisp::Value stepKeyWord(Server::Impl& server, lisp::Interpreter& to, std::span<const lisp::Value> /*arguments*/) {
	const WorkCall* const call = server.session->call;
	if(!server.session->work || !call) wrong("(step-key) is for a worker, or a workflow's step");
	if(server.session->step.empty()) {
		if(call->definition->kind != "defworker") wrong("(step-key) is for a worker, or a workflow's step");
		return to.makeString(call->key);
	}
	return to.makeString(server.session->work->stepKey(server.session->step));
}

/// What `step` becomes: a workflow's step, remembered once it is done. @param server The server. @param arguments The
/// word's. @return Its value.
lisp::Value stepWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> arguments) {
	return server.step(arguments);
}

/// `(deleted? it)`: whether the command took the record away. @param server The server. @return Its value.
lisp::Value deletedWord(Server::Impl& server, lisp::Interpreter& /*to*/, std::span<const lisp::Value> /*arguments*/) {
	return lisp::Value::boolean(server.session->deleted);
}
// NOLINTEND(misc-const-correctness)

/// What each of the words does, in the order of hostWords.
constexpr std::array<WordCall, hostWords.size()> calls = {
    readWord, recordWord, insertWord, updateWord, deleteWord, leaveWord<0>, leaveWord<1>, leaveWord<2>, runWord,
    nowWord,  todayWord,  hourWord,   refuseWord, logWord,    requestWord,  stepKeyWord,  stepWord,     deletedWord};

} // namespace

void Server::Impl::defineWords(lisp::Interpreter& to) {
	for(const std::string_view name : hostVariables) to.addAppVariable(std::string(name));
	for(std::size_t i = 0; i < hostWords.size(); ++i) {
		lisp::Primitive primitive;
		primitive.capability = "server";
		primitive.call = [this, call = calls[i]](lisp::Interpreter& in, std::span<const lisp::Value> arguments) {
			if(!session) throw lisp::Refusal("nothing runs");
			try {
				return call(*this, in, arguments);
			} catch(const Refused& refused) {
				if(!session->refused) session->refused = refused.refusal();
			} catch(const lisp::LispError&) {
				throw;
			} catch(const std::exception& error) { // the store's, a connection's: nothing of it is the caller's to see
				if(!session->refused) session->refused = Refusal{.kind = RefusalKind::Failed, .message = error.what()};
			}
			throw lisp::Refusal(session->refused->message.empty() ? std::string(stopWords) : session->refused->message);
		};
		to.definePrimitive(std::string(hostWords[i]), std::move(primitive));
	}
}

} // namespace affresco::server
