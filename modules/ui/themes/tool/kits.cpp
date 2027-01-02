/// @file
/// The build's own tool: makes the themes' files into the one JSON document the library embeds, so that no program
/// builds the kits as it starts (CMakeLists.txt runs it).
///
///     affrescoui_kits OUTPUT FOLDER FILE...
///
/// The files are named from FOLDER, in the order a document's lookups see them.

#include "Kits.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

/// Reads a whole file.
/// @param path The file.
/// @return Its text.
/// @throws std::runtime_error If it can't be read.
std::string contents(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if(!file) throw std::runtime_error("could not read " + path.string());
	return text;
}

/// Builds the files and writes what they make.
/// @param output Where it goes.
/// @param folder The folder the files are named from.
/// @param names The files.
/// @throws std::exception If one can't be read or built, or the document can't be written.
void build(const std::filesystem::path& output, const std::filesystem::path& folder, std::span<char*> names) {
	std::deque<std::string> texts; // a deque: the files' bytes stay where they are as it grows
	std::vector<affresco::themes::EmbeddedFile> files;
	files.reserve(names.size());
	for(const char* const name : names) {
		const std::string& text = texts.emplace_back(contents(folder / name));
		files.push_back({name, {reinterpret_cast<const unsigned char*>(text.data()), text.size()}});
	}
	std::ofstream file(output, std::ios::binary);
	file << affresco::themes::builtKits(files).dump();
	file.close();
	if(!file) throw std::runtime_error("could not write " + output.string());
}

} // namespace

/// Builds the kits.
/// @param argc The argument count.
/// @param argv The arguments (see the usage line at the top).
/// @return 0, 2 on missing arguments, or 1 if the kits couldn't be built, saying why.
int main(int argc, char** argv) {
	const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
	if(arguments.size() < 4) {
		std::cerr << "usage: affrescoui_kits OUTPUT FOLDER FILE...\n";
		return 2;
	}
	try {
		build(arguments[1], arguments[2], arguments.subspan(3));
	} catch(const std::exception& error) {
		std::cerr << "affrescoui_kits: " << error.what() << '\n';
		return 1;
	}
	return 0;
}
