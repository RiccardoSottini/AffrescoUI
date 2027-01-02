#pragma once

/// @file
/// A server program over the Model Context Protocol (README.md, RFC 0009 section 6.3), on its streamable HTTP
/// transport: what a role may ask are tools and resources, what it may do are tools, and there is no tool to decide.

#include <affresco/core/Json.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/server/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace affresco::agents {

/// Who sent a request.
struct Caller {
	server::Viewer viewer{}; ///< Who; nobody when its id is "".
	/// What the sign-in is: its grant, its session and its roles. A conversation goes on only with the same.
	std::string session{};
};

/// A verb of another package (`ask`, `propose`): it is given who asks and the message, and answers later, once, from
/// any thread, with a message of the live binding (`{"type": "answer", ...}`, `{"type": "refused", ...}`).
using Verb =
    std::function<void(const server::Viewer& viewer, const json& message, std::function<void(const json& said)> reply)>;

/// What bounds the binding.
struct Limits {
	std::size_t conversations = 512;                   ///< Those open at once.
	std::size_t conversationsEach = 8;                 ///< Those of one sign-in: with one more, its oldest ends.
	/// Those of one person, however often they and their agents sign in: with one more, the oldest ends of the grant
	/// that has the most of them.
	std::size_t conversationsOfOne = 16;
	std::int64_t idleMs = std::int64_t{30} * 60'000;   ///< One nobody uses or listens to ends after so long.
	std::size_t calls = 8;                             ///< Calls of one conversation answered at once.
	std::size_t messageBytes = std::size_t{64} << 10U; ///< The longest message.
};

/// What the binding is handed. Its functions are called on the listener's threads, several at once.
struct AgentsOptions {
	/// Asks the running server something, where it lives, and waits for the answer.
	std::function<server::Answer(std::function<server::Answer(server::Server&)> question)> ask{};
	/// Leaves something to do with the running server, and doesn't wait. @returns false if it never will be done.
	std::function<bool(std::function<void(server::Server&)> job)> post{};
	/// Says who sent a request, by its `authorization` header; a refusal for a sign-in that is wrong or over.
	std::function<std::variant<Caller, server::Refusal>(const http::Call& call)> signIn{};
	/// Told that a conversation of a sign-in begins, with what ends it (which may be called at any time, from any
	/// thread); gives what to call once it has ended. Empty: nobody ends one from outside.
	std::function<std::function<void()>(const std::string& session, std::function<void()> end)> begins{};
	Verb asked{};    ///< Answers what is asked in words; empty: there is no tool `ask`.
	Verb proposed{}; ///< Takes a change of the app; empty: there is no tool `propose`.
	/// The `program` of a version of the app, by its commit; empty: there is no tool `changed`.
	std::function<std::optional<json>(const std::string& commit)> programAt{};
	/// A trace as sentences, by its id; empty: there is no tool `trace`.
	std::function<std::optional<std::string>(const std::string& trace)> trace{};
	/// Told what an agent asks for, as a contract names it (`queries.menu`); may be empty.
	std::function<void(const server::Viewer& viewer, const std::string& item)> used{};
	std::function<std::int64_t()> clock{}; ///< The time, in ms since 1970; empty for the computer's.
	std::string version = "1";             ///< The server's version, for its clients.
	Limits limits{};                       ///< See Limits.
};

/// The conversations of a server's agents. Safe to use from any thread, but use() isn't called twice at once.
class Agents {
public:
	/// Starts with none. @param program The program that the server runs. @param options What it is handed: `ask`,
	/// `post` and `signIn` at least.
	Agents(std::shared_ptr<const server::Program> program, AgentsOptions options);
	/// Ends every conversation. Whatever the options reach is still there.
	~Agents();
	Agents(const Agents&) = delete;
	Agents& operator=(const Agents&) = delete;
	Agents(Agents&&) = delete;
	Agents& operator=(Agents&&) = delete;

	/// Answers a request of any method that addTo() adds. @param call It. @return The answer.
	[[nodiscard]] http::Answer answer(const http::Call& call);
	/// Goes on with another program: each conversation keeps its place and is told that its lists changed. It asks the
	/// server nothing. @param program The program.
	void use(std::shared_ptr<const server::Program> program);
	/// Ends the conversations nobody uses. Now and then.
	void tidy();
	/// Ends every conversation, and begins none any more.
	void stop();
	/// How many conversations are open. @return The number.
	[[nodiscard]] std::size_t open() const;

private:
	struct Impl;                 ///< The conversations, and what each role is offered.
	std::shared_ptr<Impl> impl_; ///< See Impl.
};

/// Adds the binding's routes to a listener's: `POST` (a message), `GET` (what the server tells) and `DELETE` (the end)
/// at one path. A page of another website reaches it only if the listener names that site, and no cookie signs one in.
/// @param router The routes. @param path Where. @param agents Who answers. @param bodyBytes The longest message.
void addTo(http::Router& router, const std::string& path, std::shared_ptr<Agents> agents, std::size_t bodyBytes);

} // namespace affresco::agents
