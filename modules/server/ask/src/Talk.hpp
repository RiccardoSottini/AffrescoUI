#pragma once

/// @file
/// One asking, from the person's words to its end: the model looks, as the person who asked, and then answers.

#include "affresco/ask/Asking.hpp"

#include <functional>
#include <string>
#include <variant>

namespace affresco::ask {

/// See the file. One thread uses it.
class Talk {
public:
	/// Begins one. All outlive it. @param program The program. @param terms What it says of being asked.
	/// @param options What it is handed. @param viewer Who answers: the asker, through the agent.
	/// @param stopping Whether the server is stopping.
	Talk(const server::Program& program, const Terms& terms, const AskingOptions& options, const server::Viewer& viewer,
	     const std::atomic<bool>& stopping)
	    : program_(program), terms_(terms), options_(options), viewer_(viewer), stopping_(stopping) {}

	/// Goes through it. @param question What is asked. @param asked Gets what came of it, written to the ledger as it
	/// goes.
	/// @return The answer. @throws ModelFailed If the model gives none.
	Answered through(const Question& question, Asked& asked);

private:
	/// What the model is told first. @param question What is asked.
	void open(const Question& question);
	/// Has the model speak once, within what may be used. @param asked Counted there. @return What it said, or the
	/// refusal.
	std::variant<std::string, server::Refusal> spoken(Asked& asked);
	/// Looks, as the asker. @param look At what. @return What is said back.
	Said looked(const Look& look);
	/// A query's answer. @param look Which. @return What is said back.
	Said records(const Look& look);
	/// Ends. @param ending How the model wants to. @param asked Gets how it ended.
	/// @return The answer, or a sentence that tells the model why it can't end so.
	std::variant<json, std::string> ended(const Ending& ending, Asked& asked);
	/// Ends with a command. @param ending Which. @return See ended().
	[[nodiscard]] std::variant<json, std::string> confirmed(const Ending& ending) const;
	/// Ends with a proposal. @param ending It. @param asked Gets it. @return See ended().
	std::variant<json, std::string> proposed(const Ending& ending, Asked& asked);
	/// Ends with something the app can't do. @param message What the person is told. @param asked Marked so.
	/// @return The answer.
	json wished(std::string message, Asked& asked) const;

	const server::Program& program_;    ///< See the constructor.
	const Terms& terms_;                ///< See the constructor.
	const AskingOptions& options_;      ///< See the constructor.
	const server::Viewer& viewer_;      ///< See the constructor.
	const std::atomic<bool>& stopping_; ///< See the constructor.
	Prompt prompt_;                     ///< What was said so far.
	bool drafted_ = false;              ///< Whether it wanted to propose, and couldn't.
};

} // namespace affresco::ask
