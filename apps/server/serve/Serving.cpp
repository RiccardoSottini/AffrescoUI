/// @file
/// A server program served (Serving.hpp).

#include "Serving.hpp"

#include "TelemetryFile.hpp"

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
#include <utility>

namespace affresco::serving {

namespace {

constexpr std::chrono::seconds flushEvery{2}; ///< How often telemetry is written.

/// Reads a small file. @param file It. @return Its text. @throws std::runtime_error If it can't be read.
std::string textOf(const std::filesystem::path& file) {
	const std::ifstream in(file, std::ios::binary);
	if(!in) throw std::runtime_error("can't read " + file.string());
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

/// How the listener listens. @param infrastructure Where it runs. @param options How it is served.
/// @param program The program. @param ready See http::ServerOptions::ready. @return It.
http::ServerOptions listenerOf(const Infrastructure& infrastructure, const Options& options,
                               const server::Program& program, std::function<bool()> ready) {
	http::ServerOptions made;
	made.listen = infrastructure.listen;
	made.allowRemote = infrastructure.allowRemote;
	made.entry = infrastructure.entry;
	made.sessionCookie = std::string(signin::sessionCookie);
	made.ready = std::move(ready);
	made.limits = options.limits;
	made.limits.bodyBytes = program.bounds().bodyKb * 1024;
	const json origins = program.server().options.value("origins", json::array());
	for(const json& origin : origins)
		if(origin.is_string()) made.origins.push_back(origin.get<std::string>());
	return made;
}

/// Reads the secrets of a laptop. @param file It, which may not be there. @return Their values by name.
json secretsIn(const std::filesystem::path& file) {
	std::error_code error;
	const std::filesystem::file_status status = std::filesystem::status(file, error);
	if(!std::filesystem::exists(status)) return json::object();
#ifndef _WIN32
	constexpr auto others = std::filesystem::perms::group_all | std::filesystem::perms::others_all;
	if((status.permissions() & others) != std::filesystem::perms::none)
		throw std::runtime_error(file.string() + " may be read by others: chmod 600 makes it yours only");
#endif
	json read;
	try {
		read = notation::readDocument(textOf(file), file);
	} catch(const std::exception&) { // what is wrong may quote a value
		throw std::runtime_error(file.string() + " can't be read: it is a map of names to texts");
	}
	const bool texts =
	    read.is_object() && std::ranges::all_of(read, [](const json& value) { return value.is_string(); });
	if(!texts) throw std::runtime_error(file.string() + ": it is a map of names to texts");
	return read;
}

} // namespace

std::filesystem::path callsFile(const std::filesystem::path& store) {
	if(store.empty()) return {};
	std::filesystem::path file = store;
	return file.replace_extension(".calls.sqlite");
}

Infrastructure laptop(const std::filesystem::path& app, const std::string& id) {
	Infrastructure made;
	made.store = app / (id + ".sqlite");
	made.everySecret = false;
	made.openGraphql = true;
	made.secret = [secrets = secretsIn(app / ".secrets.lisp")](const std::string& name) -> std::optional<std::string> {
		const auto found = secrets.find(name);
		return found == secrets.end() ? std::nullopt : std::optional(found->get<std::string>());
	};
	return made;
}

ServerApp readApp(const std::filesystem::path& given) {
	const std::filesystem::path file =
	    std::filesystem::is_directory(given) ? notation::namedDocument(given, "app") : given;
	const json app = notation::readDocument(textOf(file), file);
	const json entry = app.is_object() ? app.value("server", json()) : json();
	if(!entry.is_string()) throw std::runtime_error(file.string() + ": the app has no :server");
	const json source = server::readServer(file.parent_path() / entry.get<std::string>());
	ServerApp read;
	read.folder = file.parent_path();
	read.id = app.value("id", "server");
	const bool plain = !read.id.empty() && read.id.size() <= 64 && std::ranges::all_of(read.id, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	});
	if(!plain) throw std::runtime_error(file.string() + ": the app's :id is letters, digits, - and _");
	read.program = std::make_shared<const server::Program>(source, sha256::hex(source["program"].dump()).substr(0, 8));
	return read;
}

Serving::Serving(const ServerApp& app, Options options, std::vector<std::unique_ptr<Part>> parts)
    : infrastructure_(std::move(options.infrastructure)), telemetry_({.sample = infrastructure_.sample}),
      parts_(std::move(parts)) {
	if(options.lines) telemetry_.add(std::make_shared<telemetry::LineSink>());
	telemetry_.add(std::make_shared<telemetry::TableSink>(
	    openTelemetry(infrastructure_.store),
	    telemetry::TableSink::Bounds{.keepNanos = infrastructure_.keepMs * 1'000'000}));
	lookForSecrets(*app.program);
	if(!options.clock) options.clock = server::realEnvironment().clock;
	watched_ = std::make_shared<server::Watched>(telemetry_);
	home_ = std::make_unique<server::Home>([&] { return made(app, options.given, options.clock); });
	home_->everyMoment([this, clock = options.clock](server::Server& /*server*/) { tidyCalls(clock()); });
	signIn_ = std::make_shared<signin::SignIn>(signin::openVault(infrastructure_.store), options.signIn);
	try {
		const auto routes = std::make_shared<http::Router>();
		Running running{infrastructure_, app.program, *home_,        *store_, *watched_,
		                signIn_,         telemetry_,  options.clock, *routes, bindings_};
		for(const auto& part : parts_) part->join(running);
		addRoutes(*app.program, *routes);
		listener_ = std::make_unique<http::Server>(routes, listenerOf(infrastructure_, options, *app.program, [this] {
			                                           return !stopping_ && home_->settle(std::chrono::seconds(2));
		                                           }));
	} catch(...) {
		parts_.clear();
		home_.reset();
		throw;
	}
	flusher_ = std::thread([this] { flushing(); });
	telemetry_.say(telemetry::Level::info, "The server started.",
	               {{"at", url()}, {"infrastructure", infrastructure_.name}}, app.program->commit());
}

server::Environment Serving::recorded(server::Environment environment, const std::string& commit) {
	try {
		calls_ = std::make_unique<evidence::Runs>(callsFile(infrastructure_.store));
	} catch(const std::exception&) { // the file may be another's, or damaged: the calls matter more
		telemetry_.say(telemetry::Level::warn, "Calls aren't recorded: their file can't be opened.",
		               {{"file", callsFile(infrastructure_.store).string()}}, commit);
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
	store_ = std::make_unique<data::Store>(infrastructure_.store);
	server::Environment environment = server::realEnvironment();
	environment.clock = clock;
	environment.stores.emplace("main", server::openRecords(*store_));
	environment.observer = watched_;
	watched_->serve(*app.program);
	if(infrastructure_.recordCalls) environment = recorded(std::move(environment), app.program->commit());
	auto server = std::make_unique<server::Server>(app.program, std::move(environment));
	if(!given.is_object()) return server;
	for(const auto& [model, records] : given.items())
		if(app.program->models().contains(model) && store_->size(model) > 0) return server; // it has begun already
	if(const std::string why = server::give(*app.program, *store_, given); !why.empty())
		throw std::runtime_error("the records to begin with can't be stored: " + why);
	return server;
}

void Serving::addRoutes(const server::Program& program, http::Router& routes) {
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
	                    {"takes", {{"ask", false}, {"propose", false}}}};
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
	parts_.clear();
	home_.reset();
	{
		const std::scoped_lock lock(mutex_);
		over_ = true;
	}
	ended_.notify_all();
	if(flusher_.joinable()) flusher_.join();
}

} // namespace affresco::serving
