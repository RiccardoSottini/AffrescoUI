/// @file
/// `affrescoui mcp`: the Model Context Protocol over stdin and stdout, for an agent that works on a running app
/// (modules/shared/mcp). It stays until the client closes stdin.

#include "Assets.hpp" // programFile()
#include "Cli.hpp"

#include <affresco/Screen.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/core/Portable.hpp>
#include <affresco/mcp/Bridge.hpp>
#include <affresco/mcp/Stdio.hpp>
#include <affresco/services/Grants.hpp> // findProgram()
#include <affresco/services/Program.hpp>

#include <charconv>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifndef AFFRESCOUI_VERSION
/// The version, as the build sets it; "unknown" when it doesn't.
#define AFFRESCOUI_VERSION "unknown"
#endif

namespace affresco::cli {

/// Gives SCREEN_FORMAT.md, built in (Embed.cmake).
/// @return Its text.
std::string_view embeddedFormatGuide();

namespace {

namespace fs = std::filesystem;

constexpr std::size_t maxToolOutput = std::size_t{64} << 20U; ///< The most a run of the tool may print.

/// The command line.
struct McpOptions {
	fs::path socketFolder = Screen::defaultSocketDirectory(); ///< Where the host listens.
	std::vector<fs::path> roots;                              ///< More folders whose files the tools read.
	std::vector<std::string> launch;                          ///< What starts a host: a program and its arguments.
	fs::path guide;                                           ///< The format guide, in place of the one built in.
	std::optional<int> outlineMap;                            ///< The most characters of a first outline.
	std::optional<int> sourceDepth;                           ///< The levels of a node get_source writes.
};

/// Reads a whole number.
/// @param option The option it is for.
/// @param text The text.
/// @return It.
/// @throws UsageError If it isn't one from 0 up.
int numberOf(std::string_view option, std::string_view text) {
	int number = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
	if(error != std::errc() || end != text.data() + text.size() || number < 0)
		throw UsageError(std::string(option) + ": expected a whole number, not '" + std::string(text) + "'");
	return number;
}

/// Reads the command line. The program to launch and each of its arguments come one per option, never split from a
/// command line, so no shell or parser decides what runs.
/// @param args The arguments.
/// @return The options.
/// @throws UsageError If one is unknown, misses its value, or is an argument without a program.
McpOptions optionsOf(std::span<const std::string_view> args) {
	McpOptions options;
	for(std::size_t i = 0; i < args.size(); i += 2) {
		const std::string_view option = args[i];
		if(i + 1 == args.size()) throw UsageError("'" + std::string(option) + "' is unknown or misses its value");
		const std::string value(args[i + 1]);
		if(option == "--socket") options.socketFolder = value;
		else if(option == "--root") options.roots.emplace_back(value);
		else if(option == "--launch") {
			if(options.launch.empty()) options.launch.emplace_back();
			options.launch.front() = value;
		} else if(option == "--launch-arg") {
			if(options.launch.empty()) throw UsageError("--launch-arg: give the program first, with --launch");
			options.launch.push_back(value);
		} else if(option == "--guide") options.guide = value;
		else if(option == "--outline-map") options.outlineMap = numberOf(option, value);
		else if(option == "--source-depth") options.sourceDepth = numberOf(option, value);
		else throw UsageError("unknown option '" + std::string(option) + "'");
	}
	return options;
}

/// Finds the checkout this program was built in, or the folder of the release it is in: relative paths a call gives
/// are looked for there too, and its files are within reach.
/// @return The folder, or empty when it is in neither (an installed program).
fs::path repositoryFolder() {
	std::error_code error;
	fs::path own = programFile().parent_path();
	if(own.empty()) return {};
	if(fs::exists(own / "assets" / "SCREEN_FORMAT.md", error)) return own;
	fs::path folder = own;
	for(int up = 0; up < 4 && folder != folder.parent_path(); ++up, folder = folder.parent_path())
		if(fs::exists(folder / "SCREEN_FORMAT.md", error) && fs::exists(folder / "examples", error)) return folder;
	return {};
}

/// Finds the affrescoui tool the calls run: $AFFRESCOUI_CLI, else this program.
/// @return Its path.
/// @throws std::runtime_error If it isn't found.
fs::path toolProgram() {
	std::error_code error;
	const std::optional<std::string> named = environmentVariable("AFFRESCOUI_CLI");
	fs::path program = named && !named->empty() ? fs::path(*named) : programFile();
	if(!fs::is_regular_file(program, error)) program = services::findProgram("affrescoui");
	if(program.empty())
		throw std::runtime_error("the affrescoui tool isn't found: build it (cmake --build build), put it on the PATH, "
		                         "or set AFFRESCOUI_CLI");
	return fs::absolute(program, error);
}

/// Runs the affrescoui tool.
/// @param arguments Its arguments.
/// @param longest The longest it may take.
/// @param stopped Says when to end it.
/// @return What it gave.
/// @throws std::runtime_error If it can't be run or takes too long.
mcp::ToolRun runTool(const std::vector<std::string>& arguments, std::chrono::seconds longest,
                     const std::function<bool()>& stopped) {
	std::random_device random;
	const fs::path errors =
	    fs::temp_directory_path() / ("affrescoui-errors-" + std::to_string(random()) + std::to_string(random()));
	const services::ProgramRun run = services::runProgram({.program = toolProgram(),
	                                                       .arguments = arguments,
	                                                       .directory = {},
	                                                       .environment = std::nullopt,
	                                                       .errors = errors,
	                                                       .quiet = false},
	                                                      "", longest, stopped, maxToolOutput);
	mcp::ToolRun result{.status = run.status, .output = run.output, .errors = ""};
	std::error_code error;
	if(fs::exists(errors, error)) result.errors = readFile(errors);
	fs::remove(errors, error);
	const std::string name = "affrescoui " + (arguments.empty() ? "" : arguments.front());
	using End = services::ProgramRun::End;
	if(run.end == End::NotStarted) throw std::runtime_error("couldn't start " + name);
	if(run.end == End::TimedOut)
		throw std::runtime_error(name + " took longer than " + std::to_string(longest.count()) + " seconds");
	if(run.end != End::Exited) throw std::runtime_error(name + " was ended");
	return result;
}

/// Starts a host that outlives this program. Its standard output goes nowhere: this program's is the client's.
/// @param command The program and its arguments.
/// @throws std::runtime_error If it can't be started.
void launchHost(const std::vector<std::string>& command) {
	const std::string& name = command.front();
	const fs::path given(name);
	std::error_code error;
	const fs::path program = given.has_parent_path() ? fs::absolute(given, error) : services::findProgram(name);
	if(program.empty()) throw std::runtime_error("couldn't start " + name + ": no such program");
	try {
		static_cast<void>(services::startDetached({.program = program,
		                                           .arguments = {command.begin() + 1, command.end()},
		                                           .directory = {},
		                                           .environment = std::nullopt,
		                                           .errors = {},
		                                           .quiet = true}));
	} catch(const std::exception& failure) {
		throw std::runtime_error("couldn't start " + name + ": " + failure.what());
	}
}

/// Writes a line of the log. Its text is kept on its line by the bridge.
/// @param line The line.
void logLine(std::string_view line) {
	static std::mutex whole;
	const std::scoped_lock lock(whole);
	std::cerr << "[affrescoui-mcp] " << line << '\n' << std::flush;
}

/// `mcp`: the Model Context Protocol over stdin and stdout, for an agent that works on a running app
/// (commands/McpCommand.cpp).
/// @param args The arguments.
/// @return How it ended, once the client closed stdin.
Exit serveMcp(std::span<const std::string_view> args) {
	const McpOptions options = optionsOf(args);
	setLogSink([](LogLevel, std::string_view message) { logLine(message); }); // stdout is the client's
	std::error_code error;
	const fs::path repository = repositoryFolder();
	std::vector<fs::path> roots{fs::current_path(error)};
	if(!repository.empty()) roots.push_back(repository);
	roots.insert(roots.end(), options.roots.begin(), options.roots.end());
	std::string guide = options.guide.empty() ? std::string(embeddedFormatGuide()) : readFile(options.guide);

	mcp::Stdio stdio;
	mcp::Bridge bridge(
	    {.socketFolder = options.socketFolder,
		 .version = AFFRESCOUI_VERSION,
		 .repository = repository,
		 .roots = std::move(roots),
		 .guide = [guide = std::move(guide)] { return guide; },
		 .tool = runTool,
		 .launchName = options.launch.empty() ? "" : options.launch.front(),
		 .launch = options.launch.empty() ? std::function<void()>() : [&options] { launchHost(options.launch); },
		 .log = logLine,
		 .outlineMap = options.outlineMap,
		 .sourceDepth = options.sourceDepth,
		 .timeout = std::chrono::seconds(10),
		 .connect = {}},
	    stdio.sender());
	logLine("ready; the host is expected at " + (options.socketFolder / "agent.sock").string());
	stdio.run([&bridge](std::string_view message) { bridge.receive(message); });
	bridge.settle(std::chrono::seconds(1)); // the answers on their way, for a client that sent its requests and left
	return Exit::Success;
}

} // namespace

Command mcpCommand() {
	return {"mcp",
	        "[--socket DIR] [--root DIR]... [--launch PROGRAM [--launch-arg ARG]...] [--guide FILE] [--outline-map N] "
	        "[--source-depth N]",
	        "Connect an AI agent to a running app: the Model Context Protocol over standard input and output",
	        serveMcp};
}

} // namespace affresco::cli
