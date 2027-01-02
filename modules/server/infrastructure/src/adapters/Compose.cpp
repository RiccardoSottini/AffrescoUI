/// @file
/// Writing a Compose file from an infrastructure with no provider (Compose.hpp).

#include "Compose.hpp"

#include "Command.hpp"

#include "affresco/infrastructure/Infrastructure.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace affresco::infrastructure {

namespace {

/// A text where `$` is itself, not a variable of the file's. @param text It. @return It.
std::string plain(const std::string& text) {
	std::string safe;
	for(const char c : text) safe += c == '$' ? "$$" : std::string(1, c);
	return safe;
}

/// Writes data as YAML: maps and lists on lines of their own, every text in quotes. @param value It.
/// @param indent How far in it is. @return Its lines, the first starting where the caller is.
std::string yamlOf(const json& value, std::size_t indent) {
	const std::string margin(indent, ' ');
	if(value.is_object() && !value.empty()) {
		std::string text;
		for(const auto& [key, member] : value.items()) {
			const std::string lines = yamlOf(member, indent + 2);
			text.append("\n").append(margin).append(key).append(lines.starts_with('\n') ? ":" : ": ").append(lines);
		}
		return text;
	}
	const bool isShort =
	    value.is_array() && std::ranges::none_of(value, [](const json& one) { return one.is_structured(); });
	if(value.is_array() && !isShort) {
		std::string text;
		for(const json& item : value) {
			std::string lines = yamlOf(item, indent + 2);
			lines.erase(0, 1 + indent + 2); // the first member goes beside its dash
			text.append("\n").append(margin).append("- ").append(lines);
		}
		return text;
	}
	return value.dump(); // JSON's texts, numbers and short lists are YAML's too
}

/// Builds the file of one infrastructure.
class ComposeFile {
public:
	/// Builds it. @param infrastructure The infrastructure. @param program Its server.
	ComposeFile(const Infrastructure& infrastructure, const server::Program& program)
	    : infrastructure_(infrastructure), program_(program) {
		addVolumes();
		for(const Process& process : infrastructure_.processes()) addProcess(process);
		for(const Resource& resource : infrastructure_.resources()) addCopies(resource);
		if(infrastructure_.document().value("secrets", json::object()).value("type", "") != "files") return;
		std::set<std::string> names = ofStores();
		for(const server::Definition* secret : program_.all("defsecret")) names.insert(secret->name);
		for(const std::string& name : names)
			things_.push_back({"secrets." + name, "/secrets/" + name, {{"file", "./secrets/" + name}}, {}, false});
	}
	/// What it makes. @return The things.
	std::vector<Thing> things() { return std::move(things_); }
	/// The file. @return Its text.
	[[nodiscard]] std::string text() const {
		json file = {{"name", lower(program_.server().name)}, {"services", json::object()}};
		for(const Thing& thing : things_) {
			const std::size_t dot = thing.address.find('.');
			file[thing.address.substr(0, dot)][thing.address.substr(dot + 1)] = thing.body;
		}
		return "# Written by affrescoui from " + infrastructure_.name() +
		       ".infrastructure.lisp: change that file, never this one.\n"
		       "# APP_FOLDER is the app's folder, APP_URL the address people open; each secret is a file beside this "
		       "one, secrets/<name>.\n"
		       "# What the infrastructure uses and doesn't make (:existing) joins this file's network." +
		       yamlOf(file, 0) + "\n";
	}

private:
	/// The secrets that open stores and sign who may enter: the engine's own, which no program reads.
	/// @return Their names.
	[[nodiscard]] std::set<std::string> ofStores() const {
		std::set<std::string> names;
		for(const Resource& resource : infrastructure_.resources())
			for(const char* key : {"password", "signing"})
				if(std::string name = resource.is.value(key, ""); !name.empty()) names.insert(std::move(name));
		return names;
	}
	/// A name as Compose takes one. @param name It. @return It, in small letters.
	static std::string lower(std::string name) {
		for(char& c : name)
			if(c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		return name;
	}
	/// The folder a volume is mounted at. @param path `/data/shop.sqlite`. @return `data`; "" for none.
	static std::string volumeOf(const std::string& path) {
		if(!path.starts_with('/')) return "";
		const std::size_t end = path.find('/', 1);
		std::string folder = end == std::string::npos ? "" : path.substr(1, end - 1);
		const bool isPlain = std::ranges::all_of(folder, [](char c) {
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
		});
		if(!isPlain) throw DocumentError("a container's volume is letters, digits, - and _, not \"" + folder + "\"");
		return folder;
	}
	/// Adds the volumes what is kept is on.
	void addVolumes() {
		for(const Resource& resource : infrastructure_.resources()) {
			const std::string volume = volumeOf(resource.is.value("value", ""));
			const std::string mount = std::string(volume).append(":/").append(volume);
			if(volume.empty() || std::ranges::contains(mounts_, json(mount))) continue;
			mounts_.push_back(mount);
			things_.push_back({"volumes." + volume, "/resources/" + resource.name, json::object(), {}, true});
		}
	}
	/// Adds a process as a service. @param process It.
	void addProcess(const Process& process) {
		json service = {{"image", "affrescoui-serve"},
		                {"command", commandOf(infrastructure_, process)},
		                {"restart", "unless-stopped"},
		                {"logging", {{"driver", "local"}}}, // its lines are in files of a bounded size

		                {"read_only", true},
		                {"tmpfs", json::array({"/tmp"})},
		                {"cap_drop", json::array({"ALL"})},
		                {"security_opt", json::array({"no-new-privileges:true"})}};
		json volumes = json::array({"${APP_FOLDER:?the folder of the app}:/app:ro"});
		for(const json& mount : mounts_) volumes.push_back(mount);
		service["volumes"] = std::move(volumes);
		const Grant& grant = infrastructure_.grants().at(process.name);
		std::set<std::string> secrets = ofStores();
		secrets.insert(grant.secrets.begin(), grant.secrets.end());
		if(!secrets.empty()) service["secrets"] = secrets;
		if(process.most > 1) service["deploy"] = {{"replicas", process.least}};
		if(!process.bindings.empty())
			for(const Entry& entry : infrastructure_.entries()) addEntry(entry, service);
		things_.push_back(
		    {"services." + lower(process.name), "/processes/" + process.name, std::move(service), {}, false});
	}
	/// Opens an entry in a service. @param entry It. @param service Gets it.
	static void addEntry(const Entry& entry, json& service) {
		const std::string port = entry.listen.substr(entry.listen.rfind(':') + 1);
		if(entry.listen.empty()) return;
		if(entry.behindProxy && entry.host.empty()) // the address people open, which only the proxy has
			service["command"].insert(service["command"].end(), {"--url", "${APP_URL:-}"});
		// The proxy that holds the certificate is on this machine: nobody else reaches the server in the clear
		service["ports"] = json::array({(entry.behindProxy ? "127.0.0.1:" : "") + port + ":" + port});
		service["stop_grace_period"] = std::to_string(entry.drainMs / 1000 + 5) + "s"; // past the server's own wait
		service["healthcheck"] = {{"test",
		                           {"CMD", "bash", "-c",
		                            plain("exec 3<>/dev/tcp/127.0.0.1/" + port + " && printf 'GET " + entry.health +
		                                  " HTTP/1.1\\r\\nHost: localhost\\r\\nConnection: close\\r\\n\\r\\n' >&3 && "
		                                  "head -n 1 <&3 | grep -q ' 200 '")}},
		                          {"interval", "10s"},
		                          {"timeout", "5s"},
		                          {"start_period", "30s"}};
	}
	/// Adds the container that streams a store's file away. @param resource The store.
	void addCopies(const Resource& resource) {
		const json to = resource.is.value("copyTo", json());
		if(to.is_null()) return;
		const std::string file = resource.is["value"];
		const json backups = infrastructure_.document()["limits"].value("backups", json::object());
		const std::string name = lower(resource.name) + "-copies";
		json replica = {{"type", "s3"},
		                {"bucket", to.value("bucket", "")},
		                {"path", file.substr(file.rfind('/') + 1)},
		                {"sync-interval", to.value("every", "1m")},
		                {"snapshot-interval", hours(backups.value("every", "24h"))},
		                {"retention", hours(backups.value("keep", "7d"))}};
		if(to.contains("url")) replica["endpoint"] = to["url"];
		const json settings = {{"dbs", json::array({{{"path", file}, {"replicas", json::array({replica})}}})}};
		things_.push_back(
		    {"configs." + name, "/resources/" + resource.name, {{"content", plain(settings.dump())}}, {}, false});
		things_.push_back(
		    {"services." + name,
			 "/resources/" + resource.name,
			 {{"image", "litestream/litestream:0.3.13"},
			  {"command", {"replicate", "-config", "/etc/litestream.yml"}},
			  {"restart", "unless-stopped"},
			  {"logging", {{"driver", "local"}}}, // its lines are in files of a bounded size

			  {"configs", json::array({{{"source", name}, {"target", "/etc/litestream.yml"}}})},
			  {"environment",
			   {"AWS_ACCESS_KEY_ID", "AWS_SECRET_ACCESS_KEY", "AWS_REGION"}}, // the shell's, never written here
			  {"volumes", json::array({volumeOf(file) + ":/" + volumeOf(file)})}},
			 {},
			 false});
	}
	/// A length of time in hours or less, for a tool that knows no days. @param text `30d`. @return `720h`.
	static std::string hours(const std::string& text) {
		return text.ends_with('d') ? std::to_string(std::stol(text) * 24) + "h" : text;
	}

	const Infrastructure& infrastructure_; ///< What is built.
	const server::Program& program_;       ///< Its server.
	std::vector<Thing> things_;            ///< See things().
	json mounts_ = json::array();          ///< The volumes, each at its folder.
};

/// Containers on a machine of one's own.
class Compose final : public Adapter {
public:
	[[nodiscard]] std::string_view name() const noexcept override { return "compose"; }
	[[nodiscard]] std::span<const Product> products() const noexcept override { return {}; }
	[[nodiscard]] std::span<const std::string_view> named(std::string_view /*word*/) const noexcept override {
		return {};
	}
	[[nodiscard]] bool isRegion(std::string_view /*region*/) const override { return false; }
	[[nodiscard]] std::vector<Thing> things(const Infrastructure& infrastructure,
	                                        const server::Program& program) const override {
		return ComposeFile(infrastructure, program).things();
	}
	[[nodiscard]] std::map<std::string, std::string> files(const Infrastructure& infrastructure,
	                                                       const server::Program& program,
	                                                       const std::vector<std::string>& /*aside*/) const override {
		return {
		    {"compose.yaml", ComposeFile(infrastructure, program).text()}}; // a volume stays until a person removes it
	}
	[[nodiscard]] std::string_view applying() const noexcept override {
		return "APP_FOLDER=<the app's folder> docker compose up -d\n";
	}
};

} // namespace

const Adapter& composeAdapter() noexcept {
	static const Compose compose;
	return compose;
}

} // namespace affresco::infrastructure
