#pragma once

/// @file
/// Intelligence for a host: the natives of a settings screen (the calls under `intelligence`, for example the
/// AffrescoUI Launcher's Settings, examples/shared/addons/intelligence) and the agent an app's assistant talks to
/// (ProviderAgent), which answers with the provider the person set up. A host attaches it only to an app the person
/// allowed the `assistant` capability (SCREEN_FORMAT.md, "Apps: app.lisp").

#include "affresco/intelligence/Agent.hpp"
#include "affresco/intelligence/Http.hpp"
#include "affresco/intelligence/Settings.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace affresco::intelligence {

/// What the settings' natives use; the defaults are the system's.
struct CallsOptions {
	std::shared_ptr<affresco::SecretStore> keys; ///< Where keys are kept; null: systemKeys().
	NetworkFactory network = systemNetwork();    ///< Makes the HTTP client of a models list or a test.
	std::function<bool()> claudeInstalled;       ///< Whether claude-code can run; empty: findClaude().
	ClaudeRunner claude;                         ///< Runs claude-code for a test; empty: the installed one.
	std::function<bool()> copilotInstalled;      ///< Whether copilot can run; empty: findCopilot().
	CommandLineRunner copilot;                   ///< Runs copilot for a test; empty: the installed one.
	std::function<void()> changed;               ///< Called on the main thread after the settings changed.
	bool hidden = false; ///< Offer the providers providers.json hides too (for tests of the other providers).
};

/// Registers the settings' natives on a screen. Only the AffrescoUI Launcher's host does: a call step any
/// other screen (or a revision) adds can't change the provider, its base URL or its key.
///
/// - `intelligence.providers` → `{ "current": { provider, model }, "keyStore", "persistent", "providers": [{ id,
///   name, kind, needsKey, takesKey, hasKey, available, baseUrl, editableUrl, model, defaultModel, fixedModels,
///   keyHelp, presets, models }] }`; `hasKey` is a boolean, the key never leaves the keychain; `persistent` is false
///   when the store keeps keys in memory only (no keychain); `models` is the fallback list
///   (`[{ id, name, description? }]`), `defaultModel` the catalogue's default and `fixedModels` whether the list is
///   the whole choice (save refuses another model); `presets` the servers an editable base URL can be set to in one
///   click (`[{ id, name, baseUrl }]`, e.g. Ollama's, LM Studio's and llama-server's for a local model).
/// - `intelligence.models` `{ provider, baseUrl? }` (slow, on a worker thread) → `[{ id, name }]`: the provider's live
///   list with its saved base URL (or the one given, for an editable one: the key goes only to the origin it was
///   saved for) and key, else the catalogue's fallback; a provider with no fallback fails with why (no server
///   answers), and a server that lists no model gives `[]`.
/// - `intelligence.stageKey` `{ provider, key }` → `true`: keeps a key typed in the form in this process's memory
///   only (the field isn't bound to the state), for the next save of that provider; "" forgets it.
/// - `intelligence.save` `{ provider, model?, baseUrl?, key? }` → as `intelligence.providers`: makes it the provider
///   in use; a key given (or staged) goes to the keychain and is forgotten; a base URL that changes erases the key
///   saved for the old one, and a compatible server's key is kept with its origin and sent to that origin only
///   (a key never goes to a server it wasn't given for).
/// - `intelligence.forget` `{ provider }` → as `intelligence.providers`: erases its key.
/// - `intelligence.openKeyHelp` `{ provider }` → `true`: opens the catalogue's page for getting that provider's key.
/// - `intelligence.test` `{ provider?, model?, baseUrl? }` (slow) → `{ ok, message }`: one tiny request to the
///   provider given, with the model and base URL given (the form's, not yet saved; the key goes only to the origin
///   it was saved for, as for `intelligence.models`), else to the provider in use with its model.
/// - `intelligence.speech` → `{ baseUrl, model, system }`: the speech-to-text server on this computer that writes what
///   the person says ("" for none), and whether the system recognises speech itself without one.
/// - `intelligence.saveSpeech` `{ baseUrl, model? }` → as `intelligence.speech`: keeps the server, or none for an empty
///   address; only a loopback address is taken.
/// - `intelligence.testSpeech` `{ baseUrl, model? }` (slow) → `{ ok, message }`: half a second of silence sent to the
///   server the form shows, saved or not.
/// @param screen The screen.
/// @param dataDir The data folder of intelligence.json.
/// @param options What they use.
void registerCalls(affresco::Screen& screen, const std::filesystem::path& dataDir, CallsOptions options = {});

/// What `assistant.models` answers: the provider in use, the person's default model and the models a chat may
/// ask for (the catalogue's, the default first if the catalogue doesn't list it). Nothing secret: no key, no URL.
/// @param catalog The catalogue.
/// @param settings The settings.
/// @return `{ "provider": name, "default": model id, "models": [{ id, name }] }`; with no provider in use, "" and [].
[[nodiscard]] affresco::json assistantModels(const Catalog& catalog, const Settings& settings);

/// Registers `assistant.models` on a screen: a native any screen may call that only reads the settings (see
/// assistantModels()), so the assistant add-on's model picker knows what to offer. It changes nothing. The hosts that
/// attach the agent register it (HostAssistant::attach()); without it the picker hides.
/// @param screen The screen.
/// @param dataDir The data folder of intelligence.json, read at each call.
void registerAssistantModels(affresco::Screen& screen, const std::filesystem::path& dataDir);

/// Registers how much of a change the assistant shows, the person's one choice for every app (Settings::view), on a
/// screen: any screen may read it, and only the person's own click or key changes it.
///
/// - `assistant.view` → `{ "view": "simple" or "advanced" }`: "simple" until they chose.
/// - `assistant.saveView` `{ view }` → as `assistant.view`: keeps it. It fails unless the person's own press runs it
///   (Screen::personPressing()): an agent's reply, a command it runs, a timer or a peer can't choose what the person
///   sees of a change they are asked to accept.
/// @param screen The screen, which owns the natives.
/// @param dataDir The data folder of intelligence.json, read at each call.
void registerAssistantView(affresco::Screen& screen, const std::filesystem::path& dataDir);

/// The agent of a host: made and connected to its screen (author "agent") once a provider is set up.
class HostAssistant {
public:
	/// Nothing is attached yet.
	/// @param executor The main thread (the Application); outlives this.
	/// @param dataDir The data folder of intelligence.json.
	/// @param guideFolder Where the format guide is (readFormatGuide()), read when the agent is attached.
	HostAssistant(affresco::Executor& executor, std::filesystem::path dataDir, std::filesystem::path guideFolder);

	/// Connects the agent to the screen (once: later calls do nothing), and registers `assistant.models`
	/// (registerAssistantModels()). The agent reads intelligence.json at each request, so a provider set up later, in
	/// another process, answers without a restart; until then it says none is set up. Declare the HostAssistant
	/// before the screen: the channel must outlive it.
	/// @param screen The screen.
	/// @return Whether the agent is connected (false only if it couldn't start).
	bool attach(affresco::Screen& screen);

	/// Registers the settings' natives (registerCalls()). The agent isn't attached to this screen, then or
	/// when a provider is saved: the screen that changes the provider has no agent.
	/// @param screen The screen (the Launcher).
	void enableSettings(affresco::Screen& screen);

private:
	affresco::Executor& executor_;         ///< The main thread.
	std::filesystem::path dataDir_;        ///< See the constructor.
	std::filesystem::path guideFolder_;    ///< See the constructor.
	std::unique_ptr<ProviderAgent> agent_; ///< The agent, once connected.
};

} // namespace affresco::intelligence
