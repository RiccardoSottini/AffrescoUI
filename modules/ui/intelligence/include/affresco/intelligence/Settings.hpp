#pragma once

/// @file
/// The intelligence settings every app shares: which provider and model the assistant uses
/// (`<data dir>/intelligence.json`, never a key), the catalogue of providers (providers.json) and where each
/// provider's key is kept (the system's keychain).

#include <affresco/core/Json.hpp>
#include <affresco/core/SecretStore.hpp>
#include <affresco/speech/Server.hpp>

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::intelligence {

/// How a provider is spoken to.
enum class Kind {
	Anthropic,        ///< The Messages API, with an x-api-key.
	OpenAI,           ///< Chat Completions, with a Bearer key.
	OpenAICompatible, ///< Chat Completions at a base URL the person gives, a key optional.
	ClaudeCode,       ///< The person's own Claude Code command line, run with no tools.
	Copilot,          ///< The person's own GitHub Copilot command line, run with no tools.
};

/// Whether a provider's model is given tools ("tools" in providers.json).
enum class Tools {
	Given, ///< The API takes tools: the agent's bounded tool loop (true, the default of the API kinds).
	None,  ///< None: the model answers with one JSON object a round (false, the default of a command line).
	/// Tried ("auto"): given, and if the server refuses them, the request goes on with the JSON answers, as with None
	/// (a local model may lack tool calling). A first answer that calls none is read as a JSON answer or as the reply.
	Tried,
};

/// A server a provider's base URL can be set to in one click (a local model's server).
struct Preset {
	std::string id;      ///< E.g. "ollama".
	std::string name;    ///< For people, e.g. "Ollama".
	std::string baseUrl; ///< E.g. "http://127.0.0.1:11434/v1".
};
/// Whether a provider is the person's own command line (claude-code, copilot): run with no tools, it answers
/// with the agent's JSON protocol, and takes no key and no base URL.
/// @param kind How it is spoken to.
/// @return Whether it is.
[[nodiscard]] bool runsCommandLine(Kind kind);

/// A model a provider offers.
struct Model {
	std::string id;   ///< What the API is sent, for example "claude-sonnet-5-5".
	std::string name; ///< For people, for example "Claude Sonnet 5.5".
	/// When to use it, one line per language (`{"en": ..., "es": ...}`), or null.
	affresco::json description;
};

/// One provider of the catalogue (providers.json).
struct Provider {
	std::string id;             ///< E.g. "anthropic".
	std::string name;           ///< For people, e.g. "Anthropic (Claude)".
	Kind kind = Kind::OpenAI;   ///< How it is spoken to.
	std::string baseUrl;        ///< Its default base URL ("" for a command line).
	bool needsKey = false;      ///< Whether it can't work without a key.
	std::string keyHelp;        ///< Where to get a key (or the program), for people.
	std::string model;          ///< The model chosen when the person hasn't chosen one.
	std::vector<Model> models;  ///< The fallback list, when the live one can't be read.
	bool shown = true;          ///< Whether the settings offer it ("shown" in providers.json); a hidden one isn't used.
	bool fixedModels = false;   ///< Whether models is the whole choice ("fixedModels"): no live list, no other model.
	Tools tools = Tools::Given; ///< Whether its model is given tools ("tools": true, false or "auto").
	std::vector<Preset> presets; ///< Servers its base URL can be set to ("presets"; an openai-compatible one only).
	/// The longest one answer of the model may take ("timeout", in seconds, 10 to 600; 120 by default): a local
	/// model loaded on its first request takes longer. A request may take twice this, if that is longer than the
	/// agent's budget (AgentOptions::budget).
	std::chrono::seconds timeout{120};

	/// Whether the catalogue lists a model of this provider.
	/// @param wanted The model.
	/// @return Whether models has it.
	[[nodiscard]] bool lists(const std::string& wanted) const;
	/// The model a request uses: the one it asks for if the catalogue lists it, else the default given.
	/// @param requested The model the request asks for, or "".
	/// @param otherwise The person's default (Endpoint::model).
	/// @return It.
	[[nodiscard]] std::string modelFor(const std::string& requested, const std::string& otherwise) const;
};

/// The catalogue of providers.
struct Catalog {
	std::vector<Provider> providers; ///< In the order they are shown.

	/// Finds a provider.
	/// @param id Its id.
	/// @return It, or nullptr.
	[[nodiscard]] const Provider* find(const std::string& id) const;
	/// Reads a catalogue file.
	/// @param file providers.json.
	/// @return The catalogue.
	/// @throws std::runtime_error If it can't be read or a provider is malformed.
	[[nodiscard]] static Catalog load(const std::filesystem::path& file);
	/// Reads a catalogue.
	/// @param document `{ "providers": [...] }`.
	/// @param source Where it came from, for the error.
	/// @return The catalogue.
	/// @throws std::runtime_error If a provider is malformed.
	[[nodiscard]] static Catalog fromJson(const affresco::json& document, const std::string& source);
	/// The catalogue built into the library (modules/ui/intelligence/providers.json).
	/// @return It.
	[[nodiscard]] static Catalog standard();
};

/// What the person chose for one provider.
struct ProviderChoice {
	std::string baseUrl; ///< Their base URL, or "" for the provider's default.
	std::string model;   ///< Their model, or "" for the provider's default.
};

/// How much of a change the assistant shows the person (examples/shared/addons/assistant): the same proposals, rules
/// and history behind both, only what is shown differs.
enum class AssistantView {
	Simple,   ///< In words: what a change does and affects, with no code.
	Advanced, ///< Its lines, its diff and its source too.
};

/// A view's name, as the settings file and the natives write it.
/// @param view The view.
/// @return "simple" or "advanced".
[[nodiscard]] std::string_view viewName(AssistantView view);

/// The view of a name.
/// @param name "simple" or "advanced".
/// @return It, or nullopt for any other text.
[[nodiscard]] std::optional<AssistantView> viewOf(const std::string& name);

/// The settings in `<data dir>/intelligence.json`: never a key.
struct Settings {
	std::string provider;                            ///< The provider in use, or "" for none.
	std::string model;                               ///< Its model, or "" for its default.
	std::map<std::string, ProviderChoice> providers; ///< What was chosen per provider.
	/// The speech-to-text server on this computer that writes what the person says; nullopt until they set one.
	std::optional<affresco::speech::Server> speech;
	std::optional<AssistantView> view; ///< How much the assistant shows, in every app; nullopt until they chose.

	/// The settings file in a data folder.
	/// @param dataDir The folder (Screen::defaultDataDirectory() or --data).
	/// @return `<dataDir>/intelligence.json`.
	[[nodiscard]] static std::filesystem::path file(const std::filesystem::path& dataDir);
	/// Reads the settings; a missing or malformed file gives none.
	/// @param dataDir The data folder.
	/// @return The settings.
	[[nodiscard]] static Settings load(const std::filesystem::path& dataDir);
	/// Writes the settings atomically (a new file renamed over the old one), readable by this user only.
	/// @param dataDir The data folder, created if needed.
	/// @throws std::runtime_error If it can't be written.
	void save(const std::filesystem::path& dataDir) const;

	/// The settings as JSON.
	/// @return `{ provider, model, providers: { id: { baseUrl?, model? } }, speech?: { baseUrl, model? },
	/// assistant?: { view } }`.
	[[nodiscard]] affresco::json toJson() const;
	/// Reads settings from JSON, ignoring what is malformed (and any field but those of toJson()).
	/// @param value The JSON.
	/// @return The settings.
	[[nodiscard]] static Settings fromJson(const affresco::json& value);
};

/// A provider as it is configured: the catalogue's entry with the person's choices.
struct Endpoint {
	const Provider* provider = nullptr; ///< The catalogue's entry.
	std::string baseUrl;                ///< The base URL in use, without a trailing "/".
	std::string model;                  ///< The model in use.
	std::string key;                    ///< The key, read from the keychain at the moment it is needed; may be "".
};

/// The provider the settings name, with its base URL and model (no key). A provider with fixedModels gives
/// its default model in place of a saved one it doesn't list.
/// @param catalog The catalogue.
/// @param settings The settings.
/// @param providerId A provider to use instead of the settings' one, or "".
/// @return It, or nullopt if no (known) provider is chosen.
[[nodiscard]] std::optional<Endpoint> endpointOf(const Catalog& catalog, const Settings& settings,
                                                 const std::string& providerId = {});

/// A base URL the person gives: https, or http on the loopback; no more than 512 characters; no query.
/// @param url The URL.
/// @return It, without a trailing "/".
/// @throws std::runtime_error If it isn't one.
[[nodiscard]] std::string cleanBaseUrl(std::string url);

/// Checks an endpoint's base URL at the moment of a request, as cleanBaseUrl() would (intelligence.json may
/// have been edited by hand).
/// @param endpoint The endpoint.
/// @return Why it can't be used, for people, or nullopt.
[[nodiscard]] std::optional<std::string> checkBaseUrl(const Endpoint& endpoint);

/// The keychain entry of a provider's key.
/// @param providerId The provider.
/// @return E.g. "intelligence/anthropic".
[[nodiscard]] std::string keyName(const std::string& providerId);

/// The key to send to an endpoint. An API provider's key is kept as it is (it only goes to the catalogue's
/// URL); a compatible server's is kept with the origin it was given for (`{"origin", "key"}`) and given only for
/// that origin, so a base URL changed outside the settings (intelligence.json edited) never receives it.
/// @param keys The store.
/// @param endpoint The endpoint, with the base URL in use.
/// @return The key, or "" if there is none for it.
[[nodiscard]] std::string readKey(affresco::SecretStore& keys, const Endpoint& endpoint);

/// Keeps a key for an endpoint, as readKey() reads it.
/// @param keys The store.
/// @param endpoint The endpoint, with the base URL the key is given for.
/// @param key The key.
/// @return Whether it was kept.
bool writeKey(affresco::SecretStore& keys, const Endpoint& endpoint, const std::string& key);

/// The examples' secret store: the system's keychain, under the service "AffrescoUI". For tests only, the
/// environment variable `AFFRESCOUI_KEYS=memory` makes it a store in this process's memory.
/// @return It (one per process).
[[nodiscard]] std::shared_ptr<affresco::SecretStore> systemKeys();

/// Whether the providers providers.json hides may be used: for tests only, when the environment variable
/// `AFFRESCOUI_PROVIDERS=all` is set (for example the end-to-end test's OpenAI-compatible stand-in server).
/// @return Whether they may.
[[nodiscard]] bool hiddenProvidersAllowed();

/// Whether a store keeps keys after the process ends (the system's keychain), not in memory only (for example Linux
/// without a Secret Service).
/// @param keys The store.
/// @return Whether it does.
[[nodiscard]] bool persistent(const affresco::SecretStore& keys);

/// A kind's name in providers.json.
/// @param kind The kind.
/// @return E.g. "openai-compatible".
[[nodiscard]] std::string kindName(Kind kind);

} // namespace affresco::intelligence
