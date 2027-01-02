/// @file
/// affrescoui_convert: writes an app that was written in JSON in Lisp, so that it opens again (deprecated/README.md).
//
//   affrescoui_convert <app folder | manifest | screen.json>     affrescoui_convert <file> -o out.lisp
//   affrescoui_convert <command> [arguments]                     the other tools for files written in JSON

#include "AppConverter.hpp"
#include "Commands.hpp"

#include <affresco/Screen.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/themes/Themes.hpp>

#include <array>
#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::cli {

namespace {

/// The tools for files written in JSON, beside converting an app.
constexpr std::array<Command, 6> jsonCommands = {{
    {"value", "<file> [--to json|lisp] [-o FILE]", "Write one value in the other notation, by its file's name",
     convertValue},
    {"fmt", "<file> [--check]", "Lay out a JSON file; --check only says if it is", formatJson},
    {"ids", "<file> [--check]", "Give readable ids to the nodes that have none", nameScreenNodes},
    {"strings", "extract <file> [--write] | split <file> [--write]",
     "Move a screen's visible text to one file per language", moveStrings},
    {"migrate", "<file>... [--check] [--write]", "Rewrite version 1 files as version 2, listing each rewrite",
     migrateFiles},
    {"lisp-binding", "<text>... | --prove <file or folder>... [--verbose] | --batch",
     "Write a value's text with {{...}} as the Lisp form a program writes for it", lispBinding},
}};

/// Prints what the program does.
/// @param out Where.
void printHelp(std::ostream& out) {
	out << "usage: affrescoui_convert <app folder | app.json | file.screen.json> [--data DIR] [-o out.lisp]\n"
	       "Write an app that was written in JSON in Lisp: its JSON files stay, and the app opens again.\n"
	       "What you changed in it stays: --data is the folder AffrescoUI keeps that in, if it isn't the usual one.\n"
	       "-o writes that one file alone, where it says.\n\nor: affrescoui_convert <command>\n";
	for(const Command& command : jsonCommands)
		out << "  " << command.name << ' ' << command.usage << "\n      " << command.summary << '\n';
}

/// Converts what the command line names.
/// @param args The command line.
/// @return Success.
Exit convertApps(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> valued = {"--data", "-o"};
	const Arguments arguments(args, valued, {});
	if(const std::optional<std::string> out = arguments.value("-o")) {
		convert::convertFile(arguments.file(), *out);
		return Exit::Success;
	}
	const convert::Conversion done = convert::convertApp(
	    arguments.file(), arguments.value("--data").value_or(Screen::defaultDataDirectory().string()));
	for(const convert::Written& file : done.files) std::cout << file.to.string() << '\n';
	for(const std::string& warning : done.warnings) std::cerr << "note: " << warning << '\n';
	if(done.history) std::cerr << "note: its screen holds its parts too, as its history began, so your changes go on\n";
	std::cout << done.files.size() << " files written in Lisp; the JSON files are as they were. Open it with:\n  "
	          << "affrescoui_launcher " << done.opens.string() << '\n';
	return Exit::Success;
}

/// Runs the program.
/// @param args The command line, without the program's name.
/// @return How it ended.
Exit runConverter(std::span<const std::string_view> args) {
	if(args.empty() || args[0] == "--help" || args[0] == "-h") {
		printHelp(args.empty() ? std::cerr : std::cout);
		return args.empty() ? Exit::Usage : Exit::Success;
	}
	for(const Command& command : jsonCommands)
		if(command.name == args[0]) return command.run(args.subspan(1));
	return convertApps(args);
}

/// Runs the program, turning what it throws into a message and an exit code.
/// @param args The command line, without the program's name.
/// @return How it ended.
Exit runReporting(std::span<const std::string_view> args) {
	try {
		return runConverter(args);
	} catch(const UsageError& error) {
		std::cerr << "affrescoui_convert: " << error.what() << "\n\n";
		printHelp(std::cerr);
		return Exit::Usage;
	} catch(const FileProblem& error) {
		std::cerr << "affrescoui_convert: " << error.what() << '\n';
		return Exit::Problems;
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_convert: " << error.what() << '\n';
		return Exit::Failure;
	}
}

} // namespace

} // namespace affresco::cli

/// Runs the converter.
/// @param argc The number of arguments. @param argv The arguments.
/// @return The exit code (affresco::cli::Exit).
int main(int argc, char** argv) {
	try {
		affresco::notation::readJsonDocuments(true); // what this program is for, and no other does
		affresco::themes::install(); // the kits' components, for the tools that load a screen
		const std::vector<std::string_view> args(argv + 1, argv + argc);
		return static_cast<int>(affresco::cli::runReporting(args));
	} catch(...) { // runReporting() says what the commands throw: this is the kits, or no memory left
		std::fputs("affrescoui_convert: it could not start\n", stderr);
		return static_cast<int>(affresco::cli::Exit::Failure);
	}
}
