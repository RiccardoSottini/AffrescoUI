#pragma once

/// @file
/// A server asked in words (`:ask {:answers assistant :for [guest] :keep "30d"}`, RFC 0009 section 8). An asking is
/// answered with words, with a command for the person to confirm, or with a proposal; what the app couldn't do is kept.
///
/// Whoever answers reads as the person who asked, and as an agent besides: through their contract and their rules, and
/// never a private field. It runs nothing and decides nothing.

#include <affresco/ask/Dialogue.hpp>
#include <affresco/ask/Ledger.hpp>
#include <affresco/ask/Model.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace affresco::ask {

/// What a program says of being asked.
struct Terms {
	std::string resource{};           ///< Who answers: a `defresource` whose `:is` is `model`.
	std::vector<std::string> roles{}; ///< Who may ask.
	std::int64_t keepMs = 0;          ///< How long what was said is kept; 0: no longer than it takes.
	Bounds bounds{};                  ///< What a viewer may ask, and what all of it may cost in a day.
	std::string currency{};           ///< The budget's, or "".
};
/// Reads them: `:ask {:answers assistant :for [guest owner] :keep "30d" :perMinute 6 :tokensPerDay 50000}`, and the
/// resource's `:budget {:day 5 :currency EUR}`.
/// @param program The program. @return They; std::nullopt if it isn't asked.
/// @throws std::invalid_argument With a sentence, if they can't be followed.
[[nodiscard]] std::optional<Terms> termsOf(const server::Program& program);

/// What a model costs, in the budget's currency for a million tokens.
struct Price {
	double in = 0;  ///< Those it reads.
	double out = 0; ///< Those it writes.
};

/// What an Asking is handed. Its functions are called on its own threads and may wait.
struct AskingOptions {
	std::shared_ptr<Model> model;   ///< Who answers.
	std::shared_ptr<Ledger> ledger; ///< Where askings are kept.
	/// Asks the running server something, where it lives, and waits for the answer (server::Home::ask()).
	std::function<server::Answer(std::function<server::Answer(server::Server&)> question)> server;
	std::function<std::int64_t()> clock; ///< The time, in ms since 1970.
	std::optional<Price> price{};        ///< What the model costs; nothing: it isn't said, and no cost is counted.
	/// Offers a change of the app, as version control takes it: `{"message", "set"}`, by the viewer, who is an agent.
	/// Gives `{"type": "proposed", "proposal": "p_31"}` or `{"type": "refused", "kind", "message"}`. Empty: this server
	/// takes no proposal, and what is asked for is only kept.
	std::function<json(const server::Viewer& viewer, const json& revision)> propose{};
	/// The `program` of an earlier version, by its commit; empty: none is known.
	std::function<std::optional<json>(const std::string& commit)> programAt{};
	/// A trace as sentences, by its id; empty: none is kept.
	std::function<std::optional<std::string>(const std::string& trace)> trace{};
	telemetry::Telemetry* telemetry = nullptr; ///< Where askings are counted, or nullptr.
	/// The program as telemetry serves it; with `telemetry`.
	std::function<std::shared_ptr<telemetry::Program>()> served{};
	std::size_t threads = 2;  ///< How many are answered at once.
	std::size_t waiting = 32; ///< The most that wait for their turn; more are refused.
	int looks = 8;            ///< How often the model may look before it answers.
};

/// What an asking is answered: `{"kind": "words" | "command" | "proposal", "message", ...}`, or a refusal.
using Answered = std::variant<json, server::Refusal>;

/// Answers what people ask. Safe to use from any thread; it ends before what it was handed.
class Asking {
public:
	/// Starts its threads. @param program The program that is served, which must be asked (termsOf()).
	/// @param options What it is handed.
	/// @throws std::invalid_argument If the program isn't asked, or something it needs isn't there.
	Asking(std::shared_ptr<const server::Program> program, AskingOptions options);
	/// Refuses those that wait, and waits for those under way.
	~Asking();
	Asking(const Asking&) = delete;
	Asking& operator=(const Asking&) = delete;
	Asking(Asking&&) = delete;
	Asking& operator=(Asking&&) = delete;

	/// Goes on with another program, for what is asked from now on. If it isn't asked, everyone is refused.
	/// @param program It. @throws std::invalid_argument As termsOf().
	void use(std::shared_ptr<const server::Program> program);
	/// Answers later, on one of its threads: it never waits.
	/// @param viewer Who asks. @param question What. @param binding The way it came: `live`.
	/// @param reply Gets the answer, once, on any thread, perhaps before this returns.
	void ask(const server::Viewer& viewer, const Question& question, const std::string& binding,
	         const std::function<void(Answered)>& reply);
	/// Answers, on the caller's thread: it may take as long as the model does.
	/// @param viewer Who asks. @param question What. @param binding The way it came. @return The answer.
	[[nodiscard]] Answered answer(const server::Viewer& viewer, const Question& question, const std::string& binding);
	/// The ledger. @return It.
	[[nodiscard]] Ledger& ledger() const noexcept { return *options_.ledger; }
	/// Takes no more: what waits is refused, and a dialogue under way ends at its next turn.
	void stop();

private:
	/// One that waits.
	struct Waiting {
		server::Viewer viewer;               ///< Who asks.
		Question question;                   ///< What.
		std::string binding;                 ///< The way it came.
		std::function<void(Answered)> reply; ///< Gets the answer.
	};
	/// The program that is served, and what it says of being asked.
	struct Served {
		std::shared_ptr<const server::Program> program; ///< It.
		std::optional<Terms> terms;                     ///< See termsOf().
	};
	/// What is served now. @return It.
	[[nodiscard]] std::shared_ptr<const Served> served() const;
	/// Whether somebody may ask at all. @param served What is served. @param viewer Who. @return Why not, or nothing.
	[[nodiscard]] static std::optional<server::Refusal> refusal(const Served& served, const server::Viewer& viewer);
	/// Answers one that may be asked. @param served What is served. @param viewer Who. @param question What.
	/// @param call What it is counted in. @return The answer.
	Answered answered(const Served& served, const server::Viewer& viewer, const Question& question,
	                  telemetry::Call& call);
	/// What a thread does.
	void work();

	AskingOptions options_;                ///< See AskingOptions.
	mutable std::mutex mutex_;             ///< Guards the members up to the next blank line.
	std::condition_variable left_;         ///< One waits, or it is over.
	std::shared_ptr<const Served> served_; ///< See served().
	std::deque<Waiting> waiting_;          ///< Those that wait, the first to be answered first.
	std::set<std::string> underWay_;       ///< Whose asking waits or is being answered: one each.

	std::atomic<bool> stopping_{false}; ///< See stop().
	std::vector<std::thread> threads_;  ///< They.
};

/// Plays an asking again with the answers the model gave then, against the records as they are now: nothing is counted,
/// kept or proposed. @param asked The asking (Ledger::one()). @param viewer Who asks. @param program The program.
/// @param server See AskingOptions::server. @return The answer.
[[nodiscard]] Answered
playedAgain(const Asked& asked, const server::Viewer& viewer, const std::shared_ptr<const server::Program>& program,
            const std::function<server::Answer(std::function<server::Answer(server::Server&)>)>& server);

} // namespace affresco::ask
