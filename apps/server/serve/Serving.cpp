/// @file
/// A server program served (Serving.hpp).

#include "Serving.hpp"

#include "Collector.hpp"
#include "Parts.hpp"
#include "TelemetryFile.hpp"

#include <affresco/core/Folders.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/server/Cases.hpp>
#include <affresco/signin/Routes.hpp>
#include <affresco/telemetry/LineSink.hpp>
#include <affresco/telemetry/TableSink.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace affresco::serving {

namespace {

/// How the listener listens. @param infrastructure Where it runs. @param options How it is served.
/// @param program The program. @param ready See http::ServerOptions::ready. @return It.
http::ServerOptions listenerOf(const Infrastructure& infrastructure, const Options& options,
                               const server::Program& program, std::function<bool()> ready) {
	http::ServerOptions made;
	made.listen = infrastructure.listen;
	made.allowRemote = infrastructure.allowRemote;
	made.entry = entryOf(infrastructure);
	made.sessionCookie = std::string(signin::sessionCookie);
	made.ready = std::move(ready);
	made.limits = options.limits;
	made.limits.bodyBytes = program.bounds().bodyKb * 1024;
	const json origins = program.server().options.value("origins", json::array());
	for(const json& origin : origins)
		if(origin.is_string()) made.origins.push_back(origin.get<std::string>());
	return made;
}

/// Checks that a program can take another's place while the server runs: what was read as it started is the same.
/// @param was The program that runs. @param next The other. @throws std::runtime_error If it isn't, naming it.
void checkLasting(const server::Program& was, const server::Program& next) {
	const auto refuse = [](const std::string& what) {
		throw std::runtime_error("a server changes " + what + " when it starts again, not while it runs");
	};
	const auto says = [](const server::Program& of, const char* key) { return of.server().options.value(key, json()); };
	for(const char* key : {"serve", "origins", "spaces"}) // read as the server starts
		if(says(next, key) != says(was, key)) refuse(std::string("its :") + key);
	if(next.bounds().bodyKb != was.bounds().bodyKb) refuse("its :bodyKb");
	// The infrastructure said where each leads here, a sandbox or nowhere, and said nothing of another
	for(const server::Definition* connection : next.all("defconnection")) {
		const server::Definition* const before = was.find("defconnection", connection->name);
		if(!before) refuse("its connections, as with the new " + connection->name + ",");
		else if(connection->options.value("url", json()) != before->options.value("url", json()))
			refuse("the :url of its connection " + connection->name);
	}
}

} // namespace

std::string textOf(const std::filesystem::path& file) {
	constexpr std::uintmax_t most = 1U << 20U;
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(file, error);
	const std::ifstream in(file, std::ios::binary);
	if(!in || error) throw std::runtime_error("can't read " + file.string());
	if(size > most) throw std::runtime_error(file.string() + ": a file of an app holds at most 1 MiB");
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

std::filesystem::path callsFile(const std::filesystem::path& store) {
	if(store.empty()) return {};
	std::filesystem::path file = store;
	return file.replace_extension(".calls.sqlite");
}

namespace {

/// Whom each client of an app is for. @param app The app. @return The roles that its `:for` names, by the client.
decltype(ServerApp::audiences) audiencesOf(const json& app) {
	decltype(ServerApp::audiences) audiences;
	const json declared = app.value("clients", json::object());
	for(const auto& [name, client] : declared.items()) {
		const json roles = client.is_object() ? client.value("for", json::array()) : json::array();
		for(const json& role : roles)
			if(role.is_string()) audiences[name].push_back(role.get<std::string>());
	}
	return audiences;
}

} // namespace

ServerApp readApp(const std::filesystem::path& given) {
	const std::filesystem::path file =
	    std::filesystem::is_directory(given) ? notation::namedDocument(given, "app") : given;
	const json app = notation::readDocument(textOf(file), file);
	const json entry = app.is_object() ? app.value("server", json()) : json();
	if(!entry.is_string()) throw std::runtime_error(file.string() + ": the app has no :server");
	const std::filesystem::path server = file.parent_path() / entry.get<std::string>();
	if(!isWithin(server, file.parent_path()))
		throw std::runtime_error(file.string() + ": the app's :server is outside the app's folder");
	const json source = server::readServer(server);
	ServerApp read;
	read.folder = file.parent_path();
	read.id = app.value("id", "server");
	const bool plain = !read.id.empty() && read.id.size() <= 64 && std::ranges::all_of(read.id, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	});
	if(!plain) throw std::runtime_error(file.string() + ": the app's :id is letters, digits, - and _");
	read.clients = readClients(app, read.folder);
	read.audiences = audiencesOf(app);
	read.program = std::make_shared<const server::Program>(source, sha256::hex(source["program"].dump()).substr(0, 8));
	return read;
}

Serving::Serving(const ServerApp& app, Options options, std::vector<std::unique_ptr<Part>> parts)
    : infrastructure_(std::move(options.infrastructure)), telemetry_({.sample = infrastructure_.sample}),
      program_(app.program), parts_(std::move(parts)) {
	if(options.lines) telemetry_.add(std::make_shared<telemetry::LineSink>());
	const std::shared_ptr<telemetry::Table> table = openTelemetry(infrastructure_.store.file);
	telemetry_.add(std::make_shared<telemetry::TableSink>(
	    table, telemetry::TableSink::Bounds{.keepNanos = infrastructure_.keepMs * 1'000'000}));
	if(!infrastructure_.collector.empty())
		telemetry_.add(openCollector(infrastructure_.collector, app.program->server().name));
	for(const std::string& note : infrastructure_.notes)
		telemetry_.say(telemetry::Level::warn, note, {}, app.program->commit());
	lookForSecrets(*app.program);
	if(!options.clock) options.clock = server::realEnvironment().clock;
	watched_ = std::make_shared<server::Watched>(telemetry_);
	if(infrastructure_.store.isShared())
		neighbours_ = std::make_unique<Neighbours>(infrastructure_, *app.program, telemetry_, options.staying);
	if(!options.signIn.clock) options.signIn.clock = options.clock;
	signIn_ = std::make_shared<signin::SignIn>(signin::openVault(infrastructure_.store, infrastructure_.signing),
	                                           options.signIn);
	home_ = std::make_unique<server::Home>([&] { return made(app, options.given, options.clock); });
	home_->everyMoment([this, clock = options.clock](server::Server& server) {
		server.endGrants();
		tidyCalls(clock());
	});
	signIn_->whenEnded([this] { (void)home_->post([](server::Server& server) { server.endGrants(); }); });
	try {
		const auto routes = std::make_shared<http::Router>();
		Running running{infrastructure_,
		                app.program,
		                *home_,
		                *store_,
		                *watched_,
		                signIn_,
		                telemetry_,
		                options.clock,
		                *routes,
		                bindings_,
		                [this](server::Server& server, const std::shared_ptr<const server::Program>& program) {
			                change(server, program);
		                },
		                links_,
		                app.folder,
		                infrastructure_.store.file.empty() ? table : openTelemetry(infrastructure_.store.file),
		                neighbours_.get(),
		                options.staying.lease * 4};
		addOwnQueries(running);
		for(const auto& part : parts_) part->join(running);
		addRoutes(*app.program, *routes);
		listener_ = std::make_unique<http::Server>(routes, listenerOf(infrastructure_, options, *app.program, [this] {
			                                           return !stopping_ && (!neighbours_ || neighbours_->isThere()) &&
													          home_->awake(std::chrono::seconds(3));
		                                           }));
		if(neighbours_) neighbours_->tell(*home_, *store_);
	} catch(...) {
		if(neighbours_) neighbours_->quiet();
		parts_.clear();
		home_.reset();
		throw;
	}
	flusher_ = std::thread([this] { flushing(); });
	telemetry_.say(telemetry::Level::info, "The server started.",
	               {{"at", url()}, {"infrastructure", infrastructure_.name}}, app.program->commit());
}

// The routes are made first: a program that can't be served changes nothing. What works beside the home is put off, so
// that no record is written by the old program once they follow the new one
void Serving::change(server::Server& server, const std::shared_ptr<const server::Program>& program) {
	constexpr std::chrono::seconds most{5};
	checkLasting(*program_, *program);
	lookForSecrets(*program);
	const auto routes = std::make_shared<http::Router>();
	for(const auto& part : parts_) part->routes(program, *routes);
	addRoutes(*program, *routes);
	const auto resume = [&](const std::shared_ptr<const server::Program>& now) {
		for(const auto& part : parts_) part->resume(now);
	};
	try {
		for(const auto& part : parts_)
			if(!part->pause(most))
				throw std::runtime_error("work that touches the records is under way: try again soon");
		server.use(program);
	} catch(...) {
		resume(program_);
		throw;
	}
	program_ = program;
	watched_->serve(*program);
	server.wrote({std::string(server::ownLook)});
	if(listener_) listener_->setRoutes(routes);
	resume(program);
	telemetry_.say(telemetry::Level::info, "The server runs another program.", json::object(), program->commit());
}

server::Environment Serving::recorded(server::Environment environment, const std::string& commit) {
	try {
		calls_ = std::make_unique<evidence::Runs>(callsFile(infrastructure_.store.file));
	} catch(const std::exception&) { // the file may be another's, or damaged: the calls matter more
		telemetry_.say(telemetry::Level::warn, "Calls aren't recorded: their file can't be opened.",
		               {{"file", callsFile(infrastructure_.store.file).string()}}, commit);
		return environment;
	}
	recorder_ = std::make_unique<evidence::Recorder>(*calls_);
	return recorder_->around(std::move(environment));
}

void Serving::tidyCalls(std::int64_t now) {
	constexpr std::int64_t minute = 60'000;
	if(!recorder_ || (now >= callsTidied_ && now - callsTidied_ < minute)) return;
	callsTidied_ = now;
	std::size_t failed = recorder_->failed();
	try {
		calls_->tidy(now);
	} catch(const std::exception&) {
		++failed;
	}
	if(failed > callsFailed_)
		telemetry_.say(telemetry::Level::warn, "Some calls couldn't be recorded.", {{"calls", failed - callsFailed_}});
	callsFailed_ = recorder_->failed();
}

void Serving::lookForSecrets(const server::Program& program) {
	const json& built = program.document();
	const auto declared = built.find("secrets");
	if(declared == built.end()) return;
	for(const auto& [name, says] : declared->items()) {
		if(infrastructure_.secret && infrastructure_.secret(name)) continue;
		if(infrastructure_.everySecret)
			throw std::runtime_error("the secret \"" + name + "\" is missing: the infrastructure provides its value");
		telemetry_.say(telemetry::Level::warn, "A secret is missing: what uses it will fail.", {{"secret", name}},
		               program.commit());
	}
}

std::unique_ptr<server::Server> Serving::made(const ServerApp& app, const json& given,
                                              const std::function<std::int64_t()>& clock) {
	store_ = infrastructure_.store.openOwned();
	if(neighbours_) data::readThrough(*store_, neighbours_->readsThrough());
	server::Environment environment = server::realEnvironment();
	environment.clock = clock;
	environment.stores.emplace("main", server::openRecords(*store_));
	environment.waited = [this] { return store_->waited(); };
	environment.observer = watched_;
	environment.own = [this](const std::string& name, const json& arguments,
	                         const server::Viewer& viewer) -> std::optional<json> {
		const auto own = links_.own.find(name);
		if(own == links_.own.end()) return std::nullopt;
		return own->second(*program_, arguments, viewer);
	};
	environment.grants = signIn_->grants();
	watched_->serve(*app.program);
	if(infrastructure_.recordCalls) environment = recorded(std::move(environment), app.program->commit());
	auto server = std::make_unique<server::Server>(app.program, std::move(environment));
	if(!given.is_object()) return server;
	const auto hasBegun = [&] {
		return std::ranges::any_of(app.program->models(), [&](const auto& model) {
			return given.contains(model.first) && store_->size(model.first) > 0;
		});
	};
	if(hasBegun()) return server;
	// Of several that begin together, one gives them, and the others find them there
	if(const std::string why = server::give(*app.program, *store_, given); !why.empty() && !(neighbours_ && hasBegun()))
		throw std::runtime_error("the records to begin with can't be stored: " + why);
	return server;
}

void Serving::addRoutes(const server::Program& program, http::Router& routes) {
	if(infrastructure_.provided && infrastructure_.provided->process.bindings.empty())
		return; // it answers nobody: whoever watches it asks for its health only
	signin::addRoutes(routes, *home_, signIn_);
	json ways = json::object();
	const json declared = program.server().options.value("signIn", json::object());
	for(const auto& [way, says] : declared.items())
		if(way == "code" || way == "token")
			ways[way] = {{"note", says.value("note", "")}}; // whom it makes you: once in
	const json served = program.server().options.value("serve", json::object());
	for(const auto& [binding, path] : served.items())
		if(!bindings_.contains(binding))
			telemetry_.say(telemetry::Level::warn, "The program names a binding that this server doesn't speak yet.",
			               {{"binding", binding}}, program.commit());
	const json known = {{"name", program.server().name},
	                    {"about", program.server().about},
	                    {"bindings", bindings_},
	                    {"signIn", ways},
	                    {"takes",
	                     {{"ask", links_.verbs.contains("ask")},
	                      {"propose", links_.verbs.contains("propose") && infrastructure_.mayChange()}}}};
	const std::string body = known.dump(-1, ' ', false, json::error_handler_t::replace);
	http::Answer answer = http::textAnswer(200, "application/json", body);
	answer.cache = "public, max-age=60";
	routes.add({.path = "/.well-known/affrescoui", .handler = [answer](const http::Call& /*call*/) { return answer; }});
}

void Serving::flushing() {
	int turns = 0;
	std::unique_lock lock(mutex_);
	while(!over_) {
		(void)ended_.wait_for(lock, flushEvery, [this] { return over_; });
		lock.unlock();
		telemetry_.flush();
		(void)home_->post([](server::Server& server) { server.wrote({std::string(server::ownLook)}); });
		if(++turns % 300 == 0) signIn_->tidy();
		lock.lock();
	}
}

std::string Serving::url() const { return listener_->url(); }

std::uint16_t Serving::port() const { return listener_->port(); }

bool Serving::stop() {
	if(stopping_.exchange(true)) return true;
	const auto end = std::chrono::steady_clock::now() + infrastructure_.drain;
	const auto left = [&] {
		return std::max(std::chrono::milliseconds(0),
		                std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()));
	};
	for(const auto& part : parts_) part->stopping();
	bool inTime = home_->settle(left()); // the runs that wait are done, and everyone is told
	for(const auto& part : parts_) inTime = part->settle(left()) && inTime;
	inTime = home_->settle(left()) && inTime; // what the work wrote is told
	inTime = listener_->drain(left()) && inTime;
	telemetry_.say(telemetry::Level::info, "The server stopped.", {{"inTime", inTime}});
	telemetry_.flush();
	return inTime;
}

Serving::~Serving() {
	listener_.reset(); // no request arrives any more
	if(neighbours_) neighbours_->quiet();
	{
		const std::scoped_lock lock(mutex_);
		over_ = true;
	}
	ended_.notify_all();
	if(flusher_.joinable()) flusher_.join(); // it asks the home
	parts_.clear();
	home_.reset();
	telemetry_.flush(); // what the last calls said
}

} // namespace affresco::serving
