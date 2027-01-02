/// @file
/// `affrescoui reference`: the format's reference, generated from the registries: SCREEN_FORMAT.md's tables, or all of
/// it as a JSON Schema, which the documentation site's catalog is made from.

#include "Cli.hpp"

#include <affresco/affresco.hpp>

#include <array>
#include <iostream>

namespace affresco::cli {

namespace {

/// The flags reference takes.
constexpr std::array<std::string_view, 2> referenceFlags = {"--check", "--json"};

/// The smallest document there is: the registries are the screen's, whatever it shows.
constexpr std::string_view emptyScreen = R"({"format": "affrescoui-screen", "version": 2, "root": {}})";

/// Writes a generated file, or with --check says whether it is out of date.
/// @param file The file.
/// @param text What it should hold.
/// @param check Only say whether it would change.
/// @return Success, or Problems if --check finds it out of date.
Exit update(const std::filesystem::path& file, const std::string& text, bool check) {
	if(check) {
		if(readFile(file) == text) return Exit::Success;
		std::cout << file.string() << ": out of date (run affrescoui reference)\n";
		return Exit::Problems;
	}
	writeFile(file, text);
	return Exit::Success;
}

/// Generates SCREEN_FORMAT.md's tables into it, or with --check says whether they are out of date.
/// @param screen The screen whose registries say what the tables hold.
/// @param doc The document.
/// @param check Only say whether it would change.
/// @return Success, or Problems if --check finds it out of date.
/// @throws FileProblem If its markers are wrong.
Exit updateTables(const Screen& screen, const std::filesystem::path& doc, bool check) {
	std::string tables;
	try {
		tables = screen.referenceTables(readFile(doc));
	} catch(const std::invalid_argument& error) {
		throw FileProblem(doc.string() + ": " + error.what());
	}
	return update(doc, tables, check);
}

/// `reference`: SCREEN_FORMAT.md's tables, generated from the registries.
/// @param args The arguments.
/// @return How it ended.
Exit generateReference(std::span<const std::string_view> args) {
	const Arguments arguments(args, {}, referenceFlags);
	const Screen screen = Screen::fromString(emptyScreen);
	if(arguments.flag("--json")) {
		std::cout << screen.schema().dump(1, '\t') << '\n';
		return Exit::Success;
	}
	return updateTables(screen, arguments.file(), arguments.flag("--check"));
}

} // namespace

Command referenceCommand() {
	return {"reference", "<SCREEN_FORMAT.md> [--check] | --json",
	        "Generate the tables of the format's reference in place; --check only says if they are out of date; --json "
	        "prints what a built document may hold, as a JSON Schema",
	        generateReference};
}

} // namespace affresco::cli
