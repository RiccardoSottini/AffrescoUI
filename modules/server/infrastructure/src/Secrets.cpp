/// @file
/// Reading secrets (Secrets.hpp).

#include "Secrets.hpp"

#include "GitIndex.hpp"

#include <affresco/core/Portable.hpp>
#include <affresco/data/Model.hpp>
#include <affresco/notation/Notation.hpp>

#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <system_error>
#include <utility>

namespace affresco::infrastructure {

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t largest = 64U << 10U;                    ///< The most bytes of a file of secrets.
constexpr std::string_view variablePrefix = "AFFRESCOUI_SECRET_"; ///< Before a secret's name, in the environment.

/// Reads a small file. @param file The file. @return Its text, or std::nullopt.
std::optional<std::string> smallFile(const fs::path& file) {
	std::error_code error;
	if(!fs::is_regular_file(file, error) || fs::file_size(file, error) > largest || error) return std::nullopt;
	const std::ifstream in(file, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	return in ? std::optional(text.str()) : std::nullopt;
}

/// Refuses a file of secrets that others can read, or that git keeps. @param file The file.
void refuseOpen(const fs::path& file) {
	const std::string named = "the secrets' file " + file.generic_string();
#ifndef _WIN32 // Windows keeps who may read a file elsewhere: a file in a person's own folder is theirs
	std::error_code error;
	const fs::perms others = fs::perms::group_all | fs::perms::others_all;
	if((fs::status(file, error).permissions() & others) != fs::perms::none || error)
		throw DocumentError(named + " can be read by others on this machine: run chmod 600 on it");
#endif
	const std::optional<bool> tracked = isTracked(file);
	if(!tracked) throw DocumentError(named + " is in a repository whose index can't be read: git may keep it");
	if(*tracked)
		throw DocumentError(named + " is tracked by git: take it out with git rm --cached, add it to .gitignore, and "
		                            "change every secret in it");
}

/// The secrets of a file: `{:paymentsKey "..."}`. @param file The file. @return They; none if there is no file.
std::map<std::string, std::string> fromFile(const fs::path& file) {
	std::error_code error;
	if(!fs::exists(file, error)) return {};
	refuseOpen(file);
	const std::string shape = "the secrets' file " + file.generic_string() + " is a map: {:name \"value\"}";
	const std::optional<std::string> text = smallFile(file);
	if(!text) throw DocumentError(shape);
	json read;
	try {
		read = notation::read(*text, notation::Notation::Lisp);
	} catch(const std::exception&) { // its message may hold a part of the file
		throw DocumentError(shape);
	}
	if(!read.is_object()) throw DocumentError(shape);
	std::map<std::string, std::string> secrets;
	for(const auto& [name, value] : read.items()) {
		if(!value.is_string()) throw DocumentError(shape);
		secrets.emplace(name, value.get<std::string>());
	}
	return secrets;
}

/// The secrets of a folder, a file for each. @param folder The folder. @param mayLeadTo See openSecrets().
/// @return What gives them.
Secrets fromFolder(fs::path folder, std::function<bool(const fs::path& file)> mayLeadTo) {
	return [folder = std::move(folder),
	        mayLeadTo = std::move(mayLeadTo)](const std::string& name) -> std::optional<std::string> {
		if(!data::isName(name) || !mayLeadTo(folder / name)) return std::nullopt;
		std::optional<std::string> text = smallFile(folder / name);
		if(!text) return std::nullopt;
		while(text->ends_with('\n') || text->ends_with('\r')) text->pop_back(); // as an editor or `echo` leaves it
		return text;
	};
}

} // namespace

Secrets openSecrets(const json& where, const std::filesystem::path& app,
                    std::function<bool(const std::filesystem::path& file)> mayLeadTo) {
	if(where.is_null()) return [](const std::string& name) { return std::optional("secret-of-" + name); };
	const std::string type = where.at("type");
	if(type == "files") return fromFolder(app / where.at("value").get<std::string>(), std::move(mayLeadTo));
	if(type == "store") // the provider's tools hand each process its own, as variables
		return [](const std::string& name) { return environmentVariable(std::string(variablePrefix) + name); };
	const auto kept = std::make_shared<const std::map<std::string, std::string>>(
	    fromFile(app / where.at("value").get<std::string>()));
	return [kept](const std::string& name) -> std::optional<std::string> {
		const auto found = kept->find(name);
		return found == kept->end() ? std::nullopt : std::optional(found->second);
	};
}

} // namespace affresco::infrastructure
