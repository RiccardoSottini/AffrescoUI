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

/// A file a command can't work on as it is (it isn't JSON): the tool prints the message and exits with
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

/// `run`: shows a screen and lets peers change it, like affrescoui_launcher.
/// @param args The arguments.
/// @return How it ended.
Exit runScreen(std::span<const std::string_view> args);

/// `check`: the schema, the format's rules and the checker.
/// @param args The arguments.
/// @return How it ended.
Exit checkScreen(std::span<const std::string_view> args);

/// `check --compose`: proves that a feature from another app fits a screen, through an adapter or directly
/// (ComposeCommand.cpp), and prints the proof's reasons.
/// @param args The arguments.
/// @param prepare Registers the host's natives on each screen its scenarios play on.
/// @return How it ended: Success if proven.
Exit checkComposition(std::span<const std::string_view> args, const std::function<void(Screen&)>& prepare);

/// `contributions`: a screen's contribution points, typed exports and installable parts, compactly.
/// @param args The arguments.
/// @return How it ended.
Exit listContributions(std::span<const std::string_view> args);

/// `test`: plays a screen's scenarios and reports pass and fail compactly.
/// @param args The arguments.
/// @return How it ended.
Exit testScreen(std::span<const std::string_view> args);

/// `policy test`: plays `*.policy.json` files' example revisions against their screens' permissions.
/// @param args The arguments.
/// @return How it ended.
Exit policyCommand(std::span<const std::string_view> args);

/// `strings`: a screen's visible text: what is still written in place, and moving it to language files.
/// @param args The arguments.
/// @return How it ended.
Exit stringsCommand(std::span<const std::string_view> args);

/// What `strings check` finds in a screen that asks for it ("strings.required"), for `check`.
/// @param file The screen.
/// @return One line per problem; none if it doesn't ask.
[[nodiscard]] std::vector<std::string> requiredStringsProblems(const std::filesystem::path& file);

/// `render --html`: a screen's first frame as one HTML file, without a display.
/// @param args Its arguments.
/// @return Success once it is written.
Exit renderPage(std::span<const std::string_view> args);

/// `site`: an app's first view as the pages of a web site, one for each of its languages (commands/SiteCommand.cpp).
/// @param args Its arguments.
/// @return Success once they are written.
Exit writeSite(std::span<const std::string_view> args);

/// `serve`: a server written in Lisp, served until it is told to stop (commands/ServeCommands.cpp).
/// @param args Its arguments.
/// @return Success once it has stopped politely.
Exit serveServer(std::span<const std::string_view> args);

/// `grant`: who may enter an app's server.
/// @param args Its arguments.
/// @return Success once it is kept, listed or taken back.
Exit grantEntry(std::span<const std::string_view> args);

/// `trace`: what a server did that wrote a record.
/// @param args Its arguments.
/// @return Success once it is printed.
Exit printTrace(std::span<const std::string_view> args);

/// `conform`: plays the standard's exchanges against a server at an address (commands/ConformCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Success if every file played was kept, and one was.
Exit conformCommand(std::span<const std::string_view> args);

/// `contract`: what an app's server offers a role, printed, written beside the app or checked
/// (commands/ContractCommand.cpp).
/// @param args Its arguments.
/// @return Success; Problems if the server is wrong, or `--check` found a file that isn't current.
Exit contractCommand(std::span<const std::string_view> args);

/// `map`: where an app's server runs, as a Mermaid picture (commands/InfrastructureCommands.cpp).
/// @param args Its arguments.
/// @return Success once it is printed.
Exit mapCommand(std::span<const std::string_view> args);

/// `infrastructure plan`: what an infrastructure, or a change of one, would make, change and take away; with `--write`,
/// the files its provider's tools apply (commands/InfrastructureCommands.cpp). It asks no provider.
/// @param args Its arguments.
/// @return Success once it is printed.
Exit infrastructureCommand(std::span<const std::string_view> args);

/// `check --html`: the parts of a screen, or of an app, that a web page shows simplified or only draws, a line each with
/// its address. They are what a page costs, not problems of the app.
/// @param args Its arguments.
/// @return Success.
Exit checkPage(std::span<const std::string_view> args);

/// `render`: a picture of a screen's first frame, drawn offscreen.
/// @param args The arguments.
/// @return How it ended.
Exit renderScreen(std::span<const std::string_view> args);

/// `fmt`: writes a file the way AffrescoUI files are written.
/// @param args The arguments.
/// @return How it ended.
Exit formatScreen(std::span<const std::string_view> args);

/// `convert`: writes a file in the other notation, JSON or Lisp (commands/ConvertCommand.cpp).
/// @param args The arguments.
/// @return How it ended.
Exit convertFile(std::span<const std::string_view> args);

/// What `affrescoui run` does for a Lisp file it doesn't show: prints the tree it builds, for a program (which
/// has no window before the language is connected to apps) or with `--print`.
/// @param file The file.
/// @param print `--print` was given.
/// @return How it ended, or std::nullopt if the file is to be shown as any screen is.
/// @throws FileProblem If it can't be built, naming the place.
std::optional<Exit> runLisp(const std::filesystem::path& file, bool print);

/// `affrescoui repl`: reads forms and prints their values; nothing here reaches outside the program.
/// @param args Nothing.
/// @return Success.
Exit lispRepl(std::span<const std::string_view> args);

/// `affrescoui lisp-binding`: writes an expression's text as the Lisp form a program writes for it; with
/// `--prove`, translates every such text in some JSON files, builds each back and compares the parsed trees.
/// @param args The texts, or `--prove` (and `--verbose`) and files or folders.
/// @return Success, or Problems if one can't be translated or proven.
Exit lispBinding(std::span<const std::string_view> args);

/// `ids`: gives readable ids to the nodes of a file that have none.
/// @param args The arguments.
/// @return How it ended.
Exit nameScreenNodes(std::span<const std::string_view> args);

/// `export`: a change set from a screen's history on disk.
/// @param args The arguments.
/// @return How it ended.
Exit exportChanges(std::span<const std::string_view> args);

/// `import`: applies a change set to a screen's history on disk.
/// @param args The arguments.
/// @return How it ended.
Exit importChanges(std::span<const std::string_view> args);

/// `import`: with `--from`, writes a screen from another format's document (commands/ImportCommand.cpp);
/// without it, importChanges().
/// @param args The arguments.
/// @return How it ended.
Exit importFile(std::span<const std::string_view> args);

/// `migrate`: rewrites version 1 files as version 2, keeping everything else as written.
/// @param args The arguments.
/// @return How it ended.
Exit migrateFiles(std::span<const std::string_view> args);

/// `schema`: the format's JSON Schema and SCREEN_FORMAT.md's tables, generated from the registries.
/// @param args The arguments.
/// @return How it ended.
Exit generateSchema(std::span<const std::string_view> args);

/// `sign`: signs a feature's manifest, a catalogue's index or a package, or makes a signing key.
/// @param args The arguments.
/// @return How it ended.
Exit signFile(std::span<const std::string_view> args);

/// `pack`: writes a version of an app, from its history, as one package (commands/PackageCommands.cpp).
/// @param args The arguments.
/// @return How it ended.
Exit packVersion(std::span<const std::string_view> args);

/// `inspect`: checks a package and says what it holds; with --app, whether it was made from that app exactly.
/// @param args The arguments.
/// @return How it ended: Problems if the package is refused.
Exit inspectPackage(std::span<const std::string_view> args);

/// `install`: proposes a package to the person, on an app or on a new folder written from it; never accepts it.
/// @param args The arguments.
/// @return How it ended: Problems if the package is refused.
Exit installPackage(std::span<const std::string_view> args);

/// Sets each release's digest and size of a catalogue's index (its features' manifests, its packages' files)
/// from the file it names, so the index lists what is there; `sign` does it before signing (commands/SignCommand.cpp).
/// @param index The index.
/// @param folder The index's folder: the releases' URLs are relative to it.
/// @throws FileProblem If a file can't be read.
void refreshReleases(json& index, const std::filesystem::path& folder);

/// `catalogue`: `check` checks a catalogue's folder entry by entry, `refresh` writes its index's digests and
/// sizes (commands/CatalogueCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Problems if an entry has one.
Exit catalogueCommand(std::span<const std::string_view> args);

/// `trust`: adds, takes away or lists the publishers whose signatures the person trusts.
/// @param args The arguments.
/// @return How it ended.
Exit trustPublisher(std::span<const std::string_view> args);

/// `source`: where a node is written, as an agent reads it with getSource (commands/SourceCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Problems when nothing is at the place asked.
Exit printNodeSource(std::span<const std::string_view> args);

/// `shapes`: what each collection of a screen or an app holds, as lenses read it (commands/Shapes.cpp).
/// @param args The arguments.
/// @return How it ended.
Exit printShapes(std::span<const std::string_view> args);

/// `mcp`: the Model Context Protocol over stdin and stdout, for an agent that works on a running app
/// (commands/McpCommand.cpp).
/// @param args The arguments.
/// @return How it ended, once the client closed stdin.
Exit serveMcp(std::span<const std::string_view> args);

/// `evidence`: how strong the case for an app's server is, or for a change to it (commands/EvidenceCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Problems if a piece is broken.
Exit evidenceCommand(std::span<const std::string_view> args);

} // namespace affresco::cli
