/// @file
/// `affrescoui fmt`: a file of Lisp data laid out the one way there is.

#include "Cli.hpp"

#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Notation.hpp>

#include <array>
#include <iostream>

namespace affresco::cli {

namespace {

/// The flag fmt takes.
constexpr std::array<std::string_view, 1> checkFlag = {"--check"};

/// Writes a file's new text, or with --check says whether it would change.
/// @param file The file.
/// @param before Its text.
/// @param after Its new text.
/// @param check Only say whether it would change.
/// @return Success, or Problems if --check finds it would change.
Exit finish(const std::filesystem::path& file, const std::string& before, const std::string& after, bool check) {
	if(before == after) return Exit::Success;
	if(check) {
		std::cout << file.string() << ": not formatted (run fmt)\n";
		return Exit::Problems;
	}
	writeFile(file, after);
	return Exit::Success;
}

/// A file in the Lisp notation, written canonically, its comments kept.
/// @param file The file.
/// @param text Its text.
/// @return The canonical text.
/// @throws FileProblem If it isn't a value in the Lisp notation, naming the file, the line and the column.
std::string writeLisp(const std::filesystem::path& file, const std::string& text) {
	try {
		if(const std::optional<std::string> running = lisp::needsRunning(text))
			throw FileProblem(file.string() + ": fmt lays out data, and this is a program: " + *running + " needs running");
		std::string formatted = notation::format(text);
		static_cast<void>(lisp::buildText(text, file.string())); // `(not x)` isn't made a node it never meant to be
		return formatted;
	} catch(const DocumentError& error) {
		throw FileProblem(file.string() + ": " + error.what());
	}
}

/// `fmt`: lays out a file of Lisp data.
/// @param args The arguments.
/// @return How it ended.
Exit formatScreen(std::span<const std::string_view> args) {
	const Arguments arguments(args, {}, checkFlag);
	const std::filesystem::path file = arguments.file();
	const std::string text = readFile(file);
	if(notation::notationOf(file) == notation::Notation::Json)
		throw FileProblem(file.string() + ": fmt lays out Lisp, and this file is JSON");
	return finish(file, text, writeLisp(file, text), arguments.flag("--check"));
}

} // namespace

Command fmtCommand() {
	return {"fmt", "<file> [--check]", "Lay out a file of Lisp data; --check only says if it is", formatScreen};
}

} // namespace affresco::cli
