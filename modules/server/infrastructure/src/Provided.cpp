/// @file
/// From an infrastructure to what a process on this machine is given (Provided.hpp).

#include "affresco/infrastructure/Provided.hpp"

#include "Database.hpp"
#include "Durations.hpp"
#include "Secrets.hpp"

#include "affresco/infrastructure/Products.hpp"

#include <affresco/core/Folders.hpp>
#include <affresco/net/PrivateAddress.hpp>
#include <affresco/net/Url.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::infrastructure {

namespace fs = std::filesystem;

namespace {

/// Works out what is given, a part at a time.
class Provider {
public:
	/// Starts one. @param infrastructure The infrastructure. @param program The server. @param options Where things
	/// are.
	Provider(const Infrastructure& infrastructure, const server::Program& program, const ProvideOptions& options)
	    : infrastructure_(infrastructure), program_(program), options_(options), allowed_(allowedBy(options)) {}

	/// Works it out. @return It.
	Provided provided() {
		out_.name = infrastructure_.name();
		stayInside(); // before anything is opened, a secret or a store
		for(const Resource& resource : infrastructure_.resources()) addResource(resource); // no process would help
		pickProcess();
		addEntry();
		addConnections();
		if(!out_.allowRemote && infrastructure_.provider().empty()) refuseOthers();
		addTop();
		addSecrets();
		return std::move(out_);
	}

private:
	/// Finds the process this is.
	void pickProcess() {
		const std::vector<Process>& all = infrastructure_.processes();
		const auto found = std::ranges::find(all, options_.process, &Process::name);
		if(found != all.end()) {
			out_.process = *found;
			return;
		}
		if(options_.process.empty() && all.size() == 1) {
			out_.process = all.front();
			return;
		}
		std::string names;
		for(const Process& one : all) names += (names.empty() ? "" : ", ") + one.name;
		if(options_.process.empty())
			throw DocumentError(infrastructure_.name() + " has more than one process, " + names +
			                    ": say which one this is, as in --process " + all.front().name);
		throw DocumentError(infrastructure_.name() + " has no process called \"" + options_.process + "\": it has " +
		                    names);
	}
	/// Refuses an infrastructure that leads outside the app's folder where nobody allowed it, before anything is
	/// opened.
	void stayInside() const {
		const json secrets = infrastructure_.document().value("secrets", json());
		const json connections = infrastructure_.document().value("connections", json::object());
		const std::string kept = secrets.is_object() ? secrets.value("type", "") : "";
		Outside found;
		if(kept == "file" || kept == "files")
			look("its secrets are read from", options_.app / secrets["value"].get<std::string>(), kept == "file",
			     found);
		for(const Resource& resource : infrastructure_.resources()) {
			const std::string path = resource.is.value("value", "");
			if(path.empty()) continue;
			const bool isStore = resource.kind == "store";
			if(isStore && resource.product != "sqlite") continue; // what it says isn't a path
			if(resource.kind == "model") look(resource.name + " is answered by", beside(path), true, found);
			else look(resource.name + " is", placed(path), isStore, found);
			if(isStore) lookBeside(placed(path), found);
		}
		for(const auto& [name, said] : connections.items())
			if(said.value("type", "") == "answers") look(name + " is answered by", beside(said["value"]), true, found);
		if(found.what.empty()) return;
		std::string options;
		for(const std::string& folder : found.folders)
			if(std::ranges::none_of(found.folders,
			                        [&](const std::string& one) { return folder.starts_with(one + "/"); }))
				options += " --outside " + folder;
		throw DocumentError(infrastructure_.name() + " leads outside the app's folder: " + found.what +
		                    ". Only the person who runs it allows that, a folder at a time:" + options);
	}
	/// What leads outside.
	struct Outside {
		std::string what;              ///< Each, in words.
		std::set<std::string> folders; ///< The folders that would have to be allowed.
	};
	/// Notes a path that leads outside. @param what What it is for, in words. @param path It. @param isFile Whether it
	/// is a file, and not a folder. @param found Gets it.
	void look(const std::string& what, const fs::path& path, bool isFile, Outside& found) const {
		if(mayLeadTo(path)) return;
		const fs::path place = path.lexically_normal();
		found.what += (found.what.empty() ? "" : ", ") + what + " " + place.generic_string();
		found.folders.insert((isFile ? place.parent_path() : place).generic_string());
	}
	/// Notes the links that lead outside among the files named after a store's: what is kept beside the records (its
	/// journal, the recorded calls, the versions, the spaces) is written there. @param store The store's file.
	/// @param found Gets them.
	void lookBeside(const fs::path& store, Outside& found) const {
		const std::string named = store.stem().string() + ".";
		std::error_code error;
		for(const fs::directory_entry& entry : fs::directory_iterator(store.parent_path(), error)) {
			std::error_code unread;
			const std::string name = entry.path().filename().string();
			if(name != store.filename().string() && name.starts_with(named) && entry.is_symlink(unread))
				look("beside it is a link,", entry.path(), true, found);
		}
	}
	/// Whether the infrastructure may lead to a path. @param path It. @return true if so.
	[[nodiscard]] bool mayLeadTo(const fs::path& path) const {
		return std::ranges::any_of(allowed_, [&](const fs::path& folder) { return isWithin(path, folder); });
	}
	/// The folders it may lead to. @param options Where things are. @return They.
	static std::vector<fs::path> allowedBy(const ProvideOptions& options) {
		std::vector<fs::path> folders = options.outside;
		folders.push_back(options.app);
		if(!options.data.empty()) folders.push_back(options.data);
		return folders;
	}
	/// A path of the infrastructure. @param text It. @return Where it is.
	[[nodiscard]] fs::path placed(const std::string& text) const {
		return (options_.data.empty() ? options_.app : options_.data) / fs::path(text); // an absolute one stays
	}
	/// A file beside the infrastructure's own. @param text It. @return Where it is.
	[[nodiscard]] fs::path beside(const std::string& text) const {
		return (options_.file.empty() ? options_.app : options_.file.parent_path()) / fs::path(text);
	}
	/// Adds a resource. @param resource It.
	void addResource(const Resource& resource) {
		if(resource.kind.empty()) return; // nobody's
		const Product* product = productFor(resource.product, adapterFor(infrastructure_.provider()));
		if(!product || !product->builtIn)
			throw DocumentError(infrastructure_.name() + ": " + resource.name + " is " +
			                    (product ? std::string(product->sentence) : resource.product) +
			                    " there, which this build of the server can't use yet. A " + resource.kind +
			                    " can be written as one of: " + builtInFor(resource.kind));
		const std::string path = resource.is.value("value", "");
		const bool memory = resource.product == "memory";
		if(resource.kind == "store") addStore(resource);
		else if(resource.kind == "files") out_.files[resource.name] = memory ? fs::path() : placed(path);
		else if(resource.kind == "model") addModel(resource);
		else if(resource.kind == "telemetry") addTelemetry(resource);
	}
	/// Adds a store. @param resource It.
	void addStore(const Resource& resource) {
		if(resource.product == "memory") out_.stores[resource.name] = {};
		else if(resource.product == "sqlite") out_.stores[resource.name] = placed(resource.is.value("value", ""));
		else {
			out_.stores[resource.name] = databaseOf(infrastructure_, resource, secrets());
			out_.signing = signingOf(infrastructure_, resource, secrets());
		}
	}
	/// What gives the infrastructure's secrets, its own too. @return It.
	const Secrets& secrets() {
		if(!secrets_)
			secrets_ = openSecrets(infrastructure_.document().value("secrets", json()), options_.app,
			                       [allowed = allowed_](const fs::path& file) {
				                       return std::ranges::any_of(
				                           allowed, [&](const fs::path& folder) { return isWithin(file, folder); });
			                       });
		return secrets_;
	}
	/// Adds a model. @param resource It.
	void addModel(const Resource& resource) {
		Answering model;
		model.isRecorded = resource.product != "model";
		model.url = resource.is.value("url", "");
		if(model.isRecorded && resource.is.contains("value")) model.answers = beside(resource.is["value"]);
		out_.models[resource.name] = std::move(model);
	}
	/// Adds the telemetry. @param resource It.
	void addTelemetry(const Resource& resource) {
		Telemetered& telemetry = out_.telemetry;
		telemetry.sample = resource.sample;
		if(resource.keepMs > 0) telemetry.keepMs = resource.keepMs;
		if(resource.product == "memory") telemetry.to = Telemetered::To::Memory;
		if(resource.product == "otlp") {
			telemetry.to = Telemetered::To::Otlp;
			telemetry.address = resource.is.value("to", "");
			if(telemetry.address.empty())
				throw DocumentError(infrastructure_.name() + ": telemetry has no :to, the address of its collector");
		}
		if(resource.product != "table") return;
		const Resource* store = infrastructure_.resource(resource.is["in"].get<std::string>());
		if(store->product != "sqlite")
			telemetry.to = Telemetered::To::Memory; // a shared database holds the records only
		else telemetry.file = placed(store->is.value("value", ""));
	}
	/// Adds the entry this machine can open.
	void addEntry() {
		const std::vector<Entry>& all = infrastructure_.entries();
		const auto found = std::ranges::find_if(all, [](const Entry& one) { return one.balancer.is_null(); });
		if(found == all.end() && !all.empty()) { // behind the provider's balancer
			out_.entry = all.front();
			out_.entry.behindProxy = true;
			out_.entry.listen = "0.0.0.0:7420";
		} else if(found != all.end()) {
			out_.entry = *found;
		}
		const std::string& listen = out_.entry.listen;
		out_.allowRemote = !listen.empty() && !listen.starts_with("127.") && !listen.starts_with("localhost:") &&
		                   !listen.starts_with("[::1]:");
	}
	/// Adds what is said of the connections.
	void addConnections() {
		const json connections = infrastructure_.document().value("connections", json::object());
		for(const auto& [name, said] : connections.items()) {
			Answering& connection = out_.connections[name];
			connection.isRecorded = said.value("type", "") == "answers";
			if(connection.isRecorded) connection.answers = beside(said["value"]);
			else connection.url = said.value("url", "");
			connection.isPrivate = said.value("private", false);
		}
	}
	/// Refuses the connections outside this machine that the document doesn't provide.
	void refuseOthers() {
		for(const server::Definition* connection : program_.all("defconnection")) {
			const std::string address = connection->options.value("url", "");
			const std::string host = net::parseUrl(address).value_or(net::Url{}).host;
			const auto said = out_.connections.find(connection->name);
			const bool provided =
			    said != out_.connections.end() && (said->second.isRecorded || !said->second.url.empty() ||
				                                   (said->second.isPrivate && net::isPrivateHost(host)));
			if(!provided && !net::isLoopback(host)) out_.refused[connection->name] = whyRefused(connection->name, host);
		}
	}
	/// Why a connection isn't called. @param name The connection. @param host Its own host. @return It, in a sentence
	/// and the line to add.
	[[nodiscard]] std::string whyRefused(const std::string& name, const std::string& host) const {
		const std::string where = options_.file.empty() ? "a file with (definfrastructure " + infrastructure_.name() +
		                                                      " ...), named in app.lisp under :infrastructure"
		                                                : options_.file.filename().string();
		const std::string line =
		    net::isPrivateHost(host)
		        ? "{:private true}}, as it is on this machine's own network"
		        : "{:url \"https://...\"}}, with its sandbox's address, or its real one to call it "
		          "on purpose";
		return name + " (" + host + ") is outside this machine, and " + infrastructure_.name() +
		       " doesn't say to call it. Add to " + where + ": :connections {:" + name + " " + line + ".";
	}
	/// Adds what the infrastructure says of itself.
	void addTop() {
		const json& document = infrastructure_.document();
		if(const json clock = document.value("clock", json()); !clock.is_null())
			out_.clock = std::make_shared<std::int64_t>(momentOf(clock["value"].get<std::string>()).value_or(0));
		out_.seed = document.value("seed", std::uint64_t{0});
		const json faults = document.value("faults", json::object());
		out_.faults = {faults.value("deliverTwice", false), faults.value("stopBetweenSteps", false)};
		for(const std::string& name : infrastructure_.objectives())
			out_.objectives.push_back(infrastructure_.expectations().find(name)->second);
		out_.hasRollout = infrastructure_.rollout().has_value();
		out_.isLive = infrastructure_.changes() == "live";
		const bool own = infrastructure_.name() == "laptop"; // the one place where nobody registers an operation first
		out_.openGraphql = document.value("graphql", json::object()).value("open", own);
		const auto limit = [&](const char* of, const char* key, const char* otherwise) {
			const json part = document["limits"].value(of, json::object());
			return millisecondsOf(part.value(key, std::string(otherwise))).value_or(0);
		};
		out_.deleteAfterMs = limit("delete", "after", "7d");
		out_.replayKeepMs = limit("replay", "keep", "7d");
	}
	/// Adds the secrets, and finds those with no value among the ones this process is given.
	void addSecrets() {
		const json where = infrastructure_.document().value("secrets", json());
		const Secrets& all = secrets();
		if(!where.is_null())
			out_.secretsFrom = where["type"] == "store"
			                       ? "the variables AFFRESCOUI_SECRET_<name>"
			                       : (options_.app / where["value"].get<std::string>()).lexically_normal().string();
		std::set<std::string> known = infrastructure_.grants().at(out_.process.name).secrets;
		for(const std::string& name : known) {
			const server::Definition* secret = program_.find("defsecret", name);
			if(!all(name).value_or("").empty() || !secret) continue;
			out_.missing.push_back("the secret " + name + " has no value (" + secret->about + ") in " +
			                       sourceOf(where, name));
		}
		out_.secret = [all, known = std::move(known)](const std::string& name) -> std::optional<std::string> {
			return known.contains(name) ? all(name) : std::nullopt;
		};
	}
	/// Where a secret is looked for, for a person. @param where The `:secrets`. @param name Its name. @return It.
	[[nodiscard]] static std::string sourceOf(const json& where, const std::string& name) {
		const std::string type = where.is_null() ? "" : where["type"].get<std::string>();
		if(type == "store") return "the variable AFFRESCOUI_SECRET_" + name;
		const std::string path = where.is_null() ? "" : where["value"].get<std::string>();
		return type == "files" ? path + "/" + name : path + ": {:" + name + " \"...\"}";
	}

	const Infrastructure& infrastructure_; ///< The infrastructure.
	const server::Program& program_;       ///< The server.
	const ProvideOptions& options_;        ///< Where things are.
	const std::vector<fs::path> allowed_;  ///< The folders it may lead to.
	Secrets secrets_;                      ///< See secrets(); empty until it is asked.
	Provided out_;                         ///< What is given.
};

/// Reads an app's file. @param app The app's folder. @return It, and what it holds; null if there is none.
json appOf(const fs::path& app) {
	const fs::path file = notation::namedDocument(app, "app");
	std::error_code error;
	if(!fs::is_regular_file(file, error)) return nullptr;
	const std::ifstream in(file, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	return notation::readDocument(text.str(), file);
}

} // namespace

server::Environment Provided::environment() const {
	return clock ? server::fixedEnvironment(clock, seed) : server::realEnvironment();
}

Provided provide(const Infrastructure& infrastructure, const server::Program& program, const ProvideOptions& options) {
	return Provider(infrastructure, program, options).provided();
}

OpenStores::OpenStores(const Provided& provided) {
	for(const auto& [name, where] : provided.stores) stores_[name] = where.openOwned();
}

void OpenStores::addTo(server::Environment& environment) {
	for(const auto& [name, store] : stores_) environment.stores[name] = server::openRecords(*store);
}

Found findInfrastructure(const std::filesystem::path& app, std::string_view name, const server::Program& program) {
	const json document = appOf(app);
	const json all = document.is_object() ? document.value("infrastructure", json::object()) : json::object();
	if(all.is_object() && all.contains(name)) {
		const fs::path said(all[std::string(name)].get<std::string>());
		if(said.is_absolute() || std::ranges::contains(said, fs::path("..")) || !isWithin(app / said, app))
			throw DocumentError("the infrastructure " + std::string(name) + " isn't in the app's folder");
		return {readInfrastructure(app / said), app / said};
	}
	if(json usual = usualInfrastructure(name, program); !usual.is_null()) return {std::move(usual), {}};
	std::string names = "laptop, memory";
	for(const auto& [one, file] : all.items())
		if(one != "laptop" && one != "memory") names += ", " + one;
	throw DocumentError("the app has no infrastructure called " + std::string(name) + ": it has " + names);
}

Opened openInfrastructure(const std::filesystem::path& app, std::string_view name, const server::Program& program,
                          const std::filesystem::path& data, const std::string& process,
                          const std::vector<std::filesystem::path>& outside) {
	const Found found = findInfrastructure(app, name, program);
	Infrastructure infrastructure(found.source, program);
	Provided provided = provide(infrastructure, program, {app, found.file, data, process, outside});
	return {std::move(infrastructure), std::move(provided)};
}

} // namespace affresco::infrastructure
