/// @file
/// server::Server: the pipeline every call goes through (Server.hpp, Runtime.hpp).

#include "Runtime.hpp"

#include <affresco/core/Sha256.hpp>

#include <algorithm>

namespace affresco::server {

/* Work */

json Work::request(const std::string& operation, const json&) {
	throw std::runtime_error("nothing here calls other systems: \"" + operation + "\"");
}
std::optional<json> Work::finished(const std::string&) { return std::nullopt; }
void Work::finish(const std::string&, const json&) {}
std::string Work::stepKey(const std::string& step) { return step; }

/* Impl */

Server::Impl::Entered::Entered(Impl& impl, Session& session)
    : impl_(impl), before_(impl.session), budget_(impl.interpreter->budget()), until_(impl.until) {
	impl_.session = &session;
	const Bounds& bounds = impl_.program->bounds();
	impl_.interpreter->setBudget({.operations = bounds.operations, .bytes = bounds.bytes});
	impl_.until =
	    impl_.environment.stopwatch && session.doing != Doing::Working ? impl_.worked() + bounds.runMs * 1000 : 0;
}

std::int64_t Server::Impl::worked() const {
	return environment.stopwatch() - (environment.waited ? environment.waited() : 0);
}

Server::Impl::Entered::~Entered() {
	impl_.session = before_;
	impl_.interpreter->setBudget(budget_);
	impl_.until = until_;
}

std::unique_ptr<lisp::Interpreter> Server::Impl::loaded(const Program& from) {
	lisp::Limits limits;
	limits.budget = {.operations = 20000000, .bytes = std::size_t{256} << 20U}; // a load's: a run has its own
	auto made = std::make_unique<lisp::Interpreter>(limits);
	defineWords(*made);
	made->setPure(true); // macros run now, and values are worked out: neither reaches anything
	try {
		from.load(*made);
		made->workOutDefinitions();
	} catch(const lisp::LispError& error) {
		throw ProgramError({{true, error.message(), error.file(), error.line(), error.column(), error.definition()}});
	}
	made->setPure(false);
	made->setDeadline([this] { return until != 0 && worked() > until; });
	return made;
}

Records& Server::Impl::storeOf(const Program& of) const {
	const std::string name = of.models().empty() ? "main" : of.models().begin()->second.store;
	for(const auto& [model, definition] : of.models())
		if(definition.store != name)
			throw ProgramError(
			    {{true,
				  "its records are in \"" + definition.store + "\", others in \"" + name +
				      "\": a server keeps its records in one store, so that a command is one transaction",
				  definition.file, definition.line, definition.column, model}});
	const auto store = environment.stores.find(name);
	if(store == environment.stores.end() || !store->second)
		throw ProgramError({{true, "nothing provides the store \"" + name + "\" here", "", 0, 0, name}});
	return *store->second;
}

Session Server::Impl::sessionFor(const Viewer& viewer, const std::string& trace) const {
	Session made;
	made.viewer = viewer;
	made.viewerJson = viewer.toJson();
	made.trace =
	    trace.empty() ? sha256::hex(environment.ids()).substr(0, 32) : trace; // as W3C Trace Context writes one
	made.now = environment.clock();
	return made;
}

const std::vector<std::string>& Server::Impl::rolesNow(const Viewer& viewer) {
	constexpr std::size_t most = 10000;
	if(environment.roles) return rolesElsewhere = environment.roles(viewer); // its records say nothing of them
	const std::uint64_t version = records().version();
	if(rolesKnown.size() > most) rolesKnown.clear();
	auto& [at, roles] = rolesKnown.try_emplace(json{viewer.id, viewer.way, viewer.names}.dump()).first->second;
	if(at == version + 1) return roles; // kept as one more than the version: 0 is never read
	std::vector<std::string> now = rolesGiven(viewer);
	at = version + 1;
	return roles = std::move(now);
}

Session Server::Impl::begun(const Viewer& viewer, const std::string& trace) {
	Session made = sessionFor(viewer, trace);
	if(viewer.grant.empty()) return made;
	if(environment.grants) made.standing = environment.grants->standing(viewer.grant, made.now);
	std::vector<std::string>& roles = made.viewer.roles;
	const auto end = [&] {
		made.ended = true;
		roles.clear();
		made.viewerJson = made.viewer.toJson();
		return std::move(made);
	};
	if(!made.standing || made.standing->links.empty() || !made.standing->fits(*program)) return end();
	const std::vector<std::string>& now = rolesNow(viewer);
	std::erase_if(roles, [&](const std::string& role) { return !std::ranges::contains(now, role); });
	const std::vector<Link>& links = made.standing->links;
	const bool narrowed = std::ranges::any_of(links, [](const Link& link) { return link.when.has_value(); });
	made.viewer.part = narrowed || !made.standing->allows("read");
	made.viewer.whole = !narrowed && !made.standing->counted &&
	                    std::ranges::none_of(links, [](const Link& link) { return link.may.has_value(); });
	constexpr std::string_view agent = "agent/";
	bool first = true;
	for(const Link& link : made.standing->links) {
		if(!first) made.holders.push_back({roles, made.viewer.toJson(), {}});
		// Whoever acts on what was handed on isn't who they act for: they read no private field, and decide nothing
		if(link.to.starts_with(agent)) made.viewer.agent = link.to.substr(agent.size());
		else if(!first) made.viewer.agent = link.to;
		first = false;
		if(!link.roles.empty())
			std::erase_if(roles, [&](const std::string& role) { return !std::ranges::contains(link.roles, role); });
	}
	if(roles.empty()) return end();
	made.viewerJson = made.viewer.toJson();
	if(!made.holders.empty()) made.said["through"] = made.viewer.agent;
	return made;
}

namespace {

/// The span of a call, begun. @param environment Whose observer is told: the run takes the trace it gives.
/// @param run Whose. @param what Its name. @param about Its sentence. @return It.
Span spanOf(const Environment& environment, Session& run, const std::string& what, const std::string& about) {
	Span span;
	span.name = what;
	span.trace = run.trace;
	span.about = about;
	span.started = run.now;
	span.role = run.viewer.roles.empty() ? "" : run.viewer.roles.front();
	span.binding = run.binding;
	if(!environment.observer) return span;
	if(std::string trace = environment.observer->began(span); !trace.empty()) span.trace = run.trace = std::move(trace);
	return span;
}

/// Where something failed, without its text, which may quote a value. @param error What was thrown. @return It
/// (Span::failedAt).
json placeOf(const std::exception& error) {
	if(const auto* lisp = dynamic_cast<const lisp::LispError*>(&error))
		return {
		    {"kind", "program"}, {"file", lisp->file()}, {"line", lisp->line()}, {"definition", lisp->definition()}};
	if(const auto* data = dynamic_cast<const data::DataError*>(&error))
		return {{"kind", "store"}, {"code", data->code()}};
	return {{"kind", "engine"}};
}

} // namespace

Answer Server::Impl::answered(Session& run, const std::string& what, const std::string& about,
                              const std::function<Result()>& body) const {
	Span span = spanOf(environment, run, what, about);
	const std::int64_t from = environment.stopwatch ? environment.stopwatch() : 0;
	std::optional<Answer> answer;
	const auto refused = [&](Refusal refusal, const std::exception& error) {
		if(refusal.kind ==
		   RefusalKind::Failed) { // whoever runs the server is told why; the caller, which trace to quote
			span.failure = error.what();
			span.failedAt = placeOf(error);
			refusal = {.kind = RefusalKind::Failed, .message = "The server couldn't do this, and nothing was written."};
			refusal.trace = run.trace;
		}
		span.attributes["kind"] = nameOf(refusal.kind);
		if(!refusal.rule.empty()) span.attributes["rule"] = refusal.rule;
		if(refusal.kind == RefusalKind::Missing) { // what would have let it through: never told to the caller
			std::set<std::string> asked;
			for(const auto& [model, rules] : run.letting)
				for(const Rule* rule : rules) asked.insert(rule->name);
			span.attributes["rules"] = asked;
		}
		answer = std::move(refusal);
	};
	try {
		if(run.ended) refuse(RefusalKind::SignIn, "What let you in has ended.");
		answer = body();
	} catch(const Refused& error) {
		refused(error.refusal(), error);
	} catch(const lisp::LispError& error) {
		if(run.refused) refused(*run.refused, error);
		else if(error.exhausted())
			refused({.kind = RefusalKind::Limit, .message = "This takes more work than one call may."}, error);
		else refused({.kind = RefusalKind::Failed, .message = ""}, error);
	} catch(const std::exception& error) {
		refused({.kind = RefusalKind::Failed, .message = ""}, error);
	}
	span.microseconds = environment.stopwatch ? environment.stopwatch() - from : 0;
	span.attributes.update(run.said);
	if(environment.observer) environment.observer->ended(span);
	return std::move(*answer);
}

void Server::Impl::note(const std::string& what, const std::string& outcome, const json& numbers) const {
	if(environment.observer) environment.observer->noted(what, outcome, numbers);
}

void Server::Impl::noteRule(const Rule& rule) const {
	if(environment.observer && session->noted.insert(rule.name).second) note("rule " + rule.name, "may");
}

void Server::Impl::countWatches(const std::string& name, int more) {
	std::size_t& count = watching[name];
	count =
	    more < 0 ? count - std::min(count, static_cast<std::size_t>(-more)) : count + static_cast<std::size_t>(more);
	if(environment.observer) environment.observer->watching(name, count);
	if(count == 0) watching.erase(name);
}

namespace {

/// Checks how deep a value goes. @param value It. @param left Levels it may still have. @return Whether it fits.
bool shallow(const json& value, int left) {
	if(!value.is_structured()) return true;
	return left > 0 && std::ranges::all_of(value, [&](const json& member) { return shallow(member, left - 1); });
}

constexpr std::size_t maxKeyBytes = 200; ///< Of a caller's key, a name or an id.

/// Whether a text in a value, or a name, has a character 0 in it. @param value It, which isn't deep. @return true if
/// so.
// NOLINTNEXTLINE(misc-no-recursion): bounded, as shallow()
bool hasZero(const json& value) {
	constexpr char zero = '\0';
	if(value.is_string()) return value.get_ref<const std::string&>().contains(zero);
	if(value.is_array()) return std::ranges::any_of(value, hasZero);
	if(!value.is_object()) return false;
	return std::ranges::any_of(value.get_ref<const json::object_t&>(), [](const auto& member) {
		return member.first.contains(zero) || hasZero(member.second);
	});
}

} // namespace

void Server::Impl::checkCall(const Viewer& viewer, const Request& request) const {
	if(viewer.id.empty()) refuse(RefusalKind::SignIn, "Sign in first.");
	if(!request.with.is_object()) refuse(RefusalKind::Shape, "The arguments are an object, by name.", "with");
	if(!shallow(request.with, maxRequestDepth) || !shallow(request.pull, maxRequestDepth))
		refuse(RefusalKind::Limit, "This message nests too deeply.");
	if(request.with.dump().size() + request.pull.dump().size() > program->bounds().bodyKb * 1024 ||
	   request.key.size() > maxKeyBytes || request.name.size() > maxKeyBytes)
		refuse(RefusalKind::Limit, "This message is too large.");
	constexpr char zero = '\0'; // not every store can keep it in a text
	if(hasZero(request.with) || request.key.contains(zero) || request.node.contains(zero))
		refuse(RefusalKind::Shape, "A text can't have a character 0 in it.", "with");
}

void Server::Impl::checkPace(const Viewer& viewer) {
	if(!environment.paced) return;
	constexpr std::int64_t minute = 60000;
	const std::int64_t now = environment.clock();
	const auto old = [&](std::deque<std::int64_t>& runs) {
		while(!runs.empty() && runs.front() <= now - minute) runs.pop_front();
		return runs.empty();
	};
	if(paces.size() > 10000) std::erase_if(paces, [&](auto& entry) { return old(entry.second); });
	std::deque<std::int64_t>& runs = paces[viewer.id];
	(void)old(runs);
	if(runs.size() >= program->bounds().runsPerMinute) {
		Refusal refusal{.kind = RefusalKind::Limit, .message = "Too many in a minute: wait a little."};
		refusal.later = true;
		throw Refused(std::move(refusal));
	}
	runs.push_back(now);
}

namespace {

/// Finds the references in a value. @param type Its type. @param value It. @param at Its place.
/// @param found Given each reference's model, id and place.
void references(const data::Field& type, const json& value, const std::string& at,
                const std::function<void(const std::string&, const std::string&, const std::string&)>& found) {
	if(type.type == data::FieldType::Reference && value.is_string()) found(type.to, value.get<std::string>(), at);
	if(type.type == data::FieldType::List && type.of && value.is_array())
		for(std::size_t i = 0; i < value.size(); ++i)
			references(*type.of, value[i], at + "[" + std::to_string(i) + "]", found);
	if(type.type == data::FieldType::Object && value.is_object())
		for(const auto& [name, field] : type.fields)
			if(value.contains(name)) references(field, value[name], at + "." + name, found);
}

} // namespace

void Server::Impl::checkArguments(const std::vector<Argument>& arguments, json& values) {
	if(std::optional<Refusal> wrong = checkShape(arguments, values, "with")) throw Refused(std::move(*wrong));
	std::map<std::string, std::vector<std::pair<std::string, std::string>>> named; // at once, not one by one
	for(const Argument& argument : arguments)
		if(values.contains(argument.name))
			references(argument.type, values[argument.name], "with." + argument.name,
			           [&](const std::string& model, const std::string& id, const std::string& at) {
				           named[model].emplace_back(id, at);
			           });
	if(named.empty()) return;
	const std::string action = session->turnTo("read"); // a viewer names only what it may read
	for(const auto& [model, ids] : named) {
		std::vector<std::string> all;
		for(const auto& [id, at] : ids) all.push_back(id);
		fetchAll(model, all);
		for(const auto& [id, at] : ids) {
			const json& record = fetch(model, id);
			if(record.is_null() || !visible(model, record)) refuseMissing(at);
		}
	}
	(void)session->turnTo(action);
}

namespace {

/// A stage of a run that is timed: the observer is told when it begins, and when it goes out of scope.
class Stage {
public:
	/// Begins one. @param environment Whose observer. @param run The run. @param definition What runs.
	Stage(const Environment& environment, const Session& run, const Definition& definition)
	    : environment_(environment) {
		if(!environment_.observer) return;
		span_.name = definition.kind.substr(3) + " " + definition.name;
		span_.trace = run.trace;
		span_.about = definition.about;
		span_.started = run.now;
		(void)environment_.observer->began(span_);
		if(environment_.stopwatch) from_ = environment_.stopwatch();
	}
	// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory escapes, which ends the program anyway
	~Stage() {
		if(!environment_.observer) return;
		if(environment_.stopwatch) span_.microseconds = environment_.stopwatch() - from_;
		environment_.observer->ended(span_);
	}
	Stage(const Stage&) = delete;
	Stage& operator=(const Stage&) = delete;
	Stage(Stage&&) = delete;
	Stage& operator=(Stage&&) = delete;
	/// Says that it refused the call. @param kind Why.
	void refused(RefusalKind kind) { span_.attributes["kind"] = nameOf(kind); }

private:
	const Environment& environment_; ///< Whose observer.
	Span span_;                      ///< What is told.
	std::int64_t from_ = 0;          ///< When it began, by the stopwatch.
};

} // namespace

bool Server::Impl::standsBefore(const Middleware& middleware, Verb verb, const std::string& name) const {
	if(!middleware.verbs.empty() && !middleware.verbs.contains(std::string(nameOf(verb)))) return false;
	if(!middleware.only.empty() && !middleware.only.contains(name)) return false;
	if(middleware.roles.empty()) return true;
	// One that stands before a role stands before whoever was handed something by it, the role left out
	const std::vector<std::string>& roles =
	    session->holders.empty() ? session->viewer.roles : session->holders.front().roles;
	return std::ranges::any_of(roles, [&](const std::string& role) { return middleware.roles.contains(role); });
}

void Server::Impl::before(Verb verb, const Definition& definition, const std::vector<Argument>& arguments,
                          json& values) {
	for(const Middleware& middleware : program->middleware()) {
		if(!standsBefore(middleware, verb, definition.name)) continue;
		Stage stage(environment, *session, middleware);
		const json call = {{"verb", nameOf(verb)}, {"name", definition.name}, {"arguments", values}};
		json returned;
		try {
			returned = run(middleware.function, {call});
		} catch(const lisp::LispError&) {
			if(!session->refused || session->refused->kind != RefusalKind::Rule || !session->refused->message.empty())
				throw;
			stage.refused(RefusalKind::Rule);
			throw Refused({.kind = RefusalKind::Rule,
			               .message = middleware.about,
			               .at = "",
			               .rule = middleware.name,
			               .mustHold = false,
			               .instead = middleware.instead});
		}
		if(!returned.is_object() || !returned.contains("arguments"))
			refuse(RefusalKind::Failed, "The middleware \"" + middleware.name + "\" returns the call, or refuses it.");
		if(returned["arguments"] == values) continue;
		values = std::move(returned["arguments"]);
		checkArguments(arguments, values);
	}
}

Spent::Spent(const Environment& environment, const Session& run) {
	if(!run.standing || !run.standing->counted) return;
	if(!environment.grants->spend(run.viewer.grant)) refuse(RefusalKind::Rule, "What you were given has no runs left.");
	grants_ = environment.grants.get();
	grant_ = run.viewer.grant;
}

Spent::~Spent() {
	if(!grants_) return;
	try {
		grants_->giveBack(grant_);
	} catch(const std::exception&) { // it stays counted: fewer runs than were given, never more
		grants_ = nullptr;
	}
}

Answer Server::Impl::runCommand(const Viewer& viewer, const Request& asked) {
	const Command* const now = program->command(asked.name);
	Request request = asked;
	if(now) request.name = now->name; // it may be the name it had before
	Session run = begun(viewer, request.trace);
	run.action = request.name;
	run.binding = request.binding;
	run.knows = request.knows;
	const Entered entered(*this, run);
	const bool offered = now && program->offers(*now, run.viewer.roles) && run.allows(now->name);
	Answer answer = answered(run, "run " + (offered ? request.name : ""), offered ? now->about : "", [&] {
		checkCall(viewer, request);
		if(!offered) refuseMissing("command");
		if(viewer.way != "work") checkPace(viewer);
		const std::string key = run.ownKey(request.key);
		if(const std::optional<data::RunNote> first = records().ran(viewer.id, key)) {
			if(first->command != request.name)
				refuse(RefusalKind::Shape, "This key was used for something else.", "key");
			return Result{.value = first->result, .version = first->version, .undo = first->undo, .again = true};
		}
		Spent spent(environment, run);
		Result done = command(*now, request);
		spent.keep();
		tellWatches(&run.written, nullptr); // it is kept: nothing here can refuse it any more
		return done;
	});
	return answer;
}

/* Server */

Server::Server(std::shared_ptr<const Program> program, Environment environment) : impl_(std::make_unique<Impl>()) {
	impl_->environment = std::move(environment);
	Records& store = impl_->storeOf(*program);
	impl_->interpreter = impl_->loaded(*program);
	store.follow(program->storeModels());
	impl_->program = std::move(program);
}

Server::~Server() = default;

const Program& Server::program() const noexcept { return *impl_->program; }

std::shared_ptr<const Program> Server::running() const noexcept { return impl_->program; }

std::uint64_t Server::version() const { return impl_->records().version(); }

void Server::use(std::shared_ptr<const Program> program) {
	Records& store = impl_->storeOf(*program);
	std::unique_ptr<lisp::Interpreter> next = impl_->loaded(*program);
	store.follow(program->storeModels()); // the last thing that can fail
	impl_->interpreter = std::move(next);
	impl_->olders.clear();
	impl_->program = std::move(program);
	impl_->rolesKnown.clear();
	impl_->endGrants(true); // before anyone is told anything by the new program
	std::vector<std::string> keys;
	for(const auto& [key, group] : impl_->groups) keys.push_back(key);
	for(const std::string& key : keys) (void)impl_->askAgain(key);
	impl_->endTopics();
	if(impl_->environment.beside) impl_->environment.beside->moved(*this);
}

Answer Server::Impl::readQuery(const Viewer& viewer, const Request& request) {
	Session run = begun(viewer, request.trace);
	run.binding = request.binding;
	run.knows = request.knows;
	const Entered entered(*this, run);
	const Query* const known = program->query(request.name);
	return answered(run,
	                "read " + (known                  ? known->name
	                           : request.node.empty() ? ""
	                                                  : "node"),
	                known ? known->about : "", [&] {
		                checkCall(viewer, request);
		                if(!run.allows("read")) refuseMissing(request.node.empty() ? "query" : "node");
		                Result result;
		                result.version = records().version();
		                result.value = read(request);
		                result.model = run.nodeModel;
		                return result;
	                });
}

Answer Server::call(const Viewer& viewer, const Request& request) {
	if(impl_->environment.beside && Beside::names(request.name))
		return impl_->environment.beside->call(*this, viewer, request);
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	const auto answer = [&] {
		return request.verb == Verb::Run ? impl_->runCommand(viewer, request) : impl_->readQuery(viewer, request);
	};
	const auto& around = impl_->environment.around;
	Answer given = around ? around(*this, viewer, request, answer) : answer();
	const auto* result = std::get_if<Result>(&given);
	if(impl_->environment.beside && request.verb == Verb::Run && result && !result->again)
		impl_->environment.beside->moved(*this);
	return given;
}

std::optional<Refusal> Server::checkShape(const std::vector<Argument>& arguments, json& values, const std::string& at) {
	const auto shape = [](std::string message, std::string place) {
		return Refusal{.kind = RefusalKind::Shape, .message = std::move(message), .at = std::move(place)};
	};
	if(!values.is_object()) return shape("The values are an object, by name.", at);
	for(const auto& [name, value] : values.items())
		if(!std::ranges::contains(arguments, name, &Argument::name))
			return shape("There is no \"" + name + "\" to give here.", at + "." + name);
	for(const Argument& argument : arguments) {
		const std::string place = at + "." + argument.name;
		const auto value = values.find(argument.name);
		if(value == values.end() || value->is_null()) {
			if(argument.type.defaultValue) values[argument.name] = *argument.type.defaultValue;
			else if(argument.type.required) return shape("\"" + argument.name + "\" is missing.", place);
			else if(value != values.end()) values.erase(argument.name);
			continue;
		}
		try {
			data::validateValue(argument.type, *value, place);
		} catch(const DocumentError& error) { // "with.lines[0].count: expected an integer, got 1.5"
			const std::string said = error.what();
			const std::size_t colon = said.find(": ");
			if(colon == std::string::npos) return shape(said, place);
			return shape(said.substr(colon + 2), said.substr(0, colon));
		}
	}
	return std::nullopt;
}

std::vector<std::string> Server::rolesOf(const Viewer& viewer) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	return impl_->rolesGiven(viewer);
}

std::vector<std::string> Server::Impl::rolesGiven(const Viewer& viewer) {
	if(environment.roles) return environment.roles(viewer);
	std::vector<std::string> roles;
	const json ways = program->server().options.value("signIn", json::object());
	if(viewer.id.empty() || !ways.contains(viewer.way)) return roles;
	const json gives = ways[viewer.way]["gives"];
	Session run = sessionFor(viewer, "");
	run.asSystem = true; // whose record it is isn't the viewer's to read
	const Entered entered(*this, run);
	for(const json& name : gives.is_array() ? gives : json::array({gives})) {
		const auto role = program->roles().find(name.get<std::string>());
		if(role == program->roles().end()) continue;
		if(role->second.from == "code") {
			if(viewer.way == "code") roles.push_back(role->first);
			continue;
		}
		Query query;
		static_cast<Definition&>(query) = role->second;
		query.from = role->second.from;
		query.where = role->second.where;
		query.one = true;
		if(!ask(query, json::object(), nullptr).is_null()) roles.push_back(role->first);
	}
	return roles;
}

Viewer Server::asNow(const Viewer& viewer) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	return impl_->begun(viewer, "").viewer;
}

bool Server::offers(const Viewer& viewer, const std::string& command) {
	if(Beside::names(command)) return impl_->environment.beside && impl_->environment.beside->offers(*this, viewer, command);
	const auto found = impl_->program->commands().find(command);
	return found != impl_->program->commands().end() && impl_->program->offers(found->second, viewer.roles);
}

void Server::stand(std::shared_ptr<Beside> beside) { impl_->environment.beside = std::move(beside); }

Viewer Server::acting(const Definition& definition) {
	Viewer viewer;
	viewer.id = definition.name;
	viewer.roles = {definition.options.value("as", "")};
	viewer.way = "work";
	return viewer;
}

Answer Server::perform(const WorkCall& call, Work& work) {
	const lisp::Interpreter::Transient region(*impl_->interpreter);
	Session run = impl_->begun(call.viewer, call.trace);
	run.doing = Doing::Working;
	run.work = &work;
	run.call = &call;
	const Impl::Entered entered(*impl_, run);
	return impl_->answered(run, call.definition->kind.substr(3) + " " + call.definition->name, call.definition->about,
	                       [&] {
		                       Result result;
		                       try {
			                       result.value = impl_->run(call.definition->function, call.arguments);
		                       } catch(const lisp::LispError&) {
			                       if(call.takeBack.empty() || !run.refused || run.refused->kind != RefusalKind::Behind)
				                       throw;
		                       }
		                       if(run.refused && call.takeBack.empty()) throw Refused(*run.refused);
		                       result.version = impl_->records().version();
		                       return result;
	                       });
}

} // namespace affresco::server
