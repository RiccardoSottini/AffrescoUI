#pragma once

/// @file
/// ProviderAgent: an agent inside the host, connected to its screen as a peer (author "agent"), that answers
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
#include <vector>

namespace affresco::intelligence {

/// Runs the claude-code provider once: (model, system prompt, input) to its answer.
using ClaudeRunner = CommandLineRunner;

/// The bounds and the parts an agent works with.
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
	/// The most requests taken in any minute; the rest are answered "too many requests", so a step the screen
	/// runs on a timer can't keep the provider busy.
	std::size_t requestsPerMinute = 6;
	/// The outline map (outlineMap()) instead of the whole outline, for get_screen's outline with neither at nor
	/// depth (this many characters at most) and a large screen's first message (inlineDocument at most); 0: off.
	std::size_t outlineMap = 0;
};

/// The agent: a Channel whose other end is the screen (Screen::connect(agent, "agent")).
///
/// Requests from the screen's own chat (`request` messages with `"source": "screen"`) are queued and worked on one at
/// a time on a thread of its own, so the window never waits: it reads the screen and submits revisions through the
/// live protocol (posted to the main thread), and calls the provider (an HTTP client allowing its origin only, or
/// a command line with no tools). A model without tools (claude-code, copilot, a provider with "tools": false, or a
/// server that refuses the tools a provider with "tools": "auto" tries) answers with one JSON object a round, in the
/// same protocol. A request's `options.model` is used when the provider in use lists it, else the person's default.
/// Errors come back as the reply's `error`, without secrets.
///
/// A request's `options.conversation` (a text of at most maxConversationId bytes) names its conversation: the agent
/// remembers the last maxTurns turns of at most maxConversations conversations (the least recently used goes first),
/// and gives them to the model as quoted data, never as instructions. When it remembers none of a conversation (after
/// a restart), it takes the request's `options.earlier` instead: at most maxTurns `{"asked", "said"}` texts, each cut
/// to maxEarlierText bytes. The files attached in one conversation are offered in that conversation only; requests
/// without a conversation share theirs, and remember no turns.
class ProviderAgent final : public affresco::Channel {
public:
	/// Starts the thread.
	/// @param executor The main thread (the Application), where messages to the screen are delivered; it outlives
	/// the agent.
	/// @param options The bounds and parts.
	ProviderAgent(affresco::Executor& executor, AgentOptions options);
	/// Stops the request in progress and the thread.
	~ProviderAgent() override;
	ProviderAgent(const ProviderAgent&) = delete;
	ProviderAgent& operator=(const ProviderAgent&) = delete;
	ProviderAgent(ProviderAgent&&) = delete;
	ProviderAgent& operator=(ProviderAgent&&) = delete;

	/// A message from the screen: a request is queued (at most 8 wait, and at most
	/// AgentOptions::requestsPerMinute are taken in a minute; the others are answered "busy" or "too many requests"),
	/// a cancel drops a waiting request or stops the one in progress (its reply isn't sent), an answer to the agent's
	/// own question is handed to it, anything else is ignored. Main thread.
	/// @param message One JSON object.
	void send(std::string_view message) override;

	/// The most requests that wait.
	static constexpr std::size_t maxQueued = 8;
	/// The most attachments a request lists, and the most the agent remembers of a conversation's earlier requests.
	static constexpr std::size_t maxAttachments = 16;
	/// The most conversations remembered; the least recently used is forgotten first.
	static constexpr std::size_t maxConversations = 20;
	/// The most turns remembered of a conversation, and taken from a request's `options.earlier`.
	static constexpr std::size_t maxTurns = 6;
	/// The longest conversation id (`options.conversation`), in bytes; a longer one is ignored.
	static constexpr std::size_t maxConversationId = 100;
	/// The most bytes of each text of `options.earlier` (cut on a character boundary).
	static constexpr std::size_t maxEarlierText = 400;
	/// The most bytes of a request and of a reply kept in a remembered turn (cut on a character boundary).
	static constexpr std::size_t maxTurnText = 1000;

private:
	/// A request from the chat.
	struct Job {
		std::string id;           ///< The request's id, which the reply names.
		std::string text;         ///< What the person asked.
		std::string model;        ///< The model it asks for (`options.model`), or "" for the person's default.
		std::string conversation; ///< Its conversation (`options.conversation`), or "" for none.
		bool plain = false;       ///< Whether the person reads changes without code (`options.view` is "simple").
		affresco::json attached;  ///< What the person attached to it: [{ id, name, type, size, ... }].
		affresco::json earlier;   ///< What was attached to the conversation's earlier requests, the same way.
		affresco::json picks;     ///< What the person pointed at on the screen (its "picks", kept to their sizes).
		affresco::json resumed;   ///< The turns its `options.earlier` gives, checked: [{ asked, said }].
		/// The conversation's earlier turns, oldest first, as the model is given them. Each is `{asked, said}`, with
		/// `proposals` and `failed` when there are any; set when the work on it starts.
		affresco::json turns = affresco::json::array();
	};

	/// What the agent remembers of one conversation (guarded by mutex_).
	struct Memory {
		std::deque<affresco::json> turns;                  ///< Its last maxTurns turns, oldest first.
		affresco::json attached = affresco::json::array(); ///< Its attachments, the newest maxAttachments.
		unsigned long long used = 0;                       ///< When it was last used, as a count of uses.
	};

	/// Queues a request from the app's own chat, or answers it "busy" or "too many requests". Main thread.
	/// @param in The request.
	void queue(const affresco::json& in);
	/// A conversation's memory, made if there is none (the least recently used one is forgotten when there are
	/// maxConversations already), and marked used. Holds mutex_.
	/// @param conversation The conversation's id, or "".
	/// @return It.
	Memory& memoryOf(const std::string& conversation);
	/// Gives a job its conversation's earlier turns: the ones remembered, or else the ones its request resumes
	/// (which are remembered from then on). Holds mutex_.
	/// @param job The job.
	void giveTurns(Job& job);
	/// Remembers a request and its reply as a turn of its conversation, if it has one. Holds mutex_.
	/// @param job The request.
	/// @param said The reply's text, or (with failed true) why it failed.
	/// @param failed Whether it failed.
	/// @param proposals The proposals it opened.
	void rememberTurn(const Job& job, const std::string& said, bool failed, const std::vector<int>& proposals);
	/// Hands the screen's answer to the agent's own question to the question waiting for it. Main thread.
	/// @param in The answer.
	void receive(const affresco::json& in);
	/// The thread: works on the jobs, one at a time.
	void work();
	/// Works on one request and replies to it.
	/// @param job The request.
	void answer(const Job& job);
	/// Asks the screen something and waits for its answer (the message with the same id). Worker thread.
	/// @param message The message (an id is added).
	/// @return The answer, or nullopt if none came in time or the agent stopped.
	std::optional<affresco::json> ask(affresco::json message);
	/// Asks the screen to run a command and waits for how it ended: after a "waiting" answer, for the run's
	/// second answer (the same id) until @p until, the person's cancel or the stop. Worker thread.
	/// @param message The runCommand (an id is added).
	/// @param until The latest it waits for a run that waits for the person's yes.
	/// @return The last answer (a "waiting" one when the run still waits), or nullopt if none came in time.
	std::optional<affresco::json> askRun(affresco::json message, std::chrono::steady_clock::time_point until);
	/// Withdraws runs of the agent's own that wait for the person's yes, so the app asks no more. Any thread.
	/// @param runs The runs' numbers.
	void withdraw(const std::vector<int>& runs);
	/// Sends a message to the screen, on the main thread.
	/// @param message The message.
	void deliver(const affresco::json& message);
	/// Whether the agent is stopping. Any thread.
	/// @return Whether it is.
	[[nodiscard]] bool stopping() const noexcept { return stop_; }
	/// Whether the person cancelled the request in progress. Any thread.
	/// @return Whether they did.
	[[nodiscard]] bool cancelled() const noexcept { return cancelled_; }

	affresco::Executor& executor_;                            ///< The main thread.
	AgentOptions options_;                                    ///< See the constructor.
	std::mutex mutex_;                                        ///< Guards jobs_, answers_, waiting_ and conversations_.
	std::condition_variable wake_;                            ///< Told of a job, an answer or the stop.
	std::deque<Job> jobs_;                                    ///< Waiting.
	std::map<std::string, affresco::json> answers_;           ///< The screen's answers, by id.
	std::map<std::string, bool> waiting_;                     ///< The ids the worker waits for.
	std::deque<std::chrono::steady_clock::time_point> taken_; ///< This minute's requests (main thread).
	std::map<std::string, Memory> conversations_;             ///< By conversation id ("": requests without one).
	unsigned long long uses_ = 0;                             ///< Counts the uses of conversations_.
	std::atomic<bool> stop_ = false;                          ///< Set by the destructor.
	std::string current_;                                     ///< The request in progress (guarded by mutex_).
	std::atomic<bool> cancelled_ = false;                     ///< See cancelled().
	std::atomic<unsigned long> asked_ = 0;                    ///< Numbers the questions.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards deliveries queued after destruction.
	/// The servers and models ("<base URL> <model>") that refused tools: later requests go without them (worker
	/// thread).
	std::set<std::string> noTools_;
	/// How many requests in a row a server and model whose tools are only tried answered first without calling
	/// one, by toolsKey (worker thread): at two, it is remembered in noTools_.
	std::map<std::string, int> toolless_;
	std::thread worker_; ///< Works on the jobs.
	friend class AgentRun;
};

} // namespace affresco::intelligence
