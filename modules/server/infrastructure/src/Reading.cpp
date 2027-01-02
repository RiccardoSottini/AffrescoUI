/// @file
/// readInfrastructure(): from a file and those it requires to the document's source (Infrastructure.hpp).

#include "affresco/infrastructure/Infrastructure.hpp"

#include <affresco/core/Folders.hpp>
#include <affresco/server/Forms.hpp>
#include <affresco/server/Reading.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace affresco::infrastructure {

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
	if(size > SourceLimits::fileBytes) failFile(name, "a file holds at most 1 MiB");
	const std::ifstream in(path, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	if(!in) failFile(name, "it can't be read");
	return text.str();
}

/// Follows what files require.
class Reader {
public:
	/// Starts one. @param folder The infrastructure's folder.
	explicit Reader(fs::path folder) : folder_(std::move(folder)) {}

	/// Reads a file and what it requires, once. @param file Its name. @param from The form that requires it.
	void read(const std::string& file, const server::Form& from) {
		if(const auto on = std::ranges::find(open_, file); on != open_.end()) {
			std::string chain;
			for(auto it = on; it != open_.end(); ++it) chain += *it + " requires ";
			server::failAt(from, "", "these files require each other in a circle: " + chain + file);
		}
		if(program_.contains(file)) return;
		if(program_.size() == SourceLimits::files) server::failAt(from, "", "an infrastructure has at most 64 files");
		if(!isWithin(folder_ / file, folder_))
			server::failAt(from, "", file + " is a link that leads out of the infrastructure's folder");
		const std::string text = contentOf(folder_ / file, file);
		json& place = program_[file] = json::object();
		for(const auto& [name, definition] : server::sourcesOf(text, file)) {
			if(place.contains(name)) failFile(file, "\"" + name + "\" is defined twice");
			place[name] = definition;
		}
		open_.push_back(file);
		for(const server::Form& required : requiredBy(text, file)) read(fileOf(required), required);
		open_.pop_back();
	}
	/// The document's source. @return It.
	json document() { return {{"format", infrastructureFormat}, {"version", 1}, {"program", std::move(program_)}}; }

private:
	/// What a file requires. @param text Its text. @param file Its name. @return The names, as forms.
	std::vector<server::Form> requiredBy(const std::string& text, const std::string& file) {
		const std::vector<server::Form> forms = server::formsOfFile(text, file);
		if(forms.empty() || !forms.front().text.starts_with("(ns ")) return {};
		const server::NamespaceParts parts = server::namespaceParts(forms.front());
		if(own_.empty()) { // the first one's: the folder's own name is its name without the last part
			own_ = parts.name;
			own_.erase(std::min(own_.rfind('.'), own_.size()));
		}
		return parts.required;
	}
	/// The file a required name means. @param required The name. @return The file.
	[[nodiscard]] std::string fileOf(const server::Form& required) const {
		if(!required.text.starts_with(own_ + "."))
			server::failAt(required, "", "an infrastructure requires only files beside it: " + own_ + ".cloud");
		const std::string path = server::pathOf(required, own_);
		std::error_code error;
		for(const char* ending : {".lisp", ".infrastructure.lisp"})
			if(fs::is_regular_file(folder_ / (path + ending), error)) return path + ending;
		server::failAt(required, "", "there is no " + path + ".lisp");
	}

	fs::path folder_;               ///< The infrastructure's folder.
	std::string own_;               ///< The namespace of the folder: `shop.infrastructure`.
	json program_ = json::object(); ///< The files read.
	std::vector<std::string> open_; ///< The files whose requirements are being read.
};

} // namespace

json readInfrastructure(const std::filesystem::path& file) {
	registerInfrastructureForms();
	Reader reader(file.parent_path());
	const std::string name = file.filename().string();
	reader.read(name, server::Form{"", name, 1, 1});
	return reader.document();
}

} // namespace affresco::infrastructure
