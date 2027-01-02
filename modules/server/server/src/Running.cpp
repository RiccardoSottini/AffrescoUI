/// @file
/// Commands: one transaction, one journal entry, and the messages written with them (Runtime.hpp).

#include "Runtime.hpp"

#include "affresco/server/Schedule.hpp"

#include <algorithm>
#include <format>

namespace affresco::server {

namespace {

/// Where a request names a record. @param value The arguments. @param id The record. @param at The place so far.
/// @return The place, or "".
std::string placeOfId(const json& value, const std::string& id, const std::string& at) {
	if(value.is_string()) return value == id ? at : "";
	if(!value.is_structured()) return "";
	std::size_t index = 0;
	for(const auto& [key, member] : value.items()) {
		const std::string inner =
		    value.is_array() ? std::format("{}[{}]", at, index++) : std::string(at).append(".").append(key);
		if(std::string found = placeOfId(member, id, inner); !found.empty()) return found;
	}
	return "";
}

/// Turns what a store refuses into words, where it is caught. @param error It.
/// @throws Refused Or the error itself, for a fault of the program.
[[noreturn]] void refuseData(const data::DataError& error) {
	const std::string& code = error.code();
	Refusal refusal{.kind = RefusalKind::Rule, .message = "", .at = "", .rule = code, .mustHold = true};
	if(code == "unique") refusal.message = "There is one with that value already.";
	else if(code == "reference") refusal.message = "Something else still needs it, or it needs something that is gone.";
	else if(code == "changed") refusal.message = "It was changed since, so it stays.";
	else if(code == "limit") {
		refusal = {.kind = RefusalKind::Limit, .message = "The server keeps no more of these."};
	} else {
		throw;
	}
	throw Refused(std::move(refusal));
}

/// Does something to the store, and says in words what it refuses. @param act It. @return What it gives.
template <typename Act> auto stored(const Act& act) {
	try {
		return act();
	} catch(const data::DataError& error) {
		refuseData(error);
	}
}

/// The fields of a record a write names. @param fields The write. @return Their names.
std::set<std::string> namesOf(const json& fields) {
	std::set<std::string> names;
	for(const auto& [name, value] : fields.items()) names.insert(name);
	return names;
}

/// Adds what a queue asks of its messages: their order, a wait before the first try, no repeats. @param message The
/// message. @param queue The queue's resource.
void asQueued(data::Message& message, const Definition& queue) {
	if(const std::string by = queue.options.value("orderBy", ""); !by.empty() && message.body.is_object())
		if(const auto value = message.body.find(by); value != message.body.end()) message.order = value->dump();
	message.due = message.time + durationOf(queue.options.value("delay", "")).value_or(0);
	message.dedupe = durationOf(queue.options.value("dedupe", "")).value_or(0);
}

} // namespace

void Server::Impl::wrote(const std::string& model, const std::string& id, const json& was, const json& it) const {
	session->written.try_emplace({model, id}, Written{was, nullptr}).first->second.it = it;
	session->records.insert_or_assign({model, id}, it);
}

json Server::Impl::insert(const std::string& model, json fields) {
	const auto kind = program->models().find(model);
	if(kind == program->models().end()) refuse(RefusalKind::Failed, "There is no model \"" + model + "\" to write.");
	if(!fields.is_object()) refuse(RefusalKind::Failed, "insert takes :fields, a map.");
	json written = json::object();
	for(auto& [name, value] : fields.items())
		if(!value.is_null()) written[name] = std::move(value);
	if(!written.contains("id")) written["id"] = kind->second.one + "_" + environment.ids();
	const json record = stored([&] { return records().insert(model, written, session->viewer.id); });
	std::set<std::string> names = namesOf(written);
	names.erase("id");
	const auto id = record["id"].get<std::string>();
	wrote(model, id, nullptr, record);
	mayWrite(model, nullptr, record, names);
	return readable(model, id);
}

json Server::Impl::update(const std::string& model, const std::string& id, const json& fields) {
	if(!program->models().contains(model)) refuse(RefusalKind::Failed, "There is no model \"" + model + "\" to write.");
	if(!fields.is_object()) refuse(RefusalKind::Failed, "update-record takes :fields, a map.");
	const json was = fetch(model, id);
	if(was.is_null()) refuseMissing("");
	const json it = stored([&] { return records().update(model, id, fields, session->viewer.id); });
	wrote(model, id, was, it);
	mayWrite(model, was, it, namesOf(fields));
	return readable(model, id);
}

void Server::Impl::remove(const std::string& model, const std::string& id) {
	if(!program->models().contains(model)) refuse(RefusalKind::Failed, "There is no model \"" + model + "\" to write.");
	const json was = fetch(model, id);
	if(was.is_null()) refuseMissing("");
	mayWrite(model, was, nullptr, {});
	stored([&] {
		records().remove(model, id, session->viewer.id);
		return 0;
	});
	wrote(model, id, was, nullptr);
}

void Server::Impl::leave(const std::string& kind, const std::string& name, json body) const {
	const char* word = kind == "topic" ? "deftopic" : kind == "queue" ? "defresource" : "defworkflow";
	const Definition* definition = program->find(word, name);
	if(!definition || (kind == "queue" && definition->options.value("is", "") != "queue"))
		refuse(RefusalKind::Failed, "There is no " + kind + " \"" + name + "\".");
	if(kind != "queue") {
		const std::vector<Argument> types = Program::typed(*definition, kind == "topic" ? "fields" : "arguments");
		if(const std::optional<Refusal> wrong = checkShape(types, body, name))
			refuse(RefusalKind::Failed, wrong->message, wrong->at);
	}
	if(body.dump().size() > program->bounds().bodyKb * 1024)
		refuse(RefusalKind::Limit, "A message to \"" + name + "\" is too large.");
	data::Message message;
	message.kind = kind;
	message.name = name;
	message.id = environment.ids();
	message.body = std::move(body);
	message.viewer = session->viewer.id;
	message.trace = session->trace;
	message.time = session->now;
	message.due = session->now;
	if(kind == "queue") asQueued(message, *definition);
	if(session->doing != Doing::Working) {
		session->messages.push_back(std::move(message));
		return;
	}
	const std::string key = nextKey(); // work has no transaction of its own: what it leaves is kept at once, and once
	if(records().ran(session->viewer.id, key)) return;
	session->messages.push_back(std::move(message));
	records().begin();
	(void)commit({.command = session->call->definition->name, .viewer = session->viewer.id, .key = key});
	session->messages.clear();
}

std::uint64_t Server::Impl::commit(const data::RunNote& note) const {
	data::RunNote kept = note;
	kept.agent = session->viewer.agent;
	if(session->standing) kept.chain = session->standing->chain();
	kept.commit = program->commit();
	kept.trace = session->trace;
	const std::uint64_t version = records().commit(kept, session->messages);
	if(!environment.observer) return version;
	this->note("store " + (program->models().empty() ? "main" : program->models().begin()->second.store), "",
	           {{"reads", session->records.size()}, {"writes", session->written.size()}});
	this->note("journal", "", {{"entry", version}});
	std::map<std::string, std::size_t> sent;
	for(const data::Message& message : session->messages) ++sent[message.kind + " " + message.name];
	for(const auto& [what, count] : sent) this->note(what, "sent", {{"messages", count}});
	if(!session->messages.empty()) environment.observer->queued();
	return version;
}

Result Server::Impl::command(const Command& command, const Request& request) {
	json arguments = request.with;
	checkArguments(command.arguments, arguments);
	before(Verb::Run, command, command.arguments, arguments);
	session->doing = Doing::Writing;
	Records& store = records();
	store.begin();
	try {
		std::vector<json> given;
		given.reserve(command.parameters.size());
		for(const std::string& parameter : command.parameters) given.push_back(arguments.value(parameter, json()));
		const json value = run(command.function, given);
		if(session->refused) throw Refused(*session->refused); // even if the program went on after it
		checkHolds();
		Result result;
		if(!command.returns.empty() && !value.is_null()) {
			const std::string id = value.is_object()   ? value.value("id", "")
			                       : value.is_string() ? value.get<std::string>()
			                                           : "";
			(void)session->turnTo("read"); // what the caller is given is what it may read
			const json record = fetch(command.returns, id);
			result.value = shaped(command.returns, {record}, nullptr).front();
		}
		if(command.undo) result.undo = environment.ids() + environment.ids();
		data::RunNote note;
		note.command = command.name;
		note.viewer = session->viewer.id;
		note.key = session->ownKey(request.key);
		note.undo = result.undo;
		note.result = result.value;
		result.version = commit(note);
		return result;
	} catch(Refused& refused) {
		store.rollback();
		Refusal refusal = refused.refusal();
		if(refusal.mustHold) refusal.at = placeOfId(request.with, refusal.at, "with");
		throw Refused(std::move(refusal));
	} catch(...) {
		store.rollback();
		throw;
	}
}

data::RunNote Server::Impl::undoable(const std::string& token) {
	Session& run = *session;
	std::optional<data::RunNote> done = records().runOf(token);
	if(!done || done->viewer != run.viewer.id || done->agent != run.viewer.agent) refuseMissing("undo");
	if(!run.holders.empty() && done->chain != run.standing->chain()) refuseMissing("undo"); // another's grant
	if(!run.allows(done->command)) refuseMissing("undo");
	const auto found = program->commands().find(done->command);
	if(found == program->commands().end() || !found->second.undo) refuseMissing("undo");
	const Command& command = found->second;
	if(!command.undoWhile) return std::move(*done);
	run.asSystem = true;
	const json record = fetch(command.returns, done->result.is_object() ? done->result.value("id", "") : "");
	if(record.is_null() || !holds(*command.undoWhile, factsOf(command.returns, record)).value_or(false))
		throw Refused({.kind = RefusalKind::Rule,
		               .message = "It is too late to take this back: " + command.about,
		               .at = "undo",
		               .rule = done->command,
		               .mustHold = true});
	run.asSystem = false;
	return std::move(*done);
}

Answer Server::undo(const Viewer& viewer, const std::string& token, const std::string& key) {
	Impl& impl = *impl_;
	if(impl.environment.beside && Beside::names(token)) return impl.environment.beside->undo(*this, viewer, token, key);
	Session run = impl.begun(viewer, "");
	const Impl::Entered entered(impl, run);
	std::vector<std::string> models;
	const Answer answer = impl.answered(run, "undo", "", [&] {
		if(viewer.id.empty()) refuse(RefusalKind::SignIn, "Sign in first.");
		impl.checkPace(viewer);
		const std::string own = run.ownKey(key);
		if(const std::optional<data::RunNote> first = impl.records().ran(viewer.id, own))
			return Result{.value = first->result, .version = first->version, .undo = {}, .again = true};
		const data::RunNote done = impl.undoable(token);
		Spent spent(impl.environment, run);
		impl.records().begin();
		try {
			// Every record is as the run left it, and goes back to what held before it: no rule is asked again
			for(const RecordName& name : stored([&] { return impl.records().takeBack(done, viewer.id); }))
				models.push_back(name.first);
			data::RunNote note;
			note.command = "undo " + done.command;
			note.viewer = viewer.id;
			note.key = own;
			Result back{.value = nullptr, .version = impl.commit(note), .undo = {}, .again = false};
			spent.keep();
			return back;
		} catch(...) {
			impl.records().rollback();
			throw;
		}
	});
	if(!std::holds_alternative<Result>(answer)) return answer;
	impl.tellWatches(nullptr, &models);
	if(impl.environment.beside) impl.environment.beside->moved(*this);
	return answer;
}

} // namespace affresco::server
