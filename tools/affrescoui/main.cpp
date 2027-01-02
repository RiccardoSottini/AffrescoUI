/// @file
/// affrescoui: one command-line tool for screen files, for people, agents and CI.
//
//   affrescoui <command> [arguments]     affrescoui help     affrescoui <command> --help
//
// The commands are listed in commands() below, and documented with their exit codes in tools/affrescoui/README.md.

#include "Cli.hpp"

#include <affresco/affresco.hpp>
#include <affresco/themes/Themes.hpp>

#include <cstdio>
#include <exception>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifndef AFFRESCOUI_VERSION
/// The version, as the build sets it; "unknown" when it doesn't.
#define AFFRESCOUI_VERSION "unknown"
#endif

namespace affresco::cli {

namespace {

/// Checks the commands: each has a sentence, and a name of its own.
/// @param all The commands.
/// @return Them.
/// @throws std::logic_error If two have one name, or one says nothing of itself.
std::vector<Command> checked(std::vector<Command> all) {
	std::set<std::string_view> names;
	for(const Command& command : all)
		if(command.summary.empty() || !names.insert(command.name).second)
			throw std::logic_error("the command '" + std::string(command.name) +
			                       "' has no sentence, or is there twice");
	return all;
}

} // namespace

std::span<const Command> commands() {
	static const std::vector<Command> all = checked({
	    runCommand(),           replCommand(),      checkCommand(),
	    contributionsCommand(), testCommand(),      policyCommand(),
	    renderCommand(),        mcpCommand(),
#ifdef AFFRESCOUI_CLI_SITE // what a computer serves and a browser doesn't
	    siteCommand(),          serveCommand(),     grantCommand(),
	    keyCommand(),           traceCommand(),     conformCommand(),
	    contractCommand(),      mapCommand(),       infrastructureCommand(),
	    evidenceCommand(),
#endif
	    fmtCommand(),           stringsCommand(),   exportCommand(),
	    importCommand(),        referenceCommand(), packCommand(),
	    inspectCommand(),       installCommand(),   trustCommand(),
	    catalogueCommand(),     signCommand(),      sourceCommand(),
	    shapesCommand(),
	});
	return all;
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
