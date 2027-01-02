/// @file
/// affrescoui: one command-line tool for screen files, for people, agents and CI.
//
//   affrescoui <command> [arguments]     affrescoui help     affrescoui <command> --help
//
// The commands are listed in commands() below, and documented with their exit codes in tools/affrescoui/README.md.

#include "Cli.hpp"

#include <affresco/affresco.hpp>
#include <affresco/themes/Themes.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <iostream>
#include <vector>

#ifndef AFFRESCOUI_VERSION
/// The version, as the build sets it; "unknown" when it doesn't.
#define AFFRESCOUI_VERSION "unknown"
#endif

namespace affresco::cli {

namespace {

/// The commands that show, check and test a screen, and translate its expressions.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 8> screenCommands() {
	return {{
	    {"run",
		 "<file> [--print] [--socket DIR] [--data DIR] [--mode default|acceptEdits|plan] [--plugin changes.json]... "
		 "[--nrepl [PORT]] [--client NAME] [--server ADDRESS]",
		 "Show a screen or an app (its folder, its manifest or its entry) and let peers change it, like "
		 "affrescoui_launcher; a Lisp program of its own, or --print, prints the tree it builds; --nrepl lets an "
		 "nREPL client evaluate into an app written as a program, on 127.0.0.1, once the person says yes in the app; "
		 "--client chooses among the clients of an app with a server, and --server is where that server is",
		 runScreen},
	    {"repl", "", "Read Lisp forms and print their values", lispRepl},
	    {"lisp-binding", "<text>... | --prove <file or folder>... [--verbose] | --batch",
		 "Write a value's text with {{...}} as the Lisp form a program writes for it; --prove translates every such "
		 "text in JSON files, builds it back and compares the parsed trees; --batch reads a JSON list of texts",
		 lispBinding},
	    {"check",
		 "<file> [--json] | --compose <screen> <feature> [--adapter FILE] [--base COMMIT] [--scenarios FILE|none] "
		 "[--document FILE] [--revision out.json] [--json] | --html <file>",
		 "Check a screen or an app (its folder or app.json): the schema, the format's rules and the checker; --compose "
		 "proves a feature from another app fits it; --html lists the parts a web page shows with something lost, or "
		 "only draws",
		 checkScreen},
	    {"contributions", "<file> [--json] [--document FILE]",
		 "List a screen's contribution points, typed exports and installable parts, compactly", listContributions},
	    {"test",
		 "<name.scenario.lisp | folder>... [--json] [--only NAME] [--goldens DIR] [--update] [--out DIR] [--document "
		 "FILE] "
		 "[--locale TAG]",
		 "Play a screen's scenarios and report what failed (--locale plays them in that language; --json gives each "
		 "step's time)",
		 testScreen},
	    {"policy", "test <policy-file>... [--json]",
		 "Play policy files' example revisions and report the decisions that aren't the expected ones", policyCommand},
	    {"render",
		 "<file> -o out.png [--scale 1|1.25|1.5|1.75|2] [--size WIDTHxHEIGHT] | --html <file> -o page.html [--size "
		 "WIDTHxHEIGHT]",
		 "Draw a screen's first frame offscreen, to a PNG; --html writes it as one web page, its text readable and "
		 "searchable, with no script",
		 renderScreen},
	}};
}

#ifdef AFFRESCOUI_CLI_SITE
/// The commands of what a computer serves and a browser doesn't: an app as web pages, an app's server, and
/// a server's conformance.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 5> siteCommands() {
	return {{
	    {"site", "<app> -o FOLDER [--network ORIGIN]",
		 "Write an app's first view as pages for any web server, one for each of its languages, with no script; "
		 "--network lets its connections reach an address while they are made",
		 writeSite},
	    {"serve",
		 "<app> [--infrastructure NAME [--process NAME]] [--data FILE] [--listen ADDRESS:PORT] [--allow-remote] "
		 "[--url URL] [--given FILE] [--answers FILE]... [--connection NAME=URL]... [--private-host HOST]... "
		 "[--no-record]",
		 "Run an app's server on this machine until it is told to stop: its records in one file beside the app, at "
		 "127.0.0.1:7420; --given: the records a new store begins with; --answers: what other systems answer, so "
		 "that no call leaves the process; --no-record: calls aren't kept for affrescoui evidence --runs",
		 serveServer},
	    {"grant",
		 "<app> --code ID | --token ID [--name NAME=VALUE]... [--role ROLE]... [--hours N] [--note TEXT] | --list | "
		 "--take-back PLACE [--data FILE]",
		 "Let someone enter an app's server: prints their code or token, once; --list says who may, --take-back ends "
		 "it",
		 grantEntry},
	    {"trace", "<app> <record | trace> [--data FILE]",
		 "Tell what an app's server did that wrote a record: each call, the rules it met and who was told", printTrace},
	    {"conform", "<address> [file | folder]... [--tokens FILE] [--has \"NEED; NEED\"]",
		 "Play the standard's recorded exchanges against a server: what is sent, and what must come back; --tokens is "
		 "a "
		 "JSON file with a token for each role, and --has says what is already so on that server",
		 conformCommand},
	}};
}

/// The commands of an app's server: what it offers, where it runs, and the case for a change of it.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 4> serverCommands() {
	return {{
	    {"contract",
		 "<app> --role ROLE [--openapi [--minified] | --graphql] | <app> [--role ROLE] --write [--openapi] [--graphql] "
		 "| --check",
		 "Print what an app's server offers a role: its contract, or with --openapi or --graphql its bindings for "
		 "other tools; --write keeps every role's in the app's contract folder, and --check says if those are out of "
		 "date",
		 contractCommand},
	    {"map", "<app> <infrastructure>",
		 "Draw where an app's server runs, as a Mermaid diagram: its processes, its resources and who reaches which",
		 mapCommand},
	    {"infrastructure", "plan <app> <infrastructure> [--before APP|FILE] [--write FOLDER] [--json]",
		 "Say what an infrastructure would make, or a change of it since --before, the rights it gives and the "
		 "promises it keeps; --write writes the files its provider's own tools apply. It asks no provider",
		 infrastructureCommand},
	    {"evidence",
		 "<app> [--before APP] [--earlier FILE] [--runs FILE] [--only NAME,...] [--seconds N] [--calls N] [--seed N] "
		 "[--again LINE] [--json]",
		 "Print how strong the case for an app's server is, or for a change to it (--before): its cases, whether they "
		 "watch its rules, the states its commands reach, recorded calls, and work done twice; --again runs one "
		 "failure "
		 "once more; --earlier takes what --json printed for the app before",
		 evidenceCommand},
	}};
}
#else
/// No command: what they need isn't built for this platform.
/// @return None.
constexpr std::array<Command, 0> siteCommands() { return {}; }
/// No command, as for siteCommands().
/// @return None.
constexpr std::array<Command, 0> serverCommands() { return {}; }
#endif

/// The commands that rewrite a screen's files, and move its history and format in and out.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 7> fileCommands() {
	return {{
	    {"fmt", "<file> [--check]", "Write a file the way AffrescoUI files are written; --check only says if it is",
		 formatScreen},
	    {"convert", "<file> [--to json|lisp] [-o FILE]",
		 "Write a file in the other notation (JSON or Lisp, by its name: .lisp is Lisp), the same tree; to the output "
		 "or a file",
		 convertFile},
	    {"strings",
		 "report <file> [--json] | check <file> [--json] | extract <file> [--write] | split <file> [--write]",
		 "A screen's visible text: list what is written in place, fail on it, or move it to one language file per "
		 "language",
		 stringsCommand},
	    {"ids", "<file> [--check]",
		 "Give readable ids to the nodes that have none; --check only says if some have none", nameScreenNodes},
	    {"export", "<file> [--from REVISION] [--name NAME] [-o changes.json] [--data DIR]",
		 "Write the revisions after one, from the screen's history on disk, as a change set", exportChanges},
	    {"import",
		 "<file> <changes.json> [--data DIR] | --from a2ui|adaptive-cards <source> [-o out.screen.json] [--font FILE] "
		 "[--title TITLE] [--size WIDTHxHEIGHT] [--revisions FILE]",
		 "Apply a change set to the screen's history on disk; --from writes a screen from another format", importFile},
	    {"schema", "[-o schema.json] [--doc SCREEN_FORMAT.md] [--types builtin|examples] [--check]",
		 "Generate the format's JSON Schema and SCREEN_FORMAT.md's tables; --check only says if they are out of date",
		 generateSchema},
	}};
}

/// The commands of packages, publishers and the catalogue.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 6> packageCommands() {
	return {{
	    {"pack",
		 "<app> [-o FILE] [--name NAME] [--release X.Y.Z] [--description TEXT] [--author NAME] [--license NAME] "
		 "[--whole] [--data DIR]",
		 "Write your version of an app as one package: its changes and the release they grew from, nothing of yours; "
		 "--whole puts the app's files in too",
		 packVersion},
	    {"inspect", "<file> [--json] [--app APP] [--data DIR]",
		 "Check a package and say everything installing it would do; --app compares it with your copy of that app, "
		 "and lists what wouldn't merge",
		 inspectPackage},
	    {"install", "<app> <file> [--data DIR] | --new <folder> <file> [--data DIR]",
		 "Propose a package to you on an app, or on a new folder its files are written into; it never accepts: open "
		 "the app to review it",
		 installPackage},
	    {"trust", "<key> [--name NAME] [--remove] [--data DIR] | --list [--data DIR]",
		 "Keep the publishers whose signatures you trust, in the data folder's publishers.json", trustPublisher},
	    {"catalogue", "check <folder> [--examples DIR] | refresh <folder>",
		 "Check a catalogue's folder: each entry reads, fits its app in examples/, plays its proof, adds no "
		 "capability, "
		 "holds no path or key and has a licence, and the index's digests match; refresh writes them",
		 catalogueCommand},
	    {"sign", "<file> --key KEYFILE [-o out.json] | --new-key KEYFILE",
		 "Sign a feature's manifest, a catalogue's index (its digests first) or a package; --new-key makes a key",
		 signFile},
	}};
}

/// The commands that upgrade old files, find where a node is written and say what collections hold.
/// @return Them, in the order help lists them.
constexpr std::array<Command, 3> upkeepCommands() {
	return {{
	    {"migrate", "<file>... [--check] [--write]",
		 "Rewrite version 1 files as version 2, listing each rewrite; --check only says which need it", migrateFiles},
	    {"source", "<file> <#id | pointer | address> [--json]",
		 "Print where a node is written: for a program the definition that built it, for a JSON document the node; "
		 "what an agent reads with getSource",
		 printNodeSource},
	    {"shapes", "<file | app> [--json] [--time]",
		 "Print what each collection of a screen holds, as lenses read it: its address, count, kind, roles, group "
		 "and the data collection its records are in; --time: how long finding them takes",
		 printShapes},
	}};
}

/// Lists joined into one, in order.
/// @param parts The lists.
/// @return Their rows.
template <std::size_t... Sizes> constexpr auto joined(const std::array<Command, Sizes>&... parts) {
	std::array<Command, (Sizes + ...)> all{};
	auto at = all.begin();
	((at = std::ranges::copy(parts, at).out), ...);
	return all;
}

/// The command an agent starts.
/// @return It.
constexpr std::array<Command, 1> agentCommands() {
	return {{
	    {"mcp",
		 "[--socket DIR] [--root DIR]... [--launch PROGRAM [--launch-arg ARG]...] [--guide FILE] [--outline-map N] "
		 "[--source-depth N]",
		 "Connect an AI agent to a running app: the Model Context Protocol over standard input and output", serveMcp},
	}};
}

} // namespace

std::span<const Command> commands() {
	static constexpr auto list = joined(screenCommands(), agentCommands(), siteCommands(), serverCommands(),
	                                    fileCommands(), packageCommands(), upkeepCommands());
	return list;
}

} // namespace affresco::cli

namespace {

/// Prints what the tool does and its commands.
/// @param out Where.
void printHelp(std::ostream& out) {
	out << "affrescoui " AFFRESCOUI_VERSION ": a tool for AffrescoUI screen files\n\n"
	       "usage: affrescoui <command> [arguments]\n\ncommands:\n";
	for(const affresco::cli::Command& command : affresco::cli::commands())
		out << "  " << command.name << ' ' << command.usage << "\n      " << command.summary << '\n';
	out << "\nexit codes: 0 done, 1 the file has problems, 2 a wrong command line, 3 it couldn't be done\n"
	       "more: tools/affrescoui/README.md\n";
}

/// Runs a command, turning what it throws into a message and an exit code.
/// @param command The command.
/// @param args What follows its name.
/// @return How it ended.
affresco::cli::Exit run(const affresco::cli::Command& command, std::span<const std::string_view> args) {
	using affresco::cli::Exit;
	if(!args.empty() && (args[0] == "--help" || args[0] == "-h")) {
		std::cout << "usage: affrescoui " << command.name << ' ' << command.usage << '\n' << command.summary << '\n';
		return Exit::Success;
	}
	try {
		return command.run(args);
	} catch(const affresco::cli::UsageError& error) {
		std::cerr << "affrescoui " << command.name << ": " << error.what() << "\nusage: affrescoui " << command.name
		          << ' ' << command.usage << '\n';
		return Exit::Usage;
	} catch(const affresco::cli::FileProblem& error) {
		std::cerr << "affrescoui " << command.name << ": " << error.what() << '\n';
		return Exit::Problems;
	} catch(const std::exception& error) {
		std::cerr << "affrescoui " << command.name << ": " << error.what() << '\n';
		return Exit::Failure;
	}
}

/// Runs the tool.
/// @param args The command line, without the program's name.
/// @return How it ended.
affresco::cli::Exit runTool(const std::vector<std::string_view>& args) {
	using affresco::cli::Exit;
	if(args.empty() || args[0] == "help" || args[0] == "--help" || args[0] == "-h") {
		printHelp(args.empty() ? std::cerr : std::cout);
		return args.empty() ? Exit::Usage : Exit::Success;
	}
	if(args[0] == "--version") {
		std::cout << "affrescoui " AFFRESCOUI_VERSION "\n";
		return Exit::Success;
	}
	for(const affresco::cli::Command& command : affresco::cli::commands())
		if(command.name == args[0]) return run(command, std::span(args).subspan(1));
	std::cerr << "affrescoui: unknown command '" << args[0] << "'\n\n";
	printHelp(std::cerr);
	return Exit::Usage;
}

} // namespace

/// Runs the command the arguments name.
/// @param argc The number of arguments. @param argv The arguments.
/// @return The command's exit code (Exit).
int main(int argc, char** argv) {
	try {
		affresco::themes::install(); // the kits' components and tokens, for the commands that check documents
		return static_cast<int>(runTool(std::vector<std::string_view>(argv + 1, argv + argc)));
	} catch(const std::exception& error) { // run() reports what commands throw: this is the kits, or no memory left
		std::fputs(error.what(), stderr);
		std::fputc('\n', stderr);
		return static_cast<int>(affresco::cli::Exit::Failure);
	} catch(...) {
		return static_cast<int>(affresco::cli::Exit::Failure);
	}
}
