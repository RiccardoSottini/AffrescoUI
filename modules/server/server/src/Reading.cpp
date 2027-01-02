/// @file
/// readServer(): from an entry file and what it requires to the document's source (Program.hpp).

#include "affresco/server/Forms.hpp"
#include "affresco/server/Reading.hpp"

#include <affresco/core/Folders.hpp>
#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace affresco::server {

namespace fs = std::filesystem;

namespace {

/// Fails about a whole file. @param file The file. @param message What is wrong.
[[noreturn]] void failFile(const std::string& file, const std::string& message) {
	throw ProgramError({{true, message, file, 1, 1, ""}});
}

/// Reads a file, within the limits. @param path The file. @param name Its name, for errors. @return Its text.
std::string contentOf(const fs::path& path, const std::string& name) {
	std::error_code error;
	const std::uintmax_t size = fs::file_size(path, error);
	if(error) failFile(name, "it can't be read");
	if(size > ProgramLimits::fileBytes) failFile(name, "a file holds at most 1 MiB");
	const std::ifstream in(path, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	if(!in) failFile(name, "it can't be read");
	return text.str();
}

/// Puts a file's definitions in a document's program. @param program It. @param file The file. @param text Its text.
void place(json& program, const std::string& file, const std::string& text) {
	const auto [area, name] = areaAndName(file);
	json& place = area.empty() ? program[name] : program[area][name];
	place = json::object();
	for(const auto& [definition, source] : sourcesOf(text, file)) {
		if(place.contains(definition)) failFile(file, "\"" + definition + "\" is defined twice");
		place[definition] = source;
	}
}

/// Follows what files require.
class Reader {
public:
	/// Starts one. @param folder The server's folder.
	explicit Reader(fs::path folder) : folder_(std::move(folder)) {}

	/// Reads a file and what it requires, once. @param file The file, from the server's folder. @param from The form
	/// that requires it.
	void read(const std::string& file, const Form& from) {
		if(const auto on = std::ranges::find(open_, file); on != open_.end()) {
			std::string chain;
			for(auto it = on; it != open_.end(); ++it) chain += *it + " requires ";
			failAt(from, "", "these files require each other in a circle: " + chain + file);
		}
		if(texts_.contains(file)) return;
		if(texts_.size() == ProgramLimits::files) failAt(from, "", "a server has at most 512 files");
		if(!isWithin(folder_ / file, folder_))
			failAt(from, "", file + " is a link that leads out of the server's folder");
		const std::string text = contentOf(folder_ / file, file);
		texts_.emplace(file, text);
		order_.push_back(file);
		open_.push_back(file);
		for(const Form& required : requiredBy(text, file))
			for(const std::string& next : filesOf(required)) read(next, required);
		open_.pop_back();
	}
	/// The document's source. @return It.
	[[nodiscard]] json document() const {
		json program = json::object();
		for(const std::string& file : order_) place(program, file, texts_.at(file));
		return {{"format", serverFormat}, {"version", 1}, {"program", std::move(program)}};
	}

private:
	/// What a file requires. @param text Its text. @param file Its name. @return The names, as forms.
	std::vector<Form> requiredBy(const std::string& text, const std::string& file) {
		const std::vector<Form> forms = formsOfFile(text, file);
		if(forms.empty() || !forms.front().text.starts_with("(ns "))
			failFile(file, "a file of a server starts with its name: (ns app.server.area.file)");
		const NamespaceParts parts = namespaceParts(forms.front());
		if(own_.empty()) { // the entry: the folder's own name is its name without the last part
			own_ = parts.name;
			own_.erase(std::min(own_.rfind('.'), own_.size()));
		}
		return parts.required;
	}
	/// The files a required name means. @param required The name. @return A file, or every file of an area.
	std::vector<std::string> filesOf(const Form& required) const {
		if(required.text.starts_with("clojure.")) return {};
		if(!required.text.starts_with(own_ + "."))
			failAt(required, "", "a server requires only its own files: " + own_ + ".menu.service");
		const std::string path = pathOf(required, own_);
		std::error_code error;
		if(fs::is_regular_file(folder_ / (path + ".lisp"), error)) return {path + ".lisp"};
		if(!fs::is_directory(folder_ / path, error))
			failAt(required, "", "there is no " + path + ".lisp and no folder " + path);
		if(!isWithin(folder_ / path, folder_))
			failAt(required, "", path + " is a link that leads out of the server's folder");
		std::vector<std::string> files;
		for(const fs::directory_entry& entry : fs::directory_iterator(folder_ / path, error)) {
			const std::string name = entry.path().filename().string();
			if(name.ends_with(".lisp") && !name.ends_with(".cases.lisp"))
				files.push_back(std::string(path).append("/").append(name));
		}
		if(files.empty()) failAt(required, "", "the folder " + path + " has no file");
		std::ranges::sort(files);
		return files;
	}

	fs::path folder_;                          ///< The server's folder.
	std::string own_;                          ///< The namespace of the server's folder: `shop.server`.
	std::map<std::string, std::string> texts_; ///< The files read.
	std::vector<std::string> order_;           ///< They, in the order met.
	std::vector<std::string> open_;            ///< The files whose requirements are being read.
};

} // namespace

std::pair<std::string, std::string> areaAndName(const std::string& file) {
	const std::size_t slash = file.rfind('/');
	if(slash == std::string::npos) return {"", file};
	return {file.substr(0, slash), file.substr(slash + 1)};
}

std::string pathOf(const Form& required, const std::string& own) {
	std::string path = required.text.substr(own.size() + 1);
	const auto fits = [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
		       c == '.';
	};
	if(path.empty() || path.starts_with('.') || path.ends_with('.') || path.contains("..") ||
	   !std::ranges::all_of(path, fits))
		failAt(required, "",
		       "a file's name is letters, digits, - and _, with one dot between two, as in " + own + ".menu");
	std::ranges::replace(path, '.', '/');
	return path;
}

NamespaceParts namespaceParts(const Form& form) {
	const std::vector<Form> items = inside(form);
	if(items.size() < 2 || !items[1].isWord()) failAt(form, "ns", "expected (ns app.server.area.file)");
	NamespaceParts parts{items[1].text, {}, {}};
	for(std::size_t i = 2; i < items.size(); ++i) {
		if(items[i].starts('"')) continue; // its sentence
		const std::vector<Form> clause = inside(items[i]);
		if(clause.empty() || clause.front().text != ":require") failAt(items[i], "ns", "expected (:require name...)");
		for(std::size_t at = 1; at < clause.size(); ++at) {
			const std::vector<Form> vector =
			    clause[at].starts('[') ? inside(clause[at]) : std::vector<Form>{clause[at]};
			if(vector.empty() || !vector.front().isWord())
				failAt(clause[at], "ns", "expected the name of a file or an area");
			parts.required.push_back(vector.front());
			if(vector.size() > 1) parts.named.push_back(clause[at]);
		}
	}
	return parts;
}

std::vector<std::pair<std::string, std::string>> sourcesOf(const std::string& text, const std::string& file) {
	std::vector<std::pair<std::string, std::string>> sources;
	const std::vector<Form> forms = formsOfFile(text, file);
	std::size_t end = 0;
	if(!forms.empty() && forms.front().text.starts_with("(ns ")) {
		end = text.find(forms.front().text) + forms.front().text.size();
		sources.emplace_back(lisp::namespaceEntry, text.substr(0, end));
	}
	try {
		for(lisp::Entry& entry : lisp::splitEntries(text.substr(end), file))
			sources.emplace_back(std::move(entry.name), std::move(entry.text));
	} catch(const lisp::LispError& error) {
		const auto lines =
		    static_cast<std::size_t>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(end), '\n'));
		throw ProgramError({{true, error.message(), file, error.line() + lines, error.column(), error.definition()}});
	}
	return sources;
}

std::filesystem::path entryOf(const std::filesystem::path& given) {
	if(given.filename().string().ends_with(".server.lisp")) return given;
	const fs::path file = fs::is_directory(given) ? notation::namedDocument(given, "app") : given;
	const std::string name = file.generic_string();
	const json app = notation::readDocument(contentOf(file, name), file);
	const json server = app.is_object() ? app.value("server", json()) : json();
	if(!server.is_string()) failFile(name, "the app has no :server");
	fs::path entry = file.parent_path() / server.get<std::string>();
	if(!isWithin(entry, file.parent_path())) failFile(name, "the app's :server is outside the app's folder");
	return entry;
}

json readTexts(const std::map<std::string, std::string>& texts) {
	registerServerForms();
	if(texts.size() > ProgramLimits::files) failFile("", "a server has at most 512 files");
	json program = json::object();
	for(const auto& [file, text] : texts) {
		if(text.size() > ProgramLimits::fileBytes) failFile(file, "a file holds at most 1 MiB");
		if(!file.ends_with(".lisp")) failFile(file, "a file of a server is a .lisp file");
		const std::vector<Form> forms = formsOfFile(text, file);
		if(forms.empty() || !forms.front().text.starts_with("(ns "))
			failFile(file, "a file of a server starts with its name: (ns app.server.area.file)");
		place(program, file, text);
	}
	return program;
}

json readServer(const std::filesystem::path& entry) {
	registerServerForms();
	Reader reader(entry.parent_path());
	const std::string file = entry.filename().string();
	reader.read(file, Form{"", file, 1, 1});
	return reader.document();
}

} // namespace affresco::server
