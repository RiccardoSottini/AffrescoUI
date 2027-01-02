/// @file
/// `affrescoui strings`: a screen's visible text: what is still written in place, and what the language files miss.

#include "Cli.hpp"
#include "JsonText.hpp"
#include "Strings.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/App.hpp>
#include <affresco/format/Literals.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <set>

namespace affresco::cli {

namespace fs = std::filesystem;

namespace strings {

namespace {

/// The members of "strings" that aren't languages.
constexpr std::array<std::string_view, 4> settingKeys = {"default", "locale", "required", "keep"};

/// How deep includes are followed; the library refuses deeper ones when it loads the screen.
constexpr int mostIncludeDepth = 32;

/// Reads a file in its notation.
/// @param path The file.
/// @return Its document.
/// @throws FileProblem If it isn't a value in its notation.
json readDocument(const fs::path& path) {
	try {
		return lisp::readDocument(readFile(path), path); // a program: its definitions, unbuilt
	} catch(const json::parse_error& error) {
		throw FileProblem(path.string() + ": invalid JSON: " + error.what());
	} catch(const DocumentError& error) {
		throw FileProblem(path.string() + ": " + error.what());
	}
}

/// Adds a file and what it includes from inside a folder.
/// @param path The file.
/// @param folder The folder.
/// @param files Where they go.
/// @param depth How deep it is.
void addOwnFiles(const fs::path& path, const fs::path& folder, std::vector<OwnFile>& files, int depth) {
	const fs::path normal = path.lexically_normal();
	if(depth > mostIncludeDepth || std::ranges::any_of(files, [&](const OwnFile& f) { return f.path == normal; }))
		return;
	files.push_back({normal, readDocument(normal)});
	const json named = json(files.back().document).value("include", json::array());
	for(const json& include : named.is_array() ? named : json::array({named})) {
		if(!include.is_string()) continue;
		const fs::path part = (normal.parent_path() / include.get<std::string>()).lexically_normal();
		if(!part.lexically_relative(folder).generic_string().starts_with("../"))
			addOwnFiles(part, folder, files, depth + 1);
	}
}

/// Loads a screen as the host would: an app's entry with what its manifest brings (its themes and models).
/// @param entry The screen file.
/// @return The screen.
/// @throws DocumentError If it doesn't load.
Screen screenOf(const fs::path& entry) {
	std::filesystem::path manifest;
	try {
		manifest = Screen::appOf(entry);
	} catch(const DocumentError&) { // it belongs to no app
	}
	if(!manifest.empty() && fs::exists(manifest)) return Screen::fromApp(manifest, {}, Screen::History::InMemory);
	return Screen::fromString(lisp::jsonText(readFile(entry), entry), entry.parent_path());
}

} // namespace

json stringsOf(const App& app) {
	const json section = app.merged.value("strings", json::object());
	return section.is_object() ? section : json::object();
}

bool isLanguage(std::string_view key, const json& value) {
	return value.is_object() && std::ranges::find(settingKeys, key) == settingKeys.end();
}

std::vector<std::pair<const OwnFile*, format::LiteralText>> literalsOf(const App& app) {
	const json keep = stringsOf(app).value("keep", json::array());
	std::vector<std::pair<const OwnFile*, format::LiteralText>> found;
	for(const OwnFile& file : app.files)
		for(format::LiteralText& literal : format::literalTexts(file.document, app.vocabulary, keep))
			found.emplace_back(&file, std::move(literal));
	return found;
}

std::string shownName(const App& app, const OwnFile& file) {
	return file.path.lexically_relative(app.entry.parent_path().lexically_normal()).generic_string();
}

App readApp(const fs::path& given) {
	App app;
	app.entry = given;
	if(fs::is_directory(given)) {
		const fs::path manifest = notation::namedDocument(given, "app");
		app.entry = given / format::parseApp(notation::readDocument(readFile(manifest), manifest)).entry;
	}
	addOwnFiles(app.entry, app.entry.parent_path().lexically_normal(), app.files, 0);
	setLogSink([](LogLevel, std::string_view) {});
	try {
		Screen screen = screenOf(app.entry);
		registerApplicationTypes(screen);
		setLogSink({});
		app.merged = json::parse(screen.documentJson());
		if(app.merged.contains("program")) {
			app.program.path = app.entry.parent_path().lexically_normal() / "(program)";
			app.program.document = lisp::builtProgram(lisp::effectiveProgram(app.merged))->tree; // with its features'
		}
		app.vocabulary = format::textVocabulary(json::parse(screen.catalogJson()), app.merged);
	} catch(const DocumentError& error) {
		setLogSink({});
		throw FileProblem(app.entry.string() + ": " + error.what());
	}
	return app;
}

} // namespace strings

namespace {

using strings::App;
using strings::Coverage;
using strings::coverageOf;
using strings::literalsOf;
using strings::readApp;
using strings::report;
using strings::shownName;
using strings::stringsOf;

/// The option that has no value.
constexpr std::array<std::string_view, 1> stringsFlags = {"--json"};

} // namespace

/// @copydoc affresco::cli::requiredStringsProblems(const std::filesystem::path&)
std::vector<std::string> requiredStringsProblems(const fs::path& file) {
	const App app = readApp(file);
	std::vector<std::string> problems;
	if(!stringsOf(app).value("required", false)) return problems;
	for(const auto& [own, literal] : literalsOf(app))
		problems.push_back(std::format("{}: {}: {} is written in place", shownName(app, *own), literal.pointer,
		                               json(literal.text).dump()));
	const Coverage coverage = coverageOf(app);
	for(const auto& [language, keys] : coverage.missing)
		for(const std::string& key : keys) problems.push_back(std::format("{} has no '{}'", language, key));
	return problems;
}

namespace {

/// `strings`: a screen's visible text: what is still written in place, and what the language files miss.
/// @param args The arguments.
/// @return How it ended.
Exit runStrings(std::span<const std::string_view> args) {
	if(args.empty()) throw UsageError("strings takes report or check");
	const std::string_view action = args[0];
	const Arguments arguments(args.subspan(1), {}, stringsFlags);
	const fs::path file = arguments.file();
	if(action == "report" || action == "check")
		return report(readApp(file), arguments.flag("--json"), action == "check");
	throw UsageError("strings takes report or check");
}

} // namespace

Command stringsCommand() {
	return {"strings", "report <file> [--json] | check <file> [--json]",
	        "A screen's visible text: list what is written in place and what the language files miss, or fail on it",
	        runStrings};
}

} // namespace affresco::cli
