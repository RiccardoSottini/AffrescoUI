/// @file
/// What a space's files may say, and the program they make (Text.hpp).

#include "Text.hpp"

#include <affresco/server/Forms.hpp>
#include <affresco/server/Reading.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::spaces {

namespace fs = std::filesystem;
using server::Finding;
using server::ProgramError;

namespace {

/// Fails about a file. @param file It. @param message What is wrong.
[[noreturn]] void fail(const std::string& file, const std::string& message) {
	throw ProgramError({Finding{true, message, file, 0, 0, ""}});
}

/// Whether a file's name is one a space's file may have: no folder, nothing hidden. @param name It. @return true if so.
bool isFileName(std::string_view name) {
	constexpr std::string_view end = ".lisp";
	if(!name.ends_with(end) || name.size() > 80 || name.size() == end.size()) return false;
	return std::ranges::all_of(name.substr(0, name.size() - end.size()), [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
	});
}

/// Checks files against the limits. @param files They. @param limits The limits.
void expectBounded(const Files& files, const Limits& limits) {
	if(files.empty()) fail("", "a space has at least one file");
	if(files.size() > limits.files) fail("", "a space has at most " + std::to_string(limits.files) + " files");
	std::size_t bytes = 0;
	for(const auto& [name, text] : files) {
		if(!isFileName(name))
			fail(name, "a space's file is called by letters, digits, - and _, and ends in .lisp: it has no folders");
		if(name == ownFile) fail(name, "this name is taken: what a space is, isn't its files' to say");
		bytes += text.size();
	}
	if(bytes > limits.programBytes)
		fail("", "a space's files hold at most " + std::to_string(limits.programBytes >> 10U) + " KiB together");
}

/// What a file is called without its last name. @param ns Its `ns` form's text, whatever stands above it.
/// @param file It. @return `osteria.spaces.kitchen` for `(ns osteria.spaces.kitchen.prep)`; "" if it has no such name.
std::string placeIn(const std::string& ns, const std::string& file) {
	const std::vector<server::Form> forms = server::formsOfFile(ns, file);
	if(forms.empty()) return "";
	const std::string name = server::namespaceParts(forms.front()).name;
	const std::size_t last = name.rfind('.');
	return last == std::string::npos ? "" : name.substr(0, last);
}

/// A word a space may define with, and what of it. Every other word of a server is refused: a word that is new to
/// servers is refused until it is written here.
constexpr auto mayDefine =
    std::to_array<std::string_view>({"defmodel", "defquery", "defcommand", "defworker", "defjob", "defrule"});

/// Why a word isn't a space's. @param word The word. @return A sentence.
std::string whyNot(const std::string& word) {
	static const std::map<std::string, std::string, std::less<>> reasons = {
	    {"defserver", "a space is no server of its own"},
	    {"defrole", "a space can't say who is who: its people are those the server says"},
	    {"defroute", "a space has no route: only its people reach it"},
	    {"deftopic", "a space tells nobody else: it has no topic"},
	    {"defmiddleware", "a space stands before nobody's calls: it has no middleware"},
	    {"defconnection", "a space calls no other system"},
	    {"defresource", "a space has its own records and no other resource"},
	    {"defsecret", "a space keeps no secret"},
	    {"defworkflow", "a space's work is workers and jobs: it has no workflow"},
	};
	const auto reason = reasons.find(word);
	return reason == reasons.end() ? "a space can't have a " + word : reason->second;
}

/// Finds what a space's program says that isn't its to say. @param program It. @return What was found.
std::vector<Finding> beyond(const server::Program& program) {
	std::vector<Finding> found;
	const auto say = [&](const server::Definition& definition, const std::string& why) {
		found.push_back({true, why, definition.file, definition.line, definition.column, definition.name});
	};
	for(const std::string_view word :
	    {"defrole", "defroute", "deftopic", "defmiddleware", "defconnection", "defresource", "defsecret", "defworkflow",
	     "defserver", "defmodel", "defquery", "defcommand", "defworker", "defjob", "defrule"})
		for(const server::Definition* definition : program.all(word))
			if(definition->file != ownFile && !std::ranges::contains(mayDefine, word))
				say(*definition, whyNot(definition->kind));
	for(const server::Rule& rule : program.rules())
		if(rule.file != ownFile && rule.says == server::Rule::Kind::May)
			say(rule, "a space has no :may rule: its people do everything in it, and nobody else anything. A rule "
			          "with :always or :never says what must hold of its own records");
	return found;
}

/// The file a space has besides its people's: what bounds it, and that they may do everything in it.
/// @param place The namespace its files are in. @param making What it is. @param limits The limits. @return Its text.
std::string ownText(const std::string& place, const Making& making, const Limits& limits) {
	const server::Bounds& shared = making.with->bounds();
	const std::string runMs = std::to_string(std::min(limits.runMs, shared.runMs));
	const std::string rows = std::to_string(std::min<std::size_t>(shared.queryRows, 1000));
	std::string text = "(ns " + place + ".space)\n\n";
	text += "(defserver space \"What " + making.name + " made for itself.\"\n  :limits {:runMs " + runMs +
	        " :operations 2000000 :memoryMb 16 :queryRows " + rows + " :listRows " +
	        std::to_string(std::min<std::size_t>(shared.listRows, 100)) + " :bodyKb " + std::to_string(shared.bodyKb) +
	        " :watches " + std::to_string(shared.watches) + " :runsPerMinute " + std::to_string(shared.runsPerMinute) +
	        "})\n\n";
	text += "(defresource main \"Its own records.\" :is store)\n\n";
	text += "(defrole " + making.role + " \"Its people.\" :from code)\n\n";
	text += "(defrule itsPeopleDoAll \"Its people read and do everything in it.\"\n  :who " + making.role +
	        " :may [read run] :on all)\n";
	return text;
}

} // namespace

Files filesIn(const json& given, const Limits& limits) {
	if(!given.is_object()) fail("", "files are texts, by their names: {\"prep.lisp\": \"(ns ...)\"}");
	if(given.size() > limits.files) fail("", "a space has at most " + std::to_string(limits.files) + " files");
	Files files;
	for(const auto& [name, text] : given.items()) {
		if(!text.is_string()) fail(isFileName(name) ? name : "", "a file is its text");
		files.emplace(name, text.get<std::string>());
	}
	expectBounded(files, limits);
	return files;
}

Files filesOf(const std::filesystem::path& folder, const Limits& limits) {
	Files files;
	std::error_code error;
	for(const fs::directory_entry& entry : fs::directory_iterator(folder, error)) {
		const std::string name = entry.path().filename().string();
		if(name.starts_with('.') || name.ends_with(".cases.lisp") || name.ends_with(".md")) continue;
		if(entry.is_symlink(error) || !entry.is_regular_file(error))
			fail(name, "a space holds plain files: no folder and no link");
		if(entry.file_size(error) > limits.programBytes || files.size() > limits.files)
			fail(name, "a space's files are too many or too large");
		const std::ifstream in(entry.path(), std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		if(!in) fail(name, "it can't be read");
		files.emplace(name, text.str());
	}
	if(error) fail(folder.filename().string(), "it can't be read");
	expectBounded(files, limits);
	return files;
}

json asJson(const Files& files) {
	json made = json::object();
	for(const auto& [name, text] : files) made[name] = text;
	return made;
}

std::shared_ptr<const server::Program> build(const Files& files, const Making& making, const Limits& limits) {
	expectBounded(files, limits);
	json theirs = server::readTexts(files);
	std::string place;
	for(const auto& [file, definitions] : theirs.items()) {
		const std::string said = placeIn(definitions.begin().value().get<std::string>(), file);
		if(said.empty() || (!place.empty() && said != place))
			fail(file, "the files of a space are named alike: (ns app.spaces.kitchen.prep)");
		place = said;
	}
	json program = server::readTexts({{ownFile, ownText(place, making, limits)}});
	for(auto& [file, definitions] : theirs.items()) program[file] = std::move(definitions);

	server::Around around;
	for(const auto& [name, query] : making.with->queries())
		if(making.with->offers(query, making.as)) around.queries.insert(name);
	for(const auto& [name, command] : making.with->commands())
		if(making.with->offers(command, making.as)) around.commands.insert(name);
	const server::Viewer people{.id = making.name, .roles = making.as, .way = "space"};
	for(const server::Definition* topic : making.with->all("deftopic"))
		if(people.hasOneOf(topic->options.at("who").get<std::vector<std::string>>())) around.topics.insert(topic->name);
	around.as = making.role;
	const json document = {{"format", server::serverFormat}, {"version", 1}, {"program", std::move(program)}};
	auto made = std::make_shared<const server::Program>(document, making.commit, around);
	std::vector<Finding> wrong = beyond(*made);
	if(!wrong.empty()) throw ProgramError(std::move(wrong));
	return made;
}

} // namespace affresco::spaces
