/// @file
/// The tools that read files and run the affrescoui tool (Tools.hpp): only files inside the folders the person put
/// within reach, never any file on the disk.

#include "bridge/Text.hpp"
#include "bridge/Tools.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <random>
#include <stdexcept>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace affresco::mcp {

namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t maxFileBytes = std::uintmax_t{64} << 20U; ///< The longest JSON file read.

/// A folder of this user's own for a run's files, removed with what is in it.
class Scratch {
public:
	/// Makes the folder.
	/// @param purpose A word of its name.
	/// @throws std::runtime_error If it can't be made.
	explicit Scratch(const std::string& purpose) {
		std::random_device random;
		const fs::path parent = fs::temp_directory_path();
		for(int tries = 0; tries < 16; ++tries) {
			folder_ = parent / ("affrescoui-" + purpose + "-" + std::to_string(random()) + std::to_string(random()));
			if(made(folder_)) return;
		}
		throw std::runtime_error("couldn't make a folder in " + parent.string());
	}
	~Scratch() {
		std::error_code error;
		fs::remove_all(folder_, error);
	}
	Scratch(const Scratch&) = delete;
	Scratch& operator=(const Scratch&) = delete;

	/// Writes a JSON file in it.
	/// @param name Its name.
	/// @param value What it holds.
	/// @return Its path.
	/// @throws std::runtime_error If it can't be written.
	[[nodiscard]] std::string write(const std::string& name, const json& value) const {
		const fs::path file = folder_ / name;
		std::ofstream out(file, std::ios::binary);
		out << value.dump(-1, ' ', false, json::error_handler_t::replace);
		out.close();
		if(!out) throw std::runtime_error("couldn't write " + file.string());
		return file.string();
	}
	/// Gives the path of a file in it.
	/// @param name Its name.
	/// @return It.
	[[nodiscard]] fs::path file(const std::string& name) const { return folder_ / name; }

private:
	/// Makes a folder only this user may enter.
	/// @param folder The folder.
	/// @return Whether it was made: false if something is there.
	static bool made(const fs::path& folder) {
#ifdef _WIN32
		std::error_code error;
		return fs::create_directory(folder, error);
#else
		return ::mkdir(folder.c_str(), 0700) == 0;
#endif
	}

	fs::path folder_; ///< The folder.
};

/// Reads a JSON file.
/// @param file The file.
/// @return What it holds.
/// @throws std::runtime_error If it can't be read or is too long.
json readJson(const fs::path& file) {
	std::error_code error;
	const std::uintmax_t size = fs::file_size(file, error);
	std::ifstream in(file, std::ios::binary);
	if(error || !in) throw std::runtime_error("couldn't read " + file.string());
	if(size > maxFileBytes) throw std::runtime_error(file.string() + " is too long");
	std::string text(static_cast<std::size_t>(size), '\0');
	in.read(text.data(), static_cast<std::streamsize>(size));
	text.resize(static_cast<std::size_t>(in.gcount()));
	return parseUntrusted(text);
}

/// Resolves a path a call names, its links too, relative to the repository when it doesn't exist as given.
/// @param options The folders within reach.
/// @param given The path.
/// @return It, or nothing when it isn't inside one of the folders.
std::optional<fs::path> confined(const BridgeOptions& options, const std::string& given) {
	std::error_code error;
	fs::path path = fs::path(given);
	if(!path.is_absolute() && !fs::exists(path, error)) path = options.repository / path;
	path = fs::weakly_canonical(fs::absolute(path, error), error);
	if(error) return std::nullopt;
	for(const fs::path& folder : options.roots) {
		fs::path root = fs::weakly_canonical(fs::absolute(folder, error), error);
		if(error || root.empty()) continue;
		if(!root.has_filename()) root = root.parent_path(); // "/tmp/" is "/tmp"
		if(std::ranges::mismatch(root, path).in1 == root.end()) return path;
	}
	return std::nullopt;
}

/// Makes the answer for a path out of reach.
/// @param argument The argument that names it.
/// @return The answer.
Answer outside(std::string_view argument) {
	return {.content = "error: " + std::string(argument) +
	                   ": must be inside the repository, the working folder or a --root folder",
	        .failed = true};
}

/// Tells whether a path is a screen file's, in JSON or in Lisp.
/// @param path The path.
/// @return Whether it is.
bool isScreen(const fs::path& path) {
	const std::string name = path.string();
	return name.ends_with(".screen.json") || name.ends_with(".screen.lisp");
}

/// Takes the white space off both ends of a text.
/// @param text The text.
/// @return It.
std::string trimmed(const std::string& text) {
	constexpr std::string_view blank = " \t\r\n\f\v";
	const std::size_t first = text.find_first_not_of(blank);
	return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(blank) + 1 - first);
}

/// Makes the answer for a run of the affrescoui tool that failed: what it printed, else that it failed.
/// @param run The run.
/// @param command Its command, for example "test".
/// @return The answer.
Answer toolFailure(const ToolRun& run, const std::string& command) {
	const std::string said = trimmed(run.errors.empty() ? run.output : run.errors);
	return {.content = "error: " + (said.empty() ? "affrescoui " + command + " failed" : said), .failed = true};
}

/// Runs the affrescoui tool.
/// @param bench What the tools share.
/// @param call The call it runs for: cancelling it ends the tool.
/// @param arguments The tool's arguments.
/// @param longest The longest it may take.
/// @return The run.
ToolRun run(const Workbench& bench, const Request& call, const std::vector<std::string>& arguments,
            std::chrono::seconds longest) {
	return bench.options.tool(arguments, longest, [&call] { return call.cancelled(); });
}

/// Gives the document scenarios play on: main as the host has it now, or with an open proposal applied.
/// @param bench What the tools share.
/// @param arguments The call's arguments.
/// @return The document, and what to call it.
/// @throws std::runtime_error If the proposal can't be read.
std::pair<json, std::string> checkedDocument(Workbench& bench, const json& arguments) {
	const json reply = bench.ask({{"type", "getDocument"}}); // a program's source: its proposals' patches are on it
	const json& document = sourceOf(reply);
	if(!arguments.contains("proposal")) return {document, "main at revision " + plain(member(reply, "revision"))};
	const std::string name = "proposal " + plain(arguments["proposal"]);
	const json diff = bench.ask({{"type", "diff"}, {"proposal", arguments["proposal"]}});
	if(textMember(diff, "type") != "diff") {
		const json& error = member(diff, "error");
		throw std::runtime_error(name + ": " + plain(truthy(error) ? error : member(diff, "message")));
	}
	const json& patch = member(diff, "patch");
	return {patch.is_array() ? document.patch(patch) : document, name};
}

/// Makes the scenarios file of the agent's own scenarios, on the screen a shipped file plays on: its folder holds the
/// fonts and includes.
/// @param shipped The shipped file's content.
/// @param folder The folder it is in.
/// @param scenarios The agent's.
/// @return The file's content.
json ownScenarios(const json& shipped, const fs::path& folder, const json& scenarios) {
	const std::string screens = shipped.contains("screens") ? plain(shipped["screens"]) : ".";
	json own = {{"format", "affrescoui-scenarios"},
	            {"version", 2},
	            {"screens", (folder / screens).lexically_normal().string()},
	            {"scenarios", scenarios}};
	if(shipped.contains("screen")) own["screen"] = shipped["screen"];
	return own;
}

/// Proves a feature from another app on the running document, and with @p install proposes the install revision the
/// proof made.
/// @param bench What the tools share.
/// @param call The call.
/// @param install Whether to propose it.
/// @return The answer.
Answer compose(Workbench& bench, const Request& call, bool install) {
	const json& arguments = call.arguments();
	const auto place = [&](const char* key) {
		return confined(bench.options, arguments.contains(key) ? plain(arguments[key]) : "");
	};
	const std::optional<fs::path> screen = place("screen");
	const std::optional<fs::path> feature = place("feature");
	if(!screen || !feature) return outside(screen ? "feature" : "screen");
	if(!isScreen(*screen))
		return {.content = "error: screen: expected the running app's *.screen.json or *.screen.lisp file",
		        .failed = true};
	const json reply = bench.ask({{"type", "getDocument"}});
	const Scratch scratch("compose");
	const fs::path revision = scratch.file("install.json");
	// A program's source: the proof builds what it needs from it
	std::vector<std::string> command{"check",          "--compose",
	                                 screen->string(), feature->string(),
	                                 "--document",     scratch.write("document.json", sourceOf(reply)),
	                                 "--base",         textMember(member(reply, "head"), "id"),
	                                 "--revision",     revision.string()};
	if(const json& adapter = member(arguments, "adapter"); adapter.is_object()) {
		command.emplace_back("--adapter");
		command.push_back(scratch.write("adapter.json", adapter));
	}
	const ToolRun proof = run(bench, call, command, std::chrono::seconds(300));
	const std::string reasons = trimmed(proof.output);
	if((proof.status != 0 && proof.status != 1) || reasons.empty()) return toolFailure(proof, "check");
	if(!install || proof.status != 0) return {.content = reasons, .failed = proof.status != 0};
	json message = {{"type", "revision"}};
	const json given = readJson(revision);
	for(const auto& [key, value] : given.items())
		if(key != "author") message[key] = value; // the host names the author: this connection
	const Answer outcome = describe(bench.ask(std::move(message)));
	return {.content = reasons + "\n" + outcome.content.get<std::string>(), .failed = outcome.failed};
}

} // namespace

Answer runScenarios(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	const std::optional<fs::path> file = confined(bench.options, plain(arguments.value("file", json(""))));
	if(!file) return outside("file");
	const std::string name = file->filename().string();
	if(!name.ends_with(".scenario.lisp") && !name.ends_with(".scenarios.json")) // no other file: the tool's errors
		return {.content = "error: file: expected a *.scenario.lisp or *.scenarios.json file", // would quote it
		        .failed = true};
	json shipped = json::object();
	if(arguments.contains("scenarios")) { // the file's screen, which the agent's own are played on
		const ToolRun read = run(bench, call, {"convert", file->string(), "--to", "json"}, std::chrono::seconds(60));
		if(read.status != 0) return toolFailure(read, "convert");
		shipped = parseUntrusted(read.output);
	}
	const auto [document, shown] = checkedDocument(bench, arguments);
	const Scratch scratch("scenarios");
	std::vector<std::string> command{"test", "--json", "--document", scratch.write("screen.json", document)};
	command.push_back(
	    arguments.contains("scenarios")
	        ? scratch.write("own.scenarios.json", ownScenarios(shipped, file->parent_path(), arguments["scenarios"]))
			: file->string());
	if(const json& only = member(arguments, "only"); truthy(only)) {
		command.emplace_back("--only");
		command.push_back(plain(only));
	}
	const ToolRun played = run(bench, call, command, std::chrono::seconds(300));
	const std::string output = trimmed(played.output);
	if((played.status != 0 && played.status != 1) || output.empty()) return toolFailure(played, "test");
	const std::size_t line = output.rfind('\n');
	const std::string report = line == std::string::npos ? output : output.substr(line + 1);
	return {.content = scenariosReport(parseUntrusted(report), shown), .failed = false};
}

Answer getContributions(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	const std::optional<fs::path> screen = confined(bench.options, plain(arguments.value("file", json(""))));
	if(!screen) return outside("file");
	if(!isScreen(*screen))
		return {.content = "error: file: expected a *.screen.json or *.screen.lisp file", .failed = true};
	const Scratch scratch("contributions");
	std::vector<std::string> command{"contributions", screen->string()};
	if(truthy(member(arguments, "running"))) {
		command.emplace_back("--document");
		command.push_back(scratch.write("running.json", sourceOf(bench.ask({{"type", "getDocument"}}))));
	}
	const ToolRun listed = run(bench, call, command, std::chrono::seconds(60));
	if(listed.status != 0) return toolFailure(listed, "contributions");
	return {.content = trimmed(listed.output), .failed = false};
}

Answer checkComposition(Workbench& bench, const Request& call) { return compose(bench, call, false); }

Answer installFeature(Workbench& bench, const Request& call) { return compose(bench, call, true); }

} // namespace affresco::mcp
