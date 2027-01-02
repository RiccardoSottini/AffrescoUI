/// @file
/// An app's server read with its cases, and evidence in words (App.hpp).

#include "affresco/evidence/App.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/server/Cases.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace affresco::evidence {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view accessCases = "access.cases.lisp"; ///< What the rules' cases are called.
constexpr std::string_view workCases = "work.cases.lisp";     ///< What the work's are.
constexpr std::string_view answersOf = ".answers.lisp";       ///< What a connection's answers end with.

/// Reads a small file. @param file It. @return Its text. @throws DocumentError If it can't be read.
std::string textOf(const fs::path& file) {
	std::ifstream in(file, std::ios::binary);
	std::string text{std::istreambuf_iterator<char>(in), {}};
	if(!in) throw DocumentError(file.generic_string() + ": can't be read");
	return text;
}

/// The files with an ending in a folder and those below it, in the order of their names. @param folder The folder.
/// @param ending The ending. @return They; none if there is no such folder.
std::vector<fs::path> filesIn(const fs::path& folder, std::string_view ending) {
	std::vector<fs::path> files;
	std::error_code none;
	for(const auto& entry : fs::recursive_directory_iterator(folder, none))
		if(entry.is_regular_file() && entry.path().filename().string().ends_with(ending)) files.push_back(entry.path());
	std::ranges::sort(files, {}, [](const fs::path& file) { return file.generic_string(); });
	return files;
}

/// Reads the cases of a folder, each told where it is written from there. @param folder The folder.
/// @param ending What their files are called. @return They.
std::vector<server::Case> casesIn(const fs::path& folder, std::string_view ending) {
	std::vector<server::Case> all;
	for(const fs::path& file : filesIn(folder, ending))
		for(server::Case& one : server::readCases(file.string())) {
			one.file = file.lexically_relative(folder).generic_string();
			all.push_back(std::move(one));
		}
	return all;
}

/// A piece's other lines: what else it found, each with a mark. @param piece The piece. @param text Gets them.
void addDetails(const Piece& piece, std::string& text) {
	const std::string margin(12, ' ');
	const json& lives = piece.details.is_object() ? piece.details.value("lives", json::array()) : json::array();
	for(const json& life : lives) {
		text += "\n" + margin + "the life of " + life.value("model", "") + ", by " + life.value("field", "") + ":\n";
		std::string drawn = life.value("mermaid", "");
		while(!drawn.empty()) {
			const std::size_t end = std::min(drawn.find('\n'), drawn.size());
			text += margin + "  " + drawn.substr(0, end) + "\n";
			drawn.erase(0, end + 1);
		}
	}
	if(!piece.again.empty()) text += margin + "again: " + piece.again + "\n";
}

} // namespace

App readApp(const std::filesystem::path& given) {
	App app;
	app.server = server::entryOf(given);
	const json source = server::readServer(app.server);
	app.program = std::make_shared<const server::Program>(source, sha256::hex(source["program"].dump()).substr(0, 8));
	const fs::path folder = app.server.parent_path();
	app.cases = casesIn(folder, accessCases);
	app.workCases = casesIn(folder, workCases);
	for(const fs::path& file : filesIn(folder / ".." / "infrastructure" / "cases", answersOf))
		if(const json read = notation::readDocument(textOf(file), file);
		   read.is_object() && read.contains("connection"))
			app.answers.push_back(file.string()); // a model's answers are another resource's
	return app;
}

Question questionOf(const App& after, const App* before) {
	Question question;
	if(before) question.before = before->program;
	question.after = after.program;
	question.cases = after.cases;
	question.workCases = after.workCases;
	question.answers = after.answers;
	return question;
}

std::string print(const std::vector<Piece>& pieces) {
	std::string text;
	for(const Piece& piece : pieces) {
		std::string name = piece.name;
		name.resize(std::max<std::size_t>(name.size() + 2, 12), ' ');
		text += name + std::string(nameOf(piece.verdict)) + ": " + piece.line + "\n";
		addDetails(piece, text);
	}
	return text;
}

} // namespace affresco::evidence
