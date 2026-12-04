#pragma once

/// @file
/// @brief ProviderAgent: an agent inside the host, connected to its screen as a peer (author "agent"), that answers
/// the requests of the app's own chat (the `ask` step, the assistant add-on) with the provider of intelligence the
/// person set up in the AffrescoUI Launcher. Its changes are revisions like any agent's: proposals that wait for the
/// person's review, never accepted by it.

#include "affresco/intelligence/ClaudeCode.hpp"
#include "affresco/intelligence/Http.hpp"
#include "affresco/intelligence/Settings.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/core/SecretStore.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>

namespace affresco::intelligence {

/// @brief Runs the claude-code provider once: (model, system prompt, input) to its answer.
using ClaudeRunner = CommandLineRunner;

/// @brief The bounds and the parts an agent works with.
struct AgentOptions {
	std::filesystem::path dataDir;               ///< Where intelligence.json is (read at each request).
	Catalog catalog;                             ///< The providers.
	std::string guide;                           ///< SCREEN_FORMAT.md's text (readFormatGuide()).
	std::shared_ptr<affresco::SecretStore> keys; ///< The keys (systemKeys()).
	NetworkFactory network = systemNetwork();    ///< Makes the HTTP client of a request.
	ClaudeRunner claude;                         ///< Runs claude-code; empty: the installed command line.
	CommandLineRunner copilot;                   ///< Runs copilot; empty: the installed command line.
	bool hiddenProviders = true;              ///< Uses a provider the settings don't offer (hiddenProvidersAllowed()).
	int maxSteps = 12;                        ///< The most answers of the model per request.
	int maxRevisions = 6;                     ///< The most revisions per request.
	int maxRuns = 12;                         ///< The most of the app's commands run per request.
	long long maxOutputTokens = 60000;        ///< The most tokens the model writes per request.
	std::chrono::milliseconds budget{240000}; ///< The longest a request may take.
	std::chrono::milliseconds screenTimeout{30000}; ///< The longest the screen may take to answer the agent.
	std::size_t inlineDocument = 32 * 1024;         ///< A screen this large or smaller is sent whole, else its outline.
	/// @brief The most requests taken in any minute; the rest are answered "too many requests", so a step the screen
	/// runs on a timer can't keep the provider busy.
	std::size_t requestsPerMinute = 6;
	/// @brief The outline map (outlineMap()) instead of the whole outline, for get_screen's outline with neither at nor
	/// depth (this many characters at most) and a large screen's first message (inlineDocument at most); 0: off.
	std::size_t outlineMap = 0;
};

/// @brief The agent: a Channel whose other end is the screen (Screen::connect(agent, "agent")).
///
/// Requests from the screen's own chat (`request` messages with `"source": "screen"`) are queued and worked on one at
/// a time on a thread of its own, so the window never waits: it reads the screen and submits revisions through the
/// live protocol (posted to the main thread), and calls the provider (an HTTP client allowing its origin only, or
/// a command line with no tools). A model without tools (claude-code, copilot, a provider with "tools": false, or a
/// server that refuses the tools a provider with "tools": "auto" tries) answers with one JSON object a round, in the
/// same protocol. A request's `options.model` is used when the provider in use lists it, else the person's default.
/// Errors come back as the reply's `error`, without secrets.
class ProviderAgent final : public affresco::Channel {
public:
	/// @brief Starts the thread.
	/// @param executor The main thread (the Application), where messages to the screen are delivered; it outlives
	/// the agent.
	/// @param options The bounds and parts.
	ProviderAgent(affresco::Executor& executor, AgentOptions options);
	/// @brief Stops the request in progress and the thread.
	~ProviderAgent() override;
	ProviderAgent(const ProviderAgent&) = delete;
	ProviderAgent& operator=(const ProviderAgent&) = delete;
	ProviderAgent(ProviderAgent&&) = delete;
	ProviderAgent& operator=(ProviderAgent&&) = delete;

	/// @brief A message from the screen: a request is queued (at most 8 wait, and at most
	/// AgentOptions::requestsPerMinute are taken in a minute; the others are answered "busy" or "too many requests"),
	/// a cancel drops a waiting request or stops the one in progress (its reply isn't sent), an answer to the agent's
	/// own question is handed to it, anything else is ignored. Main thread.
	/// @param message One JSON object.
	void send(std::string_view message) override;

	/// @brief The most requests that wait.
	static constexpr std::size_t maxQueued = 8;
	/// @brief The most attachments a request lists, and the most the agent remembers from earlier requests.
	static constexpr std::size_t maxAttachments = 16;

private:
	/// @brief A request from the chat.
	struct Job {
		std::string id;          ///< The request's id, which the reply names.
		std::string text;        ///< What the person asked.
		std::string model;       ///< The model it asks for (`options.model`), or "" for the person's default.
		affresco::json attached; ///< What the person attached to it: [{ id, name, type, size, ... }].
		affresco::json earlier;  ///< What was attached to the conversation's earlier requests, the same way.
		affresco::json picks;    ///< What the person pointed at on the screen (its "picks", kept to their sizes).
	};

	/// @brief Queues a request from the app's own chat, or answers it "busy" or "too many requests". Main thread.
	/// @param in The request.
	void queue(const affresco::json& in);
	/// @brief Keeps a request's attachments for the later requests, the newest maxAttachments. Main thread.
	/// @param attached The attachments.
	void remember(const affresco::json& attached);
	/// @brief Hands the screen's answer to the agent's own question to the question waiting for it. Main thread.
	/// @param in The answer.
	void receive(const affresco::json& in);
	/// @brief The thread: works on the jobs, one at a time.
	void work();
	/// @brief Works on one request and replies to it.
	/// @param job The request.
	void answer(const Job& job);
	/// @brief Asks the screen something and waits for its answer (the message with the same id). Worker thread.
	/// @param message The message (an id is added).
	/// @return The answer, or nullopt if none came in time or the agent stopped.
	std::optional<affresco::json> ask(affresco::json message);
	/// @brief Asks the screen to run a command and waits for how it ended: after a "waiting" answer, for the run's
	/// second answer (the same id) until @p until, the person's cancel or the stop. Worker thread.
	/// @param message The runCommand (an id is added).
	/// @param until The latest it waits for a run that waits for the person's yes.
	/// @return The last answer (a "waiting" one when the run still waits), or nullopt if none came in time.
	std::optional<affresco::json> askRun(affresco::json message, std::chrono::steady_clock::time_point until);
	/// @brief Sends a message to the screen, on the main thread.
	/// @param message The message.
	void deliver(const affresco::json& message);
	/// @brief Whether the agent is stopping. Any thread.
	/// @return Whether it is.
	[[nodiscard]] bool stopping() const noexcept { return stop_; }
	/// @brief Whether the person cancelled the request in progress. Any thread.
	/// @return Whether they did.
	[[nodiscard]] bool cancelled() const noexcept { return cancelled_; }

	affresco::Executor& executor_;                               ///< The main thread.
	AgentOptions options_;                                       ///< See the constructor.
	std::mutex mutex_;                                           ///< Guards jobs_, answers_ and waiting_.
	std::condition_variable wake_;                               ///< Told of a job, an answer or the stop.
	std::deque<Job> jobs_;                                       ///< Waiting.
	std::map<std::string, affresco::json> answers_;              ///< The screen's answers, by id.
	std::map<std::string, bool> waiting_;                        ///< The ids the worker waits for.
	std::deque<std::chrono::steady_clock::time_point> taken_;    ///< This minute's requests (main thread).
	affresco::json attachedBefore_ = affresco::json::array();    ///< Earlier requests' attachments (main thread).
	std::atomic<bool> stop_ = false;                             ///< Set by the destructor.
	std::string current_;                                        ///< The request in progress (guarded by mutex_).
	std::atomic<bool> cancelled_ = false;                        ///< See cancelled().
	std::atomic<unsigned long> asked_ = 0;                       ///< Numbers the questions.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards deliveries queued after destruction.
	/// @brief The servers and models ("<base URL> <model>") that refused tools: later requests go without them (worker
	/// thread).
	std::set<std::string> noTools_;
	std::thread worker_; ///< Works on the jobs.
	friend class AgentRun;
};

} // namespace affresco::intelligence
