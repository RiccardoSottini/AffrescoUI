#pragma once

/// @file
/// What the commands of the `affrescoui` tool share: exit codes, arguments, files, and the commands.

#include <affresco/core/Json.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Screen;
}

namespace affresco::cli {

/// How a command ends (tools/affrescoui/README.md, "Exit codes").
enum class Exit {
	Success = 0,  ///< Done; for check and fmt --check, nothing to report.
	Problems = 1, ///< The file has problems: check found some, fmt --check would change it, import was refused.
	Usage = 2,    ///< The command line is wrong.
	Failure = 3   ///< It couldn't be done: a file can't be read or written, no window, a damaged history.
};

/// A command line that is wrong: the tool prints the message and the command's usage, and exits with Usage.
class UsageError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// A file a command can't work on as it is (it isn't written right): the tool prints the message and exits with
/// Problems.
class FileProblem : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// A command line, read against the options a command takes.
class Arguments {
public:
	/// Reads a command line.
	/// @param args What follows the command's name.
	/// @param valued The options that take a value ("--scale", "-o").
	/// @param flags The options that don't ("--json", "--check").
	/// @throws UsageError If an option is unknown or misses its value.
	Arguments(std::span<const std::string_view> args, std::span<const std::string_view> valued,
	          std::span<const std::string_view> flags);

	/// The arguments that aren't options, in order.
	/// @return Them.
	[[nodiscard]] const std::vector<std::string>& positional() const noexcept { return positional_; }

	/// An option's value.
	/// @param name The option.
	/// @return Its value, or std::nullopt if it wasn't given.
	[[nodiscard]] std::optional<std::string> value(std::string_view name) const;

	/// Tells whether a flag was given.
	/// @param name The flag.
	/// @return true if it was.
	[[nodiscard]] bool flag(std::string_view name) const;

	/// The one file a command works on.
	/// @return It.
	/// @throws UsageError If there isn't exactly one positional argument.
	[[nodiscard]] std::filesystem::path file() const;

private:
	std::vector<std::string> positional_;                    ///< Arguments that aren't options.
	std::map<std::string, std::string, std::less<>> values_; ///< Options and their values; flags have "".
};

/// Reads a whole file.
/// @param path The file.
/// @return Its bytes.
/// @throws std::runtime_error If it can't be read.
[[nodiscard]] std::string readFile(const std::filesystem::path& path);

/// Writes a whole file, replacing it.
/// @param path The file.
/// @param content Its bytes.
/// @throws std::runtime_error If it can't be written.
void writeFile(const std::filesystem::path& path, std::string_view content);

/// Writes a document in the notation its file's name says, laid out as `fmt` lays it out; Lisp keeps the comment its
/// text until now starts with.
/// @param path The file.
/// @param document The document.
/// @param before Its text until now.
/// @throws std::runtime_error If it can't be written.
void writeDocument(const std::filesystem::path& path, const json& document, std::string_view before);

/// Registers the application types of the example apps (the Forge template's "code"), when the tool is built
/// with the examples, and makes other unknown types plain panels, as affrescoui_launcher does.
/// @param screen The screen.
void registerApplicationTypes(Screen& screen);

/// A command of the tool.
struct Command {
	std::string_view name;                          ///< What is typed: "check".
	std::string_view usage;                         ///< Its arguments: "<file> [--json]".
	std::string_view summary;                       ///< One line on what it does.
	Exit (*run)(std::span<const std::string_view>); ///< Runs it with what follows its name.
};

/// Every command, in the order help lists them.
/// @return Them.
[[nodiscard]] std::span<const Command> commands();

/// The command `run` (commands/WindowCommands.cpp).
/// @return It.
[[nodiscard]] Command runCommand();

/// The command `check` (commands/CheckCommand.cpp).
/// @return It.
[[nodiscard]] Command checkCommand();

/// `check --compose`: proves that a feature from another app fits a screen, through an adapter or directly
/// (ComposeCommand.cpp), and prints the proof's reasons.
/// @param args The arguments.
/// @param prepare Registers the host's natives on each screen its scenarios play on.
/// @return How it ended: Success if proven.
Exit checkComposition(std::span<const std::string_view> args, const std::function<void(Screen&)>& prepare);

/// The command `contributions` (ComposeCommand.cpp).
/// @return It.
[[nodiscard]] Command contributionsCommand();

/// The command `test` (commands/TestCommand.cpp).
/// @return It.
[[nodiscard]] Command testCommand();

/// The command `policy` (commands/PolicyCommand.cpp).
/// @return It.
[[nodiscard]] Command policyCommand();

/// The command `strings` (commands/StringsCommand.cpp).
/// @return It.
[[nodiscard]] Command stringsCommand();

/// What `strings check` finds in a screen that asks for it ("strings.required"), for `check`.
/// @param file The screen.
/// @return One line per problem; none if it doesn't ask.
[[nodiscard]] std::vector<std::string> requiredStringsProblems(const std::filesystem::path& file);

/// `render --html`: a screen's first frame as one HTML file, without a display.
/// @param args Its arguments.
/// @return Success once it is written.
Exit renderPage(std::span<const std::string_view> args);

/// The command `site` (commands/SiteCommand.cpp).
/// @return It.
[[nodiscard]] Command siteCommand();

/// The command `serve` (commands/ServeCommands.cpp).
/// @return It.
[[nodiscard]] Command serveCommand();

/// The command `grant` (commands/ServeCommands.cpp).
/// @return It.
[[nodiscard]] Command grantCommand();

/// The command `key` (commands/ServeCommands.cpp).
/// @return It.
[[nodiscard]] Command keyCommand();

/// The command `trace` (commands/ServeCommands.cpp).
/// @return It.
[[nodiscard]] Command traceCommand();

/// The command `conform` (commands/ConformCommand.cpp).
/// @return It.
[[nodiscard]] Command conformCommand();

/// The command `contract` (commands/ContractCommand.cpp).
/// @return It.
[[nodiscard]] Command contractCommand();

/// The command `map` (commands/InfrastructureCommands.cpp).
/// @return It.
[[nodiscard]] Command mapCommand();

/// The command `infrastructure` (commands/InfrastructureCommands.cpp).
/// @return It.
[[nodiscard]] Command infrastructureCommand();

/// `check --html`: the parts of a screen, or of an app, that a web page shows simplified or only draws, a line each with
/// its address. They are what a page costs, not problems of the app.
/// @param args Its arguments.
/// @return Success.
Exit checkPage(std::span<const std::string_view> args);

/// The command `render` (commands/WindowCommands.cpp).
/// @return It.
[[nodiscard]] Command renderCommand();

/// The command `fmt` (commands/FormatCommands.cpp).
/// @return It.
[[nodiscard]] Command fmtCommand();

/// What `affrescoui run` does for a Lisp file it doesn't show: prints the tree it builds, for a program (which
/// has no window before the language is connected to apps) or with `--print`.
/// @param file The file.
/// @param print `--print` was given.
/// @return How it ended, or std::nullopt if the file is to be shown as any screen is.
/// @throws FileProblem If it can't be built, naming the place.
std::optional<Exit> runLisp(const std::filesystem::path& file, bool print);

/// The command `repl` (commands/LispCommands.cpp).
/// @return It.
[[nodiscard]] Command replCommand();

/// The command `export` (commands/HistoryCommands.cpp).
/// @return It.
[[nodiscard]] Command exportCommand();

/// `import`: applies a change set to a screen's history on disk.
/// @param args The arguments.
/// @return How it ended.
Exit importChanges(std::span<const std::string_view> args);

/// The command `import` (commands/ImportCommand.cpp).
/// @return It.
[[nodiscard]] Command importCommand();

/// The command `reference` (commands/ReferenceCommand.cpp).
/// @return It.
[[nodiscard]] Command referenceCommand();

/// The command `sign` (commands/SignCommand.cpp).
/// @return It.
[[nodiscard]] Command signCommand();

/// The command `pack` (commands/PackageCommands.cpp).
/// @return It.
[[nodiscard]] Command packCommand();

/// The command `inspect` (commands/PackageCommands.cpp).
/// @return It.
[[nodiscard]] Command inspectCommand();

/// The command `install` (commands/PackageCommands.cpp).
/// @return It.
[[nodiscard]] Command installCommand();

/// Sets each release's digest and size of a catalogue's index (its features' manifests, its packages' files)
/// from the file it names, so the index lists what is there; `sign` does it before signing (commands/SignCommand.cpp).
/// @param index The index.
/// @param folder The index's folder: the releases' URLs are relative to it.
/// @throws FileProblem If a file can't be read.
void refreshReleases(json& index, const std::filesystem::path& folder);

/// The command `catalogue` (commands/CatalogueCommand.cpp).
/// @return It.
[[nodiscard]] Command catalogueCommand();

/// The command `trust` (commands/PackageCommands.cpp).
/// @return It.
[[nodiscard]] Command trustCommand();

/// The command `source` (commands/SourceCommand.cpp).
/// @return It.
[[nodiscard]] Command sourceCommand();

/// The command `shapes` (commands/Shapes.cpp).
/// @return It.
[[nodiscard]] Command shapesCommand();

/// The command `mcp` (commands/McpCommand.cpp).
/// @return It.
[[nodiscard]] Command mcpCommand();

/// The command `evidence` (commands/EvidenceCommand.cpp).
/// @return It.
[[nodiscard]] Command evidenceCommand();

} // namespace affresco::cli
