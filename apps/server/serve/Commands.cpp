/// @file
/// The commands of a server (Commands.hpp).

#include "Commands.hpp"

#include "Serving.hpp"
#include "TelemetryFile.hpp"

#include <affresco/data/Unit.hpp>
#include <affresco/evidence/Recorder.hpp>
#include <affresco/net/PrivateAddress.hpp>
#include <affresco/net/Url.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/server/Exchanges.hpp>
#include <affresco/telemetry/Trace.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <csignal>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <pthread.h>
#endif

namespace affresco::serving {

namespace {

/// A command line that is wrong.
class WrongLine : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// A command line, read.
class Line {
public:
	/// Reads one. @param args It. @param valued The options with a value. @param flags Those without.
	Line(std::span<const std::string_view> args, const std::set<std::string, std::less<>>& valued,
	     const std::set<std::string, std::less<>>& flags) {
		for(std::size_t i = 0; i < args.size(); ++i) {
			const std::string_view arg = args[i];
			if(flags.contains(arg)) values_.emplace(arg, "");
			else if(valued.contains(arg)) {
				if(++i == args.size()) throw WrongLine(std::string(arg) + " takes a value");
				values_.emplace(arg, args[i]);
			} else if(arg.starts_with("--")) throw WrongLine("there is no " + std::string(arg));
			else plain_.emplace_back(arg);
		}
	}
	/// An argument that isn't an option. @param at Its place. @param what What it is. @return It.
	[[nodiscard]] const std::string& plain(std::size_t at, const std::string& what) const {
		if(at >= plain_.size()) throw WrongLine("say " + what);
		return plain_[at];
	}
	/// Refuses more arguments than there may be. @param most How many.
	void atMost(std::size_t most) const {
		if(plain_.size() > most) throw WrongLine("\"" + plain_[most] + "\" is one too many");
	}
	/// Whether an option is there. @param name It. @return true if so.
	[[nodiscard]] bool has(std::string_view name) const { return values_.contains(name); }
	/// An option's value. @param name It. @return The value, or "".
	[[nodiscard]] std::string value(std::string_view name) const {
		const auto found = values_.find(name);
		return found == values_.end() ? "" : found->second;
	}
	/// The values of an option that may be there several times. @param name It. @return They.
	[[nodiscard]] std::vector<std::string> all(std::string_view name) const {
		std::vector<std::string> found;
		for(auto [at, end] = values_.equal_range(name); at != end; ++at) found.push_back(at->second);
		return found;
	}

private:
	std::vector<std::string> plain_;                              ///< Those that aren't options.
	std::multimap<std::string, std::string, std::less<>> values_; ///< The options.
};

/// Runs a command, and says what goes wrong. @param body It. @return Its exit code.
int answered(const std::function<int()>& body) {
	try {
		return body();
	} catch(const WrongLine& error) {
		std::cerr << "affrescoui: " << error.what() << '\n' << usage();
		return 2;
	} catch(const server::ProgramError& error) {
		for(const server::Finding& finding : error.findings()) std::cerr << finding.text() << '\n';
		return 1;
	} catch(const std::exception& error) {
		std::cerr << "affrescoui: " << error.what() << '\n';
		return 1;
	}
}

/// The folders outside the app that its infrastructure may lead to. @param line The command line. @return They.
std::vector<std::filesystem::path> outsideOf(const Line& line) {
	std::vector<std::filesystem::path> outside;
	for(const std::string& folder : line.all("--outside")) {
		if(folder.empty()) throw WrongLine("--outside takes a folder");
		outside.emplace_back(folder);
	}
	return outside;
}

/// Takes what the command line says of how people reach the server. @param line The command line. @param made Where it
/// runs.
void readEntry(const Line& line, Infrastructure& made) {
	if(const std::string url = line.value("--url"); !url.empty()) made.entry.url = url;
	if(line.has("--proxy")) made.entry.from = line.all("--proxy");
}

/// An option that is a whole number. @param line The command line. @param name The option. @param most The most it may
/// be; the least is 1. @return It.
int whole(const Line& line, std::string_view name, int most) {
	const std::string text = line.value(name);
	int count = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
	if(error != std::errc() || end != text.data() + text.size() || count < 1 || count > most)
		throw WrongLine(std::string(name) + " takes a whole number, at most " + std::to_string(most));
	return count;
}

/// Leads connections where a command line says. @param line It. @param app The app. @param made Gets it.
void addConnections(const Line& line, const ServerApp& app, Infrastructure& made) {
	for(const std::string& one : line.all("--connection")) {
		const std::size_t equals = one.find('=');
		const std::string connection = one.substr(0, equals);
		if(equals == std::string::npos || !app.program->find("defconnection", connection))
			throw WrongLine("--connection takes NAME=URL, the name of a connection of the app");
		made.connections[connection] = one.substr(equals + 1);
		made.refused.erase(connection);
		made.recorded.erase(connection);
	}
}

/// Where an app's server runs. @param line The command line. @param app The app. @return It.
Infrastructure whereFor(const Line& line, const ServerApp& app) {
	const std::string name = line.value("--infrastructure");
	Infrastructure made =
	    infrastructureOf(app, name.empty() ? "laptop" : name, line.value("--process"), outsideOf(line));
	if(line.has("--data")) {
		if(made.store.isShared())
			throw WrongLine("--data names a file, and the records of " + made.name + " are in " + made.store.text());
		made.store = std::filesystem::path(line.value("--data"));
	}
	if(line.has("--listen")) made.listen = line.value("--listen");
	if(line.has("--allow-remote")) made.allowRemote = true;
	readEntry(line, made);
	if(made.provided->entry.behindProxy && made.entry.url.empty())
		made.notes.emplace_back(
		    "The entry is behind a proxy and nothing says the address people open: only this machine's "
		    "own addresses are answered. Say it with --url, or with the entry's :host.");
	made.recordCalls = made.recordCalls && !line.has("--no-record");
	made.openGraphql = made.openGraphql && !made.allowRemote && made.entry.url.empty(); // else registered ones only
	addConnections(line, app, made);
	for(std::string& host : line.all("--private-host")) {
		if(net::isPrivateHost(host)) // a public one is outside this machine still
			std::erase_if(made.refused, [&](const auto& one) {
				const server::Definition* connection = app.program->find("defconnection", one.first);
				return net::parseUrl(connection->options.value("url", "")).value_or(net::Url{}).host == host;
			});
		made.privateHosts.insert(std::move(host));
	}
	return made;
}

/// Refuses an infrastructure that listens to other machines when nobody typed that it may: an app's own files don't
/// open this one to them. @param made Where the server runs. @throws std::runtime_error If so, with the option.
void refuseListening(const Infrastructure& made) {
	std::string host = made.listen.substr(0, made.listen.rfind(':'));
	if(host.starts_with('[') && host.ends_with(']')) host = host.substr(1, host.size() - 2);
	if(made.allowRemote || net::isLoopback(host)) return;
	throw std::runtime_error(
	    "the infrastructure " + made.name + " listens to other machines (" + made.listen +
	    "). Only the person who runs it allows that: --allow-remote, behind a proxy that holds the "
	    "certificate. --listen names another address.");
}

/// Says where secrets are read from. @param app The app. @param infrastructure Where the server runs.
void sayWhereSecretsAre(const ServerApp& app, const Infrastructure& infrastructure) {
	if(app.program->all("defsecret").empty() || infrastructure.provided->secretsFrom.empty()) return;
	std::cerr << "note: secrets are read from " << infrastructure.provided->secretsFrom << '\n';
}

/// Says which other systems a server will really call, and which it won't. @param app The app.
/// @param infrastructure Where it runs.
void sayWhomItCalls(const ServerApp& app, const Infrastructure& infrastructure) {
	if(infrastructure.exchange) return;
	for(const server::Definition* connection : app.program->all("defconnection")) {
		const std::string& name = connection->name;
		if(infrastructure.recorded.contains(name)) continue;
		if(const auto why = infrastructure.refused.find(name); why != infrastructure.refused.end()) {
			std::cerr << "note: " << why->second << " Until then a call to it fails.\n";
			continue;
		}
		const auto elsewhere = infrastructure.connections.find(name);
		std::cerr << "note: " << name << " is really called, at "
		          << (elsewhere == infrastructure.connections.end() ? connection->options.value("url", "")
		                                                            : elsewhere->second)
		          << '\n';
	}
}

/// Says that calls are kept, for how long, and how not to. @param infrastructure Where the server runs.
void sayWhatIsKept(const Infrastructure& infrastructure) {
	if(!infrastructure.recordCalls) return;
	constexpr std::int64_t day = 86'400'000;
	std::cerr << "note: calls are recorded in " << callsFile(infrastructure.store.file).string() << " for "
	          << evidence::Runs::Keep{}.ms / day
	          << " days, without what is :private, to try a change on them (affrescoui evidence --runs): --no-record "
	             "turns it off\n";
}

/// Reads the records a store begins with. @param file A map of models to lists of records. @return It.
json givenIn(const std::string& file) {
	if(file.empty()) return nullptr;
	const std::ifstream in(file, std::ios::binary);
	if(!in) throw std::runtime_error("can't read " + file);
	std::ostringstream text;
	text << in.rdbuf();
	json given = notation::readData(text.str(), file);
	if(!given.is_object()) throw std::runtime_error(file + ": it is a map of models to lists of records");
	return given;
}

/// Reads what other systems answer here, in place of them, and what a model answers. @param files The files: one with a
/// `:resource` is a model's. @param made Gets what answers: only the thread of the work calls the systems'.
void readAnswers(const std::vector<std::string>& files, Infrastructure& made) {
	const auto answers = std::make_shared<server::Answers>();
	for(const std::string& file : files) {
		if(server::readData(file).contains("resource")) made.model = ask::writtenAnswers(file);
		else answers->read(file);
	}
	made.exchange = [answers](const server::OutgoingCall& call) { return answers->answer(call); };
}

/// Waits until the process is told to stop: SIGINT or SIGTERM, blocked in every thread, or, on Windows, Ctrl+C.
void waitToStop() {
#ifndef _WIN32
	sigset_t signals;
	sigemptyset(&signals);
	sigaddset(&signals, SIGINT);
	sigaddset(&signals, SIGTERM);
	int received = 0;
	(void)sigwait(&signals, &received);
#else
	static volatile std::sig_atomic_t told = 0;
	(void)std::signal(SIGINT, [](int) { told = 1; });
	(void)std::signal(SIGTERM, [](int) { told = 1; });
	while(told == 0) std::this_thread::sleep_for(std::chrono::milliseconds(100));
#endif
}

/// Leaves SIGINT and SIGTERM to waitToStop(): done before any thread starts, for each to have them blocked.
void blockSignals() {
#ifndef _WIN32
	sigset_t signals;
	sigemptyset(&signals);
	sigaddset(&signals, SIGINT);
	sigaddset(&signals, SIGTERM);
	pthread_sigmask(SIG_BLOCK, &signals, nullptr);
#endif
}

/// The time now. @return It, in ms since 1970.
std::int64_t timeNow() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

/// Reads a grant. @param line The command line. @return It.
signin::Grant grantIn(const Line& line) {
	signin::Grant grant;
	grant.way = line.has("--code") ? "code" : "token";
	grant.id = line.value("--" + grant.way);
	grant.roles = line.all("--role");
	grant.note = line.value("--note");
	if(line.has("--agent")) {
		const std::string agent = line.value("--agent");
		const bool plain = std::ranges::all_of(
		    agent, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_'; });
		if(grant.way != "token") throw WrongLine("--agent goes with --token");
		if(agent.empty() || agent.size() > 50 || !plain) throw WrongLine("--agent takes a short, plain name");
		grant.to = "agent/" + agent;
	}
	for(const std::string& name : line.all("--name")) {
		const std::size_t equals = name.find('=');
		if(equals == 0 || equals == std::string::npos) throw WrongLine("--name takes NAME=VALUE");
		const std::string value = name.substr(equals + 1);
		std::int64_t number = 0;
		const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
		const bool whole = error == std::errc() && end == value.data() + value.size();
		grant.names[name.substr(0, equals)] = whole ? json(number) : json(value);
	}
	if(line.has("--hours")) {
		grant.until = timeNow() + std::int64_t{whole(line, "--hours", 100'000)} * 3'600'000;
	}
	return grant;
}

/// Prints who may enter. @param vault Where they are kept.
void list(signin::Vault& vault) {
	for(const signin::Grant& grant : vault.grants()) {
		std::cout << grant.secret.place << "  " << grant.way << "  " << grant.id;
		if(!grant.to.empty()) std::cout << "  to " << grant.to;
		if(!grant.names.empty()) std::cout << "  " << grant.names.dump();
		if(grant.until != 0)
			std::cout << (grant.until <= timeNow()
			                  ? "  ended"
							  : "  for " + std::to_string((grant.until - timeNow()) / 3'600'000 + 1) + " h");
		if(!grant.note.empty()) std::cout << "  " << grant.note;
		std::cout << '\n';
	}
}

/// The calls that wrote a record.
struct Wrote {
	std::vector<std::string> traces; ///< Their traces, the newest first.
	std::int64_t last = 0;           ///< When the newest ran.
};

/// The calls that wrote a record. @param store The records. @param record Its id. @return They.
Wrote writtenBy(data::Store& store, const std::string& record) {
	constexpr std::size_t most = 10'000;
	std::set<std::int64_t> groups;
	for(const data::JournalEntry& entry : store.journal(most))
		if(entry.id == record) groups.insert(entry.group);
	Wrote written;
	for(const data::RunNote& run : data::runs(store, most))
		if(run.group != 0 && groups.contains(run.group) && !run.trace.empty() &&
		   std::ranges::find(written.traces, run.trace) == written.traces.end()) {
			written.traces.push_back(run.trace);
			written.last = std::max(written.last, run.time);
		}
	return written;
}

/// Reads what calls did. A server writes that a moment after the call (`Serving::flushEvery`), so the newest is waited
/// for while it may still come. @param table The telemetry. @param written The calls.
/// @return A text for each that is kept.
std::vector<std::string> textsOf(const telemetry::Table& table, const Wrote& written) {
	constexpr std::int64_t late = 2 * std::chrono::milliseconds(Serving::flushEvery).count() + 1000;
	constexpr std::chrono::milliseconds pause{200};
	std::vector<std::string> texts;
	for(const std::string& trace : written.traces) {
		std::vector<telemetry::CallText> calls = telemetry::readCalls(table, {.trace = trace});
		while(calls.empty() && &trace == &written.traces.front() && written.last <= timeNow() &&
		      timeNow() < written.last + late) {
			std::this_thread::sleep_for(pause);
			calls = telemetry::readCalls(table, {.trace = trace});
		}
		if(!calls.empty()) texts.push_back(telemetry::traceText(calls));
	}
	return texts;
}

} // namespace

std::string_view usage() noexcept {
	return "  serve <app> [--infrastructure NAME [--process NAME]] [--data FILE] [--outside FOLDER]...\n"
	       "              [--listen ADDRESS:PORT] [--allow-remote] [--url URL] [--proxy ADDRESS]... [--given FILE]\n"
	       "              [--answers FILE]... [--connection NAME=URL]... [--private-host HOST]... [--no-record]\n"
	       "              [--lease SECONDS]\n"
	       "  grant <app> --code ID | --token ID [--name NAME=VALUE]... [--role ROLE]... [--hours N] [--note TEXT]\n"
	       "              [--agent NAME]\n"
	       "  grant <app> --list | --take-back PLACE\n"
	       "  key <app> --person ID --add KEY | --take-back KEY\n"
	       "  key <app> --list\n"
	       "  trace <app> <record or trace>\n"
	       "  grant, key and trace take --infrastructure, --process, --data and --outside too\n";
}

int serveCommand(std::span<const std::string_view> args) {
	return answered([&] {
		const Line line(args,
		                {"--infrastructure", "--process", "--data", "--listen", "--url", "--proxy", "--given",
		                 "--answers", "--connection", "--private-host", "--lease", "--outside"},
		                {"--allow-remote", "--no-record"});
		ServerApp app = readApp(line.plain(0, "which app"));
		line.atMost(1);
		Options options;
		options.infrastructure = whereFor(line, app);
		refuseListening(options.infrastructure);
		if(line.has("--answers")) readAnswers(line.all("--answers"), options.infrastructure);
		sayWhereSecretsAre(app, options.infrastructure);
		sayWhomItCalls(app, options.infrastructure);
		sayWhatIsKept(options.infrastructure);
		options.given = givenIn(line.value("--given"));
		if(line.has("--lease")) options.staying.lease = std::chrono::seconds(whole(line, "--lease", 3600));
		blockSignals();
		std::vector<std::unique_ptr<Part>> parts = usualParts();
		parts.insert(parts.begin(), changing(app, options.infrastructure)); // it says what the others begin with
		Serving serving(app, std::move(options), std::move(parts));
		for(const server::Finding& warning : app.program->warnings())
			std::cerr << "warning: " << warning.text() << '\n';
		std::cerr << "serving " << app.program->server().name << " at " << serving.url() << '\n';
		waitToStop();
		return serving.stop() ? 0 : 1;
	});
}

int grantCommand(std::span<const std::string_view> args) {
	return answered([&] {
		const Line line(args,
		                {"--code", "--token", "--name", "--role", "--hours", "--note", "--agent", "--take-back",
		                 "--data", "--infrastructure", "--process", "--outside"},
		                {"--list"});
		const ServerApp app = readApp(line.plain(0, "which app"));
		line.atMost(1);
		const Infrastructure where = whereFor(line, app);
		const std::shared_ptr<signin::Vault> vault = signin::openVault(where.store, where.signing);
		if(line.has("--list")) return list(*vault), 0;
		if(line.has("--take-back")) {
			if(signin::SignIn(vault).takeBack(line.value("--take-back"))) return 0;
			throw std::runtime_error("nothing was given under that name: --list shows them");
		}
		if(line.has("--code") == line.has("--token")) throw WrongLine("say --code or --token, and whom it signs in");
		signin::SignIn signIn(vault);
		std::cout << signIn.give(grantIn(line)) << '\n'; // shown once: only its hash is kept
		return 0;
	});
}

int keyCommand(std::span<const std::string_view> args) {
	return answered([&] {
		const Line line(args,
		                {"--person", "--add", "--take-back", "--data", "--infrastructure", "--process", "--outside"},
		                {"--list"});
		const ServerApp app = readApp(line.plain(0, "which app"));
		line.atMost(1);
		const Infrastructure where = whereFor(line, app);
		if(line.has("--list")) {
			const json keys = keysOf(where);
			for(const auto& [person, theirs] : keys.items())
				for(const json& key : theirs) std::cout << person << "  " << key.get<std::string>() << '\n';
			return 0;
		}
		if(!line.has("--person") || line.has("--add") == line.has("--take-back"))
			throw WrongLine("say --person, and --add or --take-back with a public key");
		if(line.has("--take-back")) {
			if(takeKeyBack(where, line.value("--person"), line.value("--take-back"))) return 0;
			throw std::runtime_error("they have no such key: --list shows them");
		}
		if(const auto why = giveKey(where, line.value("--person"), line.value("--add"))) throw std::runtime_error(*why);
		return 0;
	});
}

int traceCommand(std::span<const std::string_view> args) {
	return answered([&] {
		const Line line(args, {"--data", "--infrastructure", "--process", "--outside"}, {});
		const ServerApp app = readApp(line.plain(0, "which app"));
		const std::string& asked = line.plain(1, "which record or trace");
		line.atMost(2);
		const Infrastructure where = whereFor(line, app);
		if(!where.store.isShared() && !std::filesystem::exists(where.store.file))
			throw std::runtime_error("nothing was served from " + where.store.text());
		if(where.store.isShared())
			throw std::runtime_error("telemetry is kept in each process's memory, or sent to a collector: ask there");
		const bool isTrace = telemetry::parseTraceId(asked).has_value();
		Wrote written{.traces = {asked}, .last = 0};
		if(!isTrace) {
			data::Store store = where.store.open();
			written = writtenBy(store, asked);
			if(written.traces.empty()) throw std::runtime_error("no call wrote \"" + asked + "\"");
		}
		const std::vector<std::string> texts = textsOf(*openTelemetry(where.store.file), written);
		if(texts.empty())
			throw std::runtime_error(isTrace
			                             ? "no call with that trace is kept. A server writes what a call did within "
			                               "a few seconds: ask again if it was just now"
										 : "what the calls that wrote it did isn't kept");
		for(std::size_t i = 0; i < texts.size(); ++i) std::cout << (i == 0 ? "" : "\n") << texts[i];
		return 0;
	});
}

} // namespace affresco::serving
