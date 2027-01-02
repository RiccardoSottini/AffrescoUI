#pragma once

/// @file
/// The bridge between an agent and a running app: a Model Context Protocol server whose tools read the app's screen,
/// propose changes to it and use it, over the socket the host listens on for agents (SCREEN_FORMAT.md, "Peers and the
/// live protocol"). `affrescoui mcp` is this over stdio.

#include "affresco/mcp/Server.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/core/Json.hpp>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::mcp {

/// What a run of the affrescoui command-line tool gave.
struct ToolRun {
	int status = -1;    ///< Its exit code.
	std::string output; ///< What it printed on stdout.
	std::string errors; ///< What it printed on stderr.
};

/// How a bridge reaches its app, and what it uses besides it.
struct BridgeOptions {
	std::filesystem::path socketFolder;       ///< Where the host listens (its `agent.sock`).
	std::string version;                      ///< The server's version, for the client.
	std::filesystem::path repository;         ///< Where a path that isn't found from here is looked for.
	std::vector<std::filesystem::path> roots; ///< The folders whose files the tools read, and no other.
	std::function<std::string()> guide;       ///< Gives the format guide (SCREEN_FORMAT.md).
	/// Runs the affrescoui tool: its arguments, the longest it may take, and what says to stop it. Throws if it can't
	/// be run or took too long.
	std::function<ToolRun(const std::vector<std::string>&, std::chrono::seconds, const std::function<bool()>&)> tool;
	std::string launchName = {};                ///< The program `launch` starts, for the log.
	std::function<void()> launch = {};          ///< Starts a host when none listens; may throw. Empty for none.
	std::function<void(std::string_view)> log;  ///< Writes a line of the log.
	std::optional<int> outlineMap = {};         ///< The most characters of a first outline, cut to a map; or none.
	std::optional<int> sourceDepth = {};        ///< The levels of a node get_source writes; all by default.
	std::chrono::milliseconds timeout{10000};   ///< The longest wait for the host's answer.
	/// Connects to the host in place of its socket, delivering through the executor. Throws if it can't.
	std::function<std::unique_ptr<Channel>(Executor&)> connect = {};
};

/// Gives what the bridge offers, as data: `instructions`, `prompts` and `tools` with their JSON Schemas (tools.json).
/// @return It.
[[nodiscard]] const json& bridgeDefinitions();

/// One agent's connection to a running app. A call that waits runs on a thread of its own.
class Bridge {
public:
	/// Makes the bridge; it connects to the app when the client is ready, or at the first call.
	/// @param options How to reach the app.
	/// @param send Sends a message to the client.
	Bridge(BridgeOptions options, Session::Send send);
	/// Cancels the calls still running and waits for their threads.
	~Bridge();
	Bridge(const Bridge&) = delete;
	Bridge& operator=(const Bridge&) = delete;

	/// Reads one message of the client's (Session::receive()).
	/// @param message The message: untrusted.
	void receive(std::string_view message);

	/// Waits until no call is running.
	/// @param longest The longest wait.
	/// @return Whether none is.
	bool settle(std::chrono::milliseconds longest);

private:
	struct Impl;                 ///< The link, the requests waiting, and the server.
	std::unique_ptr<Impl> impl_; ///< The link, the requests waiting, and the server.
};

} // namespace affresco::mcp
