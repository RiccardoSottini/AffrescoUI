#pragma once

/// @file
/// What the tools of the binding reach: the running server, as one viewer, and the program it runs.

#include "affresco/agents/Agents.hpp"

#include <affresco/mcp/Server.hpp>

#include <memory>
#include <mutex>
#include <string>

namespace affresco::agents {

/// Who a conversation is with: what its tools are told of it.
struct Whom {
	server::Viewer viewer;  ///< Who, always with an agent.
	std::string connection; ///< The conversation's name for the server's watches.
	/// The key of the run a message asks for: the same message sent again is the same run. Set before each is read, and
	/// used only while it is.
	std::string key{};
};

/// The way to the server.
class Reach {
public:
	/// It. @param program The program that runs. @param options What the binding was handed.
	Reach(std::shared_ptr<const server::Program> program, AgentsOptions options)
	    : options(std::move(options)), program_(std::move(program)) {}

	/// The program that runs. @return It.
	[[nodiscard]] std::shared_ptr<const server::Program> program() const {
		const std::scoped_lock lock(mutex_);
		return program_;
	}
	/// Goes on with another. @param program It.
	void use(std::shared_ptr<const server::Program> program) {
		const std::scoped_lock lock(mutex_);
		program_ = std::move(program);
	}
	/// Reads a query or runs a command, and waits. @param whom For whom. @param verb Which of the two.
	/// @param name Its name. @param with Its arguments. @return The answer.
	[[nodiscard]] server::Answer call(const Whom& whom, server::Verb verb, const std::string& name,
	                                  const json& with) const;
	/// Takes back what a run did, and waits. @param whom For whom. @param token What the run gave. @return The answer.
	[[nodiscard]] server::Answer undo(const Whom& whom, const std::string& token) const;

	const AgentsOptions options; ///< What the binding was handed.

private:
	mutable std::mutex mutex_;                       ///< Guards program_.
	std::shared_ptr<const server::Program> program_; ///< What runs.
};

/// Who a call is for. @param call It. @return Them.
[[nodiscard]] const Whom& whomOf(const mcp::Request& call);
/// A value as a tool gives it: under `data`, with a note that says what it is. A record's text can't end it.
/// @param value The value. @return `{"note", "data"}`.
[[nodiscard]] json marked(json value);
/// What a tool answers with. @param answer What the server said.
/// @return The result: the value marked as data, with its version and what takes it back, or the refusal, marked as a
/// failure.
[[nodiscard]] json resultOf(const server::Answer& answer);
/// A refusal as a tool's result. @param refusal It. @return The result.
[[nodiscard]] json refusedResult(const server::Refusal& refusal);

} // namespace affresco::agents
