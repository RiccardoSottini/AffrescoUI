/// @file
/// An app's clients as they are versioned with its server (Serving.hpp).

#include "Parts.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/lisp/Program.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::serving {

namespace {

namespace fs = std::filesystem;

/// The files of a client: `.lisp`, below its folder, in the order of their names. A link isn't followed.
/// @param folder The folder. @return They. @throws std::runtime_error If there are too many, or one is too large.
std::vector<fs::path> filesOf(const fs::path& folder) {
	constexpr std::size_t most = 500;
	constexpr std::uintmax_t bytes = 1U << 20U;
	std::vector<fs::path> files;
	for(const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
		if(entry.is_symlink() || !entry.is_regular_file() || entry.path().extension() != ".lisp") continue;
		const std::string name = entry.path().filename().string();
		if(name == "app.lisp" || name.ends_with(".cases.lisp") || name.ends_with(".scenario.lisp")) continue;
		if(entry.file_size() > bytes)
			throw std::runtime_error(entry.path().string() + ": too large for a client's file");
		files.push_back(entry.path());
		if(files.size() > most) throw std::runtime_error(folder.string() + ": too many files for one client");
	}
	std::ranges::sort(files);
	return files;
}

/// Reads a client: its programs under `program`, its texts under `strings`, and what its other files hold under `data`.
/// @param folder Its folder. @return Its document. @throws std::exception If a file can't be read.
json clientIn(const fs::path& folder) {
	json client = {{"program", json::object()}, {"data", json::object()}};
	for(const fs::path& file : filesOf(folder)) {
		const std::string text = textOf(file);
		const std::string name = file.lexically_relative(folder).generic_string();
		const json read = lisp::readDocument(text, file, name);
		if(!read.is_object()) throw std::runtime_error(file.string() + ": a client's data file is a map");
		if(lisp::isProgram(text)) client["program"].update(read.at("program"));
		else if(read.contains("strings")) client.merge_patch(read);
		else client["data"].merge_patch(read);
	}
	return client;
}

} // namespace

json readClients(const json& app, const fs::path& folder) {
	json clients = json::object();
	const json declared = app.value("clients", json::object());
	if(!declared.is_object()) throw std::runtime_error("the app's :clients is a map of names");
	const fs::path inside = fs::weakly_canonical(folder);
	for(const auto& [name, says] : declared.items()) {
		const json entry = says.is_object() ? says.value("entry", json()) : json();
		if(!entry.is_string()) continue; // it is made from the contract
		const fs::path file = fs::weakly_canonical(folder / entry.get<std::string>());
		const fs::path place = file.lexically_relative(inside);
		if(place.empty() || *place.begin() == "..")
			throw std::runtime_error("the client \"" + name + "\" is outside the app's folder");
		if(!fs::is_regular_file(file)) throw std::runtime_error("the client \"" + name + "\" has no " + file.string());
		clients[name] = clientIn(file.parent_path());
	}
	return clients;
}

} // namespace affresco::serving
