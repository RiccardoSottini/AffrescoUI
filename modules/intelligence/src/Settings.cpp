/// @file
/// The intelligence settings, the catalogue of providers and where keys are kept (Settings.hpp).

#include "affresco/intelligence/Settings.hpp"

#include "affresco/intelligence/Http.hpp"
#include "Catalog.hpp" // made from providers.json

#include <affresco/core/Portable.hpp>
#include <affresco/net/SignIn.hpp>
#include <affresco/net/Url.hpp>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace affresco::intelligence {

using affresco::json;

namespace {

/// A kind by its name in providers.json.
/// @param name The name.
/// @return The kind.
/// @throws std::runtime_error If it isn't one.
Kind kindOf(const std::string& name) {
	if(name == "anthropic") return Kind::Anthropic;
	if(name == "openai") return Kind::OpenAI;
	if(name == "openai-compatible") return Kind::OpenAICompatible;
	if(name == "claude-code") return Kind::ClaudeCode;
	if(name == "copilot") return Kind::Copilot;
	throw std::runtime_error("providers.json: unknown kind '" + name + "'");
}

/// A text member of an object, or a default when it is missing or not text.
/// @param object The object.
/// @param key The member.
/// @param otherwise The default.
/// @return It.
std::string text(const json& object, const char* key, const std::string& otherwise = {}) {
	const auto found = object.find(key);
	return found != object.end() && found->is_string() ? found->get<std::string>() : otherwise;
}

/// Whether a provider's model is given tools: "tools" (true, false or "auto"), else its kind's default.
/// @param value The provider's JSON.
/// @param kind Its kind.
/// @return It.
/// @throws std::runtime_error If "tools" is another value, or gives a command line tools (it runs with none).
Tools toolsOf(const json& value, Kind kind) {
	const auto found = value.find("tools");
	if(found == value.end() || runsCommandLine(kind)) {
		if(found != value.end() && *found != false)
			throw std::runtime_error(R"(providers.json: a command line runs with no tools ("tools": false))");
		return runsCommandLine(kind) ? Tools::None : Tools::Given;
	}
	if(found->is_boolean()) return found->get<bool>() ? Tools::Given : Tools::None;
	if(*found == "auto") return Tools::Tried;
	throw std::runtime_error(R"(providers.json: "tools" is true, false or "auto")");
}

/// The longest one answer may take: "timeout", in seconds.
/// @param value The provider's JSON.
/// @return It: 120 s by default.
/// @throws std::runtime_error If it isn't a number of seconds from 10 to 600.
std::chrono::seconds timeoutOf(const json& value) {
	const auto found = value.find("timeout");
	if(found == value.end()) return std::chrono::seconds(120);
	if(!found->is_number_integer() || *found < 10 || *found > 600)
		throw std::runtime_error(R"(providers.json: "timeout" is a number of seconds from 10 to 600)");
	return std::chrono::seconds(found->get<int>());
}

/// The servers a provider's base URL can be set to: "presets", each { id, name, baseUrl }.
/// @param value The provider's JSON.
/// @param kind Its kind.
/// @return Them (at most 8).
/// @throws std::runtime_error If one is malformed, its base URL isn't one cleanBaseUrl() takes, or the provider's base
/// URL isn't the person's to change (any kind but openai-compatible).
std::vector<Preset> presetsOf(const json& value, Kind kind) {
	std::vector<Preset> presets;
	const auto found = value.find("presets");
	if(found == value.end()) return presets;
	if(kind != Kind::OpenAICompatible || !found->is_array() || found->size() > 8)
		throw std::runtime_error(
		    R"(providers.json: "presets" is a list of at most 8, for an openai-compatible provider)");
	for(const json& preset : *found) {
		if(!preset.is_object() || text(preset, "id").empty() || text(preset, "name").empty())
			throw std::runtime_error("providers.json: a preset needs an id, a name and a base URL");
		presets.push_back({text(preset, "id"), text(preset, "name"), cleanBaseUrl(text(preset, "baseUrl"))});
	}
	return presets;
}

/// Reads one provider of the catalogue.
/// @param value Its JSON.
/// @return It.
/// @throws std::runtime_error If it has no id or name, or an unknown kind.
Provider providerOf(const json& value) {
	if(!value.is_object()) throw std::runtime_error("providers.json: a provider isn't an object");
	Provider provider;
	provider.id = text(value, "id");
	provider.name = text(value, "name");
	if(provider.id.empty() || provider.name.empty())
		throw std::runtime_error("providers.json: a provider needs an id and a name");
	provider.kind = kindOf(text(value, "kind"));
	provider.baseUrl = text(value, "baseUrl");
	provider.needsKey = value.value("needsKey", false);
	provider.keyHelp = text(value, "keyHelp");
	provider.model = text(value, "model");
	provider.shown = value.value("shown", true);
	provider.fixedModels = value.value("fixedModels", false);
	provider.tools = toolsOf(value, provider.kind);
	provider.timeout = timeoutOf(value);
	provider.presets = presetsOf(value, provider.kind);
	for(const json& model : value.value("models", json::array()))
		if(model.is_object() && !text(model, "id").empty()) {
			const auto description = model.find("description");
			provider.models.push_back({text(model, "id"), text(model, "name", text(model, "id")),
			                           description != model.end() && description->is_object() ? *description : json()});
		}
	return provider;
}

/// Writes a file readable by this user only, replacing what is there at once: a new file renamed over it.
/// @param file The file; its folder must exist.
/// @param content What it holds.
/// @throws std::runtime_error If it can't be written.
void writeAtomically(const std::filesystem::path& file, const std::string& content) {
	static std::atomic<unsigned> counter{0};
#ifdef _WIN32
	const std::filesystem::path temporary =
	    file.string() + "." + std::to_string(_getpid()) + "-" + std::to_string(counter++) + ".tmp";
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		if(!(out << content) || !out.flush()) throw std::runtime_error("can't write " + temporary.string());
	}
#else
	const std::filesystem::path temporary =
	    file.string() + "." + std::to_string(getpid()) + "-" + std::to_string(counter++) + ".tmp";
	const int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
	if(descriptor < 0) throw std::runtime_error("can't create " + temporary.string());
	std::size_t written = 0;
	while(written < content.size()) {
		const ssize_t count = ::write(descriptor, content.data() + written, content.size() - written);
		if(count <= 0) break;
		written += static_cast<std::size_t>(count);
	}
	const bool synced = ::fsync(descriptor) == 0;
	::close(descriptor);
	if(written != content.size() || !synced) {
		std::filesystem::remove(temporary);
		throw std::runtime_error("can't write " + temporary.string());
	}
#endif
	std::error_code error;
	std::filesystem::rename(temporary, file, error);
	if(error) {
		std::filesystem::remove(temporary, error);
		throw std::runtime_error("can't replace " + file.string());
	}
}

/// The model an endpoint uses: the settings' when the provider is the one in use, else the provider's
/// chosen one, else its default; its default too when its models are fixed and the chosen one isn't among them.
/// @param provider The provider.
/// @param settings The settings.
/// @param choice What was chosen for the provider, or nullptr.
/// @param id The provider's id.
/// @return The model's id.
std::string modelOf(const Provider& provider, const Settings& settings, const ProviderChoice* choice,
                    const std::string& id) {
	std::string model = provider.model;
	if(id == settings.provider && !settings.model.empty()) model = settings.model;
	else if(choice != nullptr && !choice->model.empty()) model = choice->model;
	if(provider.fixedModels && !provider.lists(model)) return provider.model; // e.g. a retired one
	return model;
}

} // namespace

const Provider* Catalog::find(const std::string& id) const {
	for(const Provider& provider : providers)
		if(provider.id == id) return &provider;
	return nullptr;
}

bool Provider::lists(const std::string& wanted) const {
	return std::ranges::any_of(models, [&wanted](const Model& offered) { return offered.id == wanted; });
}

std::string Provider::modelFor(const std::string& requested, const std::string& otherwise) const {
	return !requested.empty() && lists(requested) ? requested : otherwise;
}

Catalog Catalog::load(const std::filesystem::path& file) {
	std::ifstream in(file);
	if(!in) throw std::runtime_error("can't read " + file.string());
	return fromJson(json::parse(in, nullptr, false), file.string());
}

Catalog Catalog::fromJson(const json& document, const std::string& source) {
	if(!document.is_object() || !document.contains("providers") || !document["providers"].is_array())
		throw std::runtime_error(source + ": expected { \"providers\": [...] }");
	Catalog catalog;
	for(const json& provider : document["providers"]) catalog.providers.push_back(providerOf(provider));
	return catalog;
}

Catalog Catalog::standard() { return fromJson(json::parse(standardCatalog()), "providers.json"); }

std::string_view viewName(AssistantView view) { return view == AssistantView::Advanced ? "advanced" : "simple"; }

std::optional<AssistantView> viewOf(const std::string& name) {
	if(name == "simple") return AssistantView::Simple;
	if(name == "advanced") return AssistantView::Advanced;
	return std::nullopt;
}

std::filesystem::path Settings::file(const std::filesystem::path& dataDir) { return dataDir / "intelligence.json"; }

Settings Settings::load(const std::filesystem::path& dataDir) {
	std::ifstream in(file(dataDir));
	if(!in) return {};
	return fromJson(json::parse(in, nullptr, false));
}

void Settings::save(const std::filesystem::path& dataDir) const {
	std::error_code error;
	if(!std::filesystem::exists(dataDir, error)) std::filesystem::create_directories(dataDir, error);
#ifndef _WIN32
	::chmod(dataDir.c_str(), 0700); // the data folder is this user's: history, state and these settings, every save
#endif
	writeAtomically(file(dataDir), toJson().dump(1, '\t') + "\n");
}

json Settings::toJson() const {
	json choices = json::object();
	for(const auto& [id, choice] : providers) {
		json entry = json::object();
		if(!choice.baseUrl.empty()) entry["baseUrl"] = choice.baseUrl;
		if(!choice.model.empty()) entry["model"] = choice.model;
		choices[id] = entry;
	}
	json settings = {{"provider", provider}, {"model", model}, {"providers", choices}};
	if(speech) {
		settings["speech"] = {{"baseUrl", speech->baseUrl}};
		if(!speech->model.empty()) settings["speech"]["model"] = speech->model;
	}
	if(view) settings["assistant"] = {{"view", viewName(*view)}};
	return settings;
}

Settings Settings::fromJson(const json& value) {
	Settings settings;
	if(!value.is_object()) return settings;
	settings.provider = text(value, "provider");
	settings.model = text(value, "model");
	const auto choices = value.find("providers");
	if(choices != value.end() && choices->is_object())
		for(const auto& [id, choice] : choices->items())
			if(choice.is_object()) settings.providers[id] = {text(choice, "baseUrl"), text(choice, "model")};
	const auto speech = value.find("speech");
	if(speech != value.end() && speech->is_object() && !text(*speech, "baseUrl").empty())
		settings.speech = affresco::speech::Server{text(*speech, "baseUrl"), text(*speech, "model")};
	const auto assistant = value.find("assistant");
	if(assistant != value.end() && assistant->is_object()) settings.view = viewOf(text(*assistant, "view"));
	return settings;
}

std::optional<Endpoint> endpointOf(const Catalog& catalog, const Settings& settings, const std::string& providerId) {
	const std::string id = providerId.empty() ? settings.provider : providerId;
	const Provider* provider = catalog.find(id);
	if(provider == nullptr) return std::nullopt;
	Endpoint endpoint;
	endpoint.provider = provider;
	const auto found = settings.providers.find(id);
	const ProviderChoice* choice = found == settings.providers.end() ? nullptr : &found->second;
	// Only a compatible server's base URL is the person's: the API providers' keys go to the catalogue's URL alone
	const bool own = provider->kind == Kind::OpenAICompatible && choice != nullptr && !choice->baseUrl.empty();
	endpoint.baseUrl = own ? choice->baseUrl : provider->baseUrl;
	while(endpoint.baseUrl.ends_with('/')) endpoint.baseUrl.pop_back();
	endpoint.model = modelOf(*provider, settings, choice, id);
	return endpoint;
}

std::string cleanBaseUrl(std::string url) {
	while(url.ends_with('/')) url.pop_back();
	const std::optional<affresco::net::Url> parsed = affresco::net::parseUrl(url);
	if(url.size() > 512 || !parsed || (parsed->scheme != "https" && parsed->scheme != "http"))
		throw std::runtime_error("the base URL must be an https:// URL, or http:// on this computer");
	if(parsed->scheme == "http" && !affresco::net::isLoopback(parsed->host))
		throw std::runtime_error(
		    "http:// is only for a server on this computer (127.0.0.1 or localhost): use https://");
	if(url.find_first_of("?#") != std::string::npos) throw std::runtime_error("the base URL can't have a query");
	return url;
}

std::optional<std::string> checkBaseUrl(const Endpoint& endpoint) {
	try {
		(void)cleanBaseUrl(endpoint.baseUrl);
		return std::nullopt;
	} catch(const std::exception& error) {
		return endpoint.provider->name + ": " + error.what() + " (check it in the AffrescoUI Launcher's Settings)";
	}
}

std::string keyName(const std::string& providerId) { return "intelligence/" + providerId; }

std::string readKey(affresco::SecretStore& keys, const Endpoint& endpoint) {
	if(endpoint.provider == nullptr || runsCommandLine(endpoint.provider->kind)) return "";
	const std::string stored = keys.read(keyName(endpoint.provider->id)).value_or("");
	if(endpoint.provider->kind != Kind::OpenAICompatible) return stored;
	// A compatible server's key is kept with the origin it was given for, and goes to that origin only
	const json bound = json::parse(stored, nullptr, false);
	const std::optional<std::string> origin = originOf(endpoint.baseUrl);
	if(!bound.is_object() || !origin || text(bound, "origin") != *origin) return "";
	return text(bound, "key");
}

bool writeKey(affresco::SecretStore& keys, const Endpoint& endpoint, const std::string& key) {
	if(endpoint.provider == nullptr || runsCommandLine(endpoint.provider->kind)) return false;
	const std::string name = keyName(endpoint.provider->id);
	if(endpoint.provider->kind != Kind::OpenAICompatible) return keys.write(name, key);
	const std::optional<std::string> origin = originOf(endpoint.baseUrl);
	return origin && keys.write(name, json{{"origin", *origin}, {"key", key}}.dump());
}

std::shared_ptr<affresco::SecretStore> systemKeys() {
	static const std::shared_ptr<affresco::SecretStore> store = []() -> std::shared_ptr<affresco::SecretStore> {
		// For tests only: AFFRESCOUI_KEYS=memory keeps every key in this process's memory, never in the keychain
		if(affresco::environmentVariable("AFFRESCOUI_KEYS") == "memory")
			return std::make_shared<affresco::MemorySecretStore>();
		return affresco::net::systemSecretStore("AffrescoUI");
	}();
	return store;
}

bool hiddenProvidersAllowed() {
	static const bool allowed = [] { return affresco::environmentVariable("AFFRESCOUI_PROVIDERS") == "all"; }();
	return allowed;
}

bool persistent(const affresco::SecretStore& keys) { return keys.name() != "memory"; }

std::string kindName(Kind kind) {
	switch(kind) {
	case Kind::Anthropic:
		return "anthropic";
	case Kind::OpenAI:
		return "openai";
	case Kind::OpenAICompatible:
		return "openai-compatible";
	case Kind::ClaudeCode:
		return "claude-code";
	case Kind::Copilot:
		return "copilot";
	}
	return "openai";
}

bool runsCommandLine(Kind kind) { return kind == Kind::ClaudeCode || kind == Kind::Copilot; }

} // namespace affresco::intelligence
