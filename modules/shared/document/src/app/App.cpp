/// @file
/// Apps' manifests (app.lisp): read and checked, and the capabilities a screen uses set against them.

#include "affresco/document/App.hpp"

#include "FeatureManifest.hpp" // parseRelease(): an app's release is written as a feature's

#include "affresco/lisp/Document.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// The keys a manifest may have.
constexpr auto manifestKeys = std::to_array<std::string_view>(
    {"$schema", "format", "version", "note", "id", "name", "description", "icon", "release", "entry", "themes",
	 "capabilities", "data", "assets", "web", "server", "clients", "infrastructure"});

/// The kinds of capability, as "capabilities" names them.
constexpr auto capabilityKeys = std::to_array<std::string_view>(
    {"network", "folders", "programs", "audio", "microphone", "assistant", "files", "windows", "channels"});

constexpr std::size_t maxNameLength = 100;   ///< The longest name.
constexpr std::size_t maxTextLength = 300;   ///< The longest description or reason.
constexpr std::size_t maxEntries = 64;       ///< The most capabilities of one kind, themes or seed files.
constexpr std::size_t maxAssets = 256;       ///< The most assets.
constexpr std::size_t maxIdLength = 64;      ///< The longest id, root or program name.
constexpr std::size_t maxOriginLength = 256; ///< The longest origin.
constexpr std::size_t maxPathLength = 1024;  ///< The longest path.

/// Reports a problem in a manifest.
/// @param place Where.
/// @param problem What.
/// @throws DocumentError Always: "AffrescoUI app: <place>: <problem>".
[[noreturn]] void fail(const std::string& place, const std::string& problem) {
	throw DocumentError("AffrescoUI app: " + (place.empty() ? problem : place + ": " + problem));
}

/// Reads a text of at most a length.
/// @param value The value.
/// @param place Where, for the error.
/// @param longest Its longest.
/// @param empty Whether it may be "".
/// @return The text.
std::string text(const json& value, const std::string& place, std::size_t longest, bool empty = false) {
	if(!value.is_string()) fail(place, "expected a string");
	std::string read = value.get<std::string>();
	if(read.empty() && !empty) fail(place, "empty");
	if(read.size() > longest) fail(place, "longer than " + std::to_string(longest) + " bytes");
	if(std::ranges::any_of(read, [](char c) { return static_cast<unsigned char>(c) < 0x20; }))
		fail(place, "holds a control character");
	return read;
}

/// Reads a path inside the app's folder (insideApp()).
/// @param value The value.
/// @param place Where, for the error.
/// @return The path.
std::string path(const json& value, const std::string& place) {
	std::string read = text(value, place, maxPathLength);
	if(!insideApp(read)) fail(place, "'" + read + "' is not a path inside the app's folder");
	return read;
}

/// Reads an object of at most a number of members.
/// @param value The value.
/// @param place Where, for the error.
/// @param most Its most members.
/// @return It.
const json& members(const json& value, const std::string& place, std::size_t most) {
	if(!value.is_object()) fail(place, "expected an object");
	if(value.size() > most) fail(place, "more than " + std::to_string(most) + " entries");
	return value; // NOLINT(bugprone-return-const-ref-from-parameter): returning the value read is the point
}

/// Whether a text is a name: [A-Za-z0-9._-], at most maxIdLength, starting with a letter or digit.
/// @param name The text.
/// @return Whether it is.
bool plainName(std::string_view name) {
	return !name.empty() && name.size() <= maxIdLength && std::isalnum(static_cast<unsigned char>(name.front())) &&
	       std::ranges::all_of(name, [](char c) {
		       return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
	       });
}

/// Whether a text is a port: one to five digits.
/// @param port The text.
/// @return Whether it is.
bool isPort(std::string_view port) {
	return !port.empty() && port.size() <= 5 && std::ranges::all_of(port, [](char c) { return c >= '0' && c <= '9'; });
}

/// Whether a text is a host's name: letters, digits, '.' and '-', starting with neither of the last two.
/// @param host The text.
/// @return Whether it is.
bool isHostName(std::string_view host) {
	return !host.empty() && host.front() != '.' && host.front() != '-' && std::ranges::all_of(host, [](char c) {
		return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-';
	});
}

/// Whether a text is an origin the host can allow: http, https, ws or wss, then a host (letters, digits, dots and '-',
/// and "*" with a dot first for any subdomain) and an optional port; no path.
/// @param origin The text.
/// @return Whether it is.
bool isOrigin(std::string_view origin) {
	const std::size_t separator = origin.find("://");
	if(origin.size() > maxOriginLength || separator == std::string_view::npos) return false;
	const std::string_view scheme = origin.substr(0, separator);
	if(scheme != "http" && scheme != "https" && scheme != "ws" && scheme != "wss") return false;
	std::string_view host = origin.substr(separator + 3);
	if(host.starts_with("*.")) host.remove_prefix(2);
	const std::size_t colon = host.find(':');
	if(colon != std::string_view::npos && !isPort(host.substr(colon + 1))) return false;
	return isHostName(host.substr(0, colon));
}

/// The origin of a URL: its scheme and host, lower case, and its port.
/// @param url The URL.
/// @return The origin, or "" if it has none an app could declare.
std::string originOf(std::string_view url) {
	const std::size_t separator = url.find("://");
	if(separator == std::string_view::npos) return "";
	const std::size_t end = url.find_first_of("/?#", separator + 3);
	std::string_view authority =
	    url.substr(separator + 3, end == std::string_view::npos ? std::string_view::npos : end - separator - 3);
	if(const std::size_t at = authority.rfind('@'); at != std::string_view::npos) authority.remove_prefix(at + 1);
	std::string origin = std::string(url.substr(0, separator)) + "://" + std::string(authority);
	std::ranges::transform(origin, origin.begin(),
	                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
	return isOrigin(origin) && !origin.contains('*') ? origin : "";
}

/// Whether a declared origin covers one a screen uses: the same, or "*.domain" for one of its subdomains.
/// @param declared The manifest's.
/// @param used The screen's.
/// @return Whether it does.
bool covers(std::string_view declared, std::string_view used) {
	if(declared == used) return true;
	const std::size_t wildcard = declared.find("://*.");
	if(wildcard == std::string_view::npos || !used.starts_with(declared.substr(0, wildcard + 3))) return false;
	const std::string_view suffix = declared.substr(wildcard + 4); // ".example.com", and its port
	const std::string_view host = used.substr(wildcard + 3);
	return host.size() > suffix.size() && host.ends_with(suffix) &&
	       !host.substr(0, host.size() - suffix.size()).contains(':');
}

/// Reads one of "capabilities.folders": { "access": "read" or "write", "why": ... }.
/// @param root The folder's name.
/// @param folder Its entry.
/// @return The capability.
AppCapability readFolder(const std::string& root, const json& folder) {
	const std::string place = "capabilities.folders." + root;
	if(!plainName(root)) fail("capabilities.folders", "'" + root + "' is not a folder's name");
	members(folder, place, 2);
	const std::string access = text(folder.value("access", json("read")), place + ".access", 8);
	if(access != "read" && access != "write") fail(place + ".access", R"(expected "read" or "write")");
	if(folder.size() != (folder.contains("access") ? 2U : 1U)) fail(place, R"(expected "access" and "why")");
	return {AppCapability::Kind::Folder, root, text(folder.value("why", json()), place + ".why", maxTextLength),
	        access == "write"};
}

/// Reads "capabilities".
/// @param section The section.
/// @return The capabilities, kind by kind.
std::vector<AppCapability> readCapabilities(const json& section) {
	using Kind = AppCapability::Kind;
	for(const auto& [key, value] : members(section, "capabilities", maxEntries).items())
		if(std::ranges::find(capabilityKeys, key) == capabilityKeys.end())
			fail("capabilities", "unknown kind '" + key + "'");
	std::vector<AppCapability> read;
	if(const auto network = section.find("network"); network != section.end())
		for(const auto& [origin, why] : members(*network, "capabilities.network", maxEntries).items()) {
			if(!isOrigin(origin))
				fail("capabilities.network", "'" + origin + "' is not an origin (https://host[:port])");
			read.push_back({Kind::Network, origin, text(why, "capabilities.network." + origin, maxTextLength), false});
		}
	if(const auto folders = section.find("folders"); folders != section.end())
		for(const auto& [root, folder] : members(*folders, "capabilities.folders", maxEntries).items())
			read.push_back(readFolder(root, folder));
	if(const auto programs = section.find("programs"); programs != section.end())
		for(const auto& [program, why] : members(*programs, "capabilities.programs", maxEntries).items()) {
			if(!plainName(program)) fail("capabilities.programs", "'" + program + "' is not a program's name");
			read.push_back(
			    {Kind::Program, program, text(why, "capabilities.programs." + program, maxTextLength), false});
		}
	// The kinds with no names: the reason alone
	for(const auto& [kind, key] : {std::pair{Kind::Audio, "audio"}, std::pair{Kind::Microphone, "microphone"},
	                               std::pair{Kind::Assistant, "assistant"}, std::pair{Kind::Files, "files"},
	                               std::pair{Kind::Windows, "windows"}, std::pair{Kind::Channels, "channels"}})
		if(const auto why = section.find(key); why != section.end())
			read.push_back({kind, key, text(*why, std::string("capabilities.") + key, maxTextLength), false});
	return read;
}

/// Reads "data": the models file, the file of what it reads from servers, and the seed files.
/// @param section The section.
/// @param manifest Receives them.
void readData(const json& section, AppManifest& manifest) {
	members(section, "data", 3);
	for(const auto& [key, value] : section.items())
		if(key != "models" && key != "queries" && key != "seed") fail("data", "unknown key '" + key + "'");
	if(section.contains("queries")) manifest.queries = path(section["queries"], "data.queries");
	if(section.contains("models")) manifest.models = path(section["models"], "data.models");
	if(!section.contains("seed")) return;
	for(const auto& [collection, file] : members(section["seed"], "data.seed", maxEntries).items()) {
		const std::string place = "data.seed." + collection;
		if(!plainName(collection) || collection.find_first_of(".-") != std::string::npos)
			fail("data.seed", "'" + collection + "' is not a collection's name");
		std::string read = path(file, place);
		if(!read.ends_with(".json") && !read.ends_with(".lisp") && !read.ends_with(".csv"))
			fail(place, "expected a .json, .lisp or .csv file");
		manifest.seed.emplace_back(collection, std::move(read));
	}
}

/// Reads a path an asset may have: inside the app's folder, or in the `assets` folder two notations share.
/// @param value The value.
/// @param place Where, for the error.
/// @return The path.
std::string assetPath(const json& value, const std::string& place) {
	static constexpr std::string_view shared = "../assets/";
	std::string read = text(value, place, maxPathLength);
	const std::string_view inside = read.starts_with(shared) ? std::string_view(read).substr(shared.size()) : read;
	if(!insideApp(inside)) fail(place, "'" + read + "' is not a path inside the app's folder or ../assets");
	return read;
}

/// Reads a list of paths.
/// @param value The list.
/// @param place Where, for the error.
/// @param most Its most items.
/// @return The paths.
std::vector<std::string> paths(const json& value, const std::string& place, std::size_t most) {
	if(!value.is_array()) fail(place, "expected a list of paths");
	if(value.size() > most) fail(place, "more than " + std::to_string(most) + " paths");
	std::vector<std::string> read;
	read.reserve(value.size());
	for(std::size_t i = 0; i < value.size(); ++i) read.push_back(path(value[i], place + "[" + std::to_string(i) + "]"));
	return read;
}

/// Reads one of an app's clients.
/// @param name Its name. @param client What the manifest says of it.
/// @return It.
AppClient readClient(const std::string& name, const json& client) {
	const std::string place = "clients." + name;
	if(!plainName(name)) fail("clients", "'" + name + "' is not a client's name");
	for(const auto& [key, value] : members(client, place, 4).items())
		if(key != "entry" && key != "from" && key != "for" && key != "note") fail(place, "unknown key '" + key + "'");
	if(client.contains("entry") == client.contains("from"))
		fail(place, R"(expected an "entry", or "from": "contract" for one made from the contract)");
	if(client.contains("from") && client["from"] != "contract") fail(place + ".from", "expected \"contract\"");
	AppClient made{.name = name, .entry = {}, .roles = {}, .note = {}};
	if(client.contains("entry")) made.entry = path(client["entry"], place + ".entry");
	if(client.contains("for")) made.roles = paths(client["for"], place + ".for", maxEntries);
	if(client.contains("note")) made.note = text(client["note"], place + ".note", maxTextLength);
	return made;
}

/// Reads "server", "clients" and "infrastructure": an app with a server of its own (RFC 0009).
/// @param manifest The manifest.
/// @param read Receives the server and the clients. Its infrastructure is for `affrescoui infra`: only its shape is
/// checked.
void readClients(const json& manifest, AppManifest& read) {
	if(manifest.contains("server")) read.server = path(manifest["server"], "server");
	if(manifest.contains("infrastructure"))
		for(const auto& [name, file] : members(manifest["infrastructure"], "infrastructure", maxEntries).items())
			static_cast<void>(path(file, "infrastructure." + name));
	if(!manifest.contains("clients")) return;
	for(const auto& [name, client] : members(manifest["clients"], "clients", maxEntries).items())
		read.clients.push_back(readClient(name, client));
}

/// Reads the manifest's release, if it has one: three numbers, as a feature's (parseRelease()).
/// @param manifest The manifest.
/// @return The release as written, or "" if it has none.
std::string readRelease(const json& manifest) {
	if(!manifest.contains("release")) return "";
	const json& release = manifest["release"];
	if(!release.is_string() || !parseRelease(release.get_ref<const std::string&>()))
		fail("release", "expected three numbers such as 1.0.0");
	return release.get<std::string>();
}

/// Reads "web.render".
/// @param value The value.
/// @return Which stages it names.
AppWeb::Render readRender(const json& value) {
	using Render = AppWeb::Render;
	const std::string word = text(value, "web.render", 16);
	if(word == "auto") return Render::Auto;
	if(word == "static") return Render::Static;
	if(word == "server") return Render::Server;
	if(word != "client") fail("web.render", R"(expected "auto", "static", "server" or "client")");
	return Render::Client;
}

/// Reads "web": how a server serves the app.
/// @param section The section.
/// @return It.
AppWeb readWeb(const json& section) {
	AppWeb read;
	for(const auto& [key, value] : members(section, "web", 2).items()) {
		if(key == "render") read.render = readRender(value);
		else if(key != "public") fail("web", "unknown key '" + key + "'");
		else if(!value.is_boolean()) fail("web.public", "expected true or false");
		else read.openToAll = value.get<bool>();
	}
	return read;
}

/// Reads the manifest's own fields: format, version, id, name, description, icon, release and entry.
/// @param manifest The manifest.
/// @param read Receives them.
void readHeader(const json& manifest, AppManifest& read) {
	if(manifest.value("format", json()) != "affrescoui-app") fail("format", "expected \"affrescoui-app\"");
	if(manifest.value("version", json()) != 1) fail("version", "expected 1");
	read.id = text(manifest.value("id", json()), "id", maxIdLength);
	if(appId(read.id) != read.id) fail("id", "expected lower-case letters, digits and '-' ('" + appId(read.id) + "')");
	read.name = text(manifest.value("name", json()), "name", maxNameLength);
	if(manifest.contains("description"))
		read.description = text(manifest["description"], "description", maxTextLength, true);
	if(manifest.contains("icon")) read.icon = assetPath(manifest["icon"], "icon");
	read.release = readRelease(manifest);
	if(manifest.contains("entry")) read.entry = path(manifest["entry"], "entry");
	if(!read.entry.ends_with(".json") && !read.entry.ends_with(".lisp")) // either notation
		fail("entry", "expected a screen file (.lisp)");
	if(manifest.contains("note")) static_cast<void>(text(manifest["note"], "note", 4096, true));
}

/// Whether an object is an `ask` step (an "ask" text).
/// @param step The object.
/// @return true if it is.
bool isAsk(const json& step) {
	const auto ask = step.find("ask");
	return ask != step.end() && ask->is_string();
}

/// Whether an object is a `listen` step that turns the microphone on ("start", "toggle", or one computed as it
/// runs).
/// @param step The object.
/// @return true if it is.
bool startsListening(const json& step) {
	const auto listen = step.find("listen");
	return listen != step.end() && listen->is_string() && *listen != "stop" && *listen != "cancel";
}

/// Whether an object is a step that shows a file dialog: `saveFile`, `openFile`, `export`, or an `image`
/// step's "open" (not of an asset) or "save". Not an action named "saveFile" (an array), nor an adapter binding's
/// "export" (no "pages").
/// @param step The object.
/// @return true if it is.
bool showsFileDialog(const json& step) {
	const auto names = [&step](const char* key) {
		const auto found = step.find(key);
		return found != step.end() && found->is_string();
	};
	if(names("saveFile") || names("openFile") || (names("export") && step.contains("pages"))) return true;
	const json operation = step.value("image", json());
	if(operation == "save") return true;
	const auto with = step.find("with");
	return operation == "open" && !(with != step.end() && with->is_object() && with->contains("asset"));
}

/// Whether a step anywhere in a screen is one of a kind, outside its data: its state, strings, tokens and
/// models, and its program's source, where a definition's name and text aren't a step (what it builds is in the rest).
/// @param value The screen, or a part of it.
/// @param is Whether an object is one.
/// @param depth How deep this part is, so a deep document can't exhaust the stack.
/// @return true if one is.
bool hasStep(const json& value, bool (*is)(const json&), int depth = 0) {
	if(depth > 256) return false;
	if(value.is_array())
		return std::ranges::any_of(value, [is, depth](const json& item) { return hasStep(item, is, depth + 1); });
	if(!value.is_object()) return false;
	if(is(value)) return true;
	return std::ranges::any_of(value.items(), [is, depth](const auto& entry) {
		const std::string& key = entry.key();
		const bool data = key == "state" || key == "strings" || key == "tokens" || key == "models" || key == "program";
		return (depth != 0 || !data) && hasStep(entry.value(), is, depth + 1);
	});
}

/// Adds a capability a screen uses, once: a folder used for writing somewhere is used for writing.
/// @param used The capabilities so far.
/// @param capability The one to add.
void addCapability(std::vector<AppCapability>& used, AppCapability capability) {
	for(AppCapability& known : used)
		if(known.kind == capability.kind && known.name == capability.name) {
			known.write = known.write || capability.write;
			return;
		}
	used.push_back(std::move(capability));
}

/// Adds the network capability of a URL, if it is a text with an origin.
/// @param used The capabilities so far.
/// @param url The URL.
void addOrigin(std::vector<AppCapability>& used, const json& url) {
	if(url.is_string())
		if(const std::string found = originOf(url.get<std::string>()); !found.empty())
			addCapability(used, {AppCapability::Kind::Network, found, "", false});
}

/// Adds the origins a screen's "connections" reach: their URLs and their authentication's.
/// @param used The capabilities so far.
/// @param document The screen.
void addConnections(std::vector<AppCapability>& used, const json& document) {
	const auto connections = document.find("connections");
	if(connections == document.end() || !connections->is_object()) return;
	for(const json& connection : *connections) {
		if(!connection.is_object()) continue;
		addOrigin(used, connection.value("url", json()));
		addOrigin(used, connection.value("server", json()));
		if(const auto auth = connection.find("auth"); auth != connection.end() && auth->is_object())
			for(const json& value : *auth) addOrigin(used, value);
	}
}

/// Adds the folders and programs a screen's "services" use.
/// @param used The capabilities so far.
/// @param document The screen.
void addServices(std::vector<AppCapability>& used, const json& document) {
	const auto services = document.find("services");
	if(services == document.end() || !services->is_object()) return;
	for(const json& service : *services) {
		if(!service.is_object()) continue;
		if(const json root = service.value("root", json()); root.is_string())
			addCapability(
			    used, {AppCapability::Kind::Folder, root.get<std::string>(), "", !service.value("readOnly", false)});
		if(const json program = service.value("process", json());
		   program.is_string() && service.value("provider", json()) == "process")
			addCapability(used, {AppCapability::Kind::Program, program.get<std::string>(), "", false});
	}
}

/// What a definition does with a step of the language.
struct StepUse {
	bool used = false;                ///< Whether its code names the step.
	bool otherwise = false;           ///< Whether it also gives it something not written out.
	std::vector<std::string> written; ///< The texts it writes out first.
};

/// What a definition does with a step, as its built code says.
/// @param program The program.
/// @param definition The definition's name.
/// @param step The step.
/// @return It.
StepUse useOf(const lisp::BuiltProgram& program, const std::string& definition, const std::string& step) {
	StepUse use;
	const auto names = program.namesUsed.find(definition);
	use.used = names != program.namesUsed.end() && std::ranges::contains(names->second, step);
	const auto calls = program.namedCalls.find(definition);
	if(calls != program.namedCalls.end()) {
		use.otherwise = calls->second.otherwise.contains(step);
		if(const auto texts = calls->second.texts.find(step); texts != calls->second.texts.end())
			use.written = texts->second;
	}
	use.otherwise = use.otherwise || use.written.empty();
	return use;
}

/// The names a program gives its definitions.
/// @param program Its section.
/// @return Them.
std::set<std::string, std::less<>> definedIn(const json& program) {
	std::set<std::string, std::less<>> names;
	for(const auto& [file, entries] : program.items())
		for(const auto& [name, text] : entries.items()) names.insert(name);
	return names;
}

/// Adds the capabilities a program's functions use: what they build is in the document, and the steps they run as
/// they are called are only in their code. A step that the program defines itself is its own function.
/// @param used The capabilities so far.
/// @param document The screen.
void addProgram(std::vector<AppCapability>& used, const json& document) {
	using Kind = AppCapability::Kind;
	if(!lisp::hasProgram(document)) return;
	const json section = lisp::effectiveProgram(document);
	std::shared_ptr<const lisp::BuiltProgram> program;
	try {
		program = lisp::builtProgram(section);
	} catch(const DocumentError&) {
		return;
	} // what can't be built runs nothing
	const std::set<std::string, std::less<>> own = definedIn(section);
	const auto any = [&](const char* step, bool computed, auto&& matters) {
		return !own.contains(step) && std::ranges::any_of(program->namesUsed, [&](const auto& definition) {
			const StepUse use = useOf(*program, definition.first, step);
			return use.used && ((computed && use.otherwise) || std::ranges::any_of(use.written, matters));
		});
	};
	const auto always = [](const std::string&) { return true; };
	if(any("listen", true, [](const std::string& how) { return how != "stop" && how != "cancel"; }))
		addCapability(used, {Kind::Microphone, "microphone", "", false});
	if(any("ask", true, always)) addCapability(used, {Kind::Assistant, "assistant", "", false});
	// `image` with no operation written out is the element, not the step
	if(any("saveFile", true, always) || any("openFile", true, always) || any("export", true, always) ||
	   any("image", false, [](const std::string& operation) { return operation == "save"; }))
		addCapability(used, {Kind::Files, "files", "", false});
}

} // namespace

std::string AppCapability::key() const {
	switch(kind) {
	case Kind::Network:
		return "network:" + name;
	case Kind::Folder:
		return "folder:" + name + (write ? ":write" : "");
	case Kind::Program:
		return "program:" + name;
	case Kind::Audio:
		return "audio";
	case Kind::Microphone:
		return "microphone";
	case Kind::Assistant:
		return "assistant";
	case Kind::Files:
		return "files";
	case Kind::Windows:
		return "windows";
	case Kind::Channels:
		return "channels";
	}
	return "";
}

bool AppCapability::runsAnyCommand() const {
	// Shells and interpreters, by their base name without ".exe" or a version
	static const std::set<std::string, std::less<>> runners = {
	    "ash",   "bash", "bun",        "busybox", "cmd",    "csh",    "dash",    "deno", "doas",
	    "env",   "fish", "ksh",        "lua",     "luajit", "mksh",   "node",    "nu",   "osascript",
	    "perl",  "php",  "powershell", "pwsh",    "py",     "python", "pythonw", "ruby", "sh",
	    "shell", "sudo", "tclsh",      "tcsh",    "wish",   "xargs",  "zsh"};
	if(kind != Kind::Program) return false;
	const std::size_t slash = name.find_last_of("/\\");
	std::string base = slash == std::string::npos ? name : name.substr(slash + 1); // "/usr/bin/python3.12"
	std::ranges::transform(base, base.begin(),
	                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	if(base.ends_with(".exe")) base.resize(base.size() - 4);
	while(!base.empty() && (std::isdigit(static_cast<unsigned char>(base.back())) || base.back() == '.'))
		base.pop_back();
	return runners.contains(base);
}

AppManifest parseApp(const json& manifest) {
	if(!manifest.is_object()) fail("", "expected an object");
	for(const auto& [key, value] : manifest.items())
		if(std::ranges::find(manifestKeys, key) == manifestKeys.end()) fail("", "unknown key '" + key + "'");
	AppManifest read;
	readHeader(manifest, read);
	if(manifest.contains("themes")) read.themes = paths(manifest["themes"], "themes", maxEntries);
	if(manifest.contains("capabilities")) read.capabilities = readCapabilities(manifest["capabilities"]);
	if(manifest.contains("data")) readData(manifest["data"], read);
	if(manifest.contains("assets")) {
		if(!manifest["assets"].is_array()) fail("assets", "expected a list of paths");
		if(manifest["assets"].size() > maxAssets) fail("assets", "more than " + std::to_string(maxAssets) + " paths");
		for(std::size_t i = 0; i < manifest["assets"].size(); ++i)
			read.assets.push_back(assetPath(manifest["assets"][i], "assets[" + std::to_string(i) + "]"));
	}
	if(manifest.contains("web")) read.web = readWeb(manifest["web"]);
	readClients(manifest, read);
	return read;
}

std::vector<AppCapability> usedCapabilities(const json& document) {
	using Kind = AppCapability::Kind;
	std::vector<AppCapability> used;
	addConnections(used, document);
	addServices(used, document);
	if(document.contains("audio")) addCapability(used, {Kind::Audio, "audio", "", false});
	if(hasStep(document, startsListening)) addCapability(used, {Kind::Microphone, "microphone", "", false});
	if(hasStep(document, isAsk)) addCapability(used, {Kind::Assistant, "assistant", "", false});
	if(hasStep(document, showsFileDialog)) addCapability(used, {Kind::Files, "files", "", false});
	if(const auto windows = document.find("windows"); windows != document.end() && !windows->empty())
		addCapability(used, {Kind::Windows, "windows", "", false});
	if(const auto channels = document.find("channels"); channels != document.end() && !channels->empty())
		addCapability(used, {Kind::Channels, "channels", "", false});
	addProgram(used, document);
	return used;
}

std::vector<std::string> undeclaredCapabilities(const AppManifest& manifest, const json& document) {
	std::vector<std::string> missing;
	for(const AppCapability& used : usedCapabilities(document)) {
		const bool declared = std::ranges::any_of(manifest.capabilities, [&used](const AppCapability& capability) {
			if(capability.kind != used.kind) return false;
			if(used.kind == AppCapability::Kind::Network) return covers(capability.name, used.name);
			return capability.name == used.name && (capability.write || !used.write);
		});
		if(!declared) missing.push_back(used.key());
	}
	return missing;
}

AppManifest manifestOf(std::string id, std::string name, std::string entry, const json& document) {
	AppManifest manifest;
	manifest.id = std::move(id);
	manifest.name = std::move(name);
	manifest.entry = std::move(entry);
	manifest.capabilities = usedCapabilities(document);
	return manifest;
}

std::string appId(std::string_view name) {
	std::string id;
	for(const char c : name.substr(0, maxIdLength)) {
		const auto byte = static_cast<unsigned char>(c);
		id += std::isalnum(byte) && byte < 0x80 ? static_cast<char>(std::tolower(byte)) : '-';
	}
	const std::size_t first = id.find_first_not_of('-');
	if(first == std::string::npos) return "app";
	id.erase(0, first);
	id.erase(id.find_last_not_of('-') + 1);
	return id;
}

namespace {

/// A folder as an absolute path that ends in its name: "flow/json/." and "flow/json/" give ".../flow/json".
/// @param folder The folder.
/// @return The path, or empty if there is no folder or it can't be made absolute.
std::filesystem::path namedFolder(const std::filesystem::path& folder) {
	std::error_code error;
	if(folder.empty()) return {};
	const std::filesystem::path place = std::filesystem::absolute(folder, error).lexically_normal();
	if(error) return {};
	return place.has_filename() ? place : place.parent_path();
}

} // namespace

bool isNotationFolder(const std::filesystem::path& folder) {
	const std::filesystem::path name = namedFolder(folder).filename();
	return name == "json" || name == "lisp";
}

std::filesystem::path notationAssets(const std::filesystem::path& folder) {
	return isNotationFolder(folder) ? namedFolder(folder).parent_path() / "assets" : std::filesystem::path();
}

bool insideApp(std::string_view path) {
	if(path.empty() || path.size() > maxPathLength || path.front() == '/') return false;
	if(std::ranges::any_of(path, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':'; }))
		return false;
	std::size_t start = 0;
	while(start <= path.size()) {
		const std::size_t end = std::min(path.find('/', start), path.size());
		const std::string_view part = path.substr(start, end - start);
		if(part == ".." || (part.empty() && end != path.size())) return false;
		start = end + 1;
	}
	return true;
}

} // namespace affresco::format
