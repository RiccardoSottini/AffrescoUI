/// @file
/// pages::EngineFiles: finds the browser build's files by their names.

#include "affresco/pages/EngineFiles.hpp"

#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace affresco::pages {

namespace {

/// What the build calls the engine's program.
constexpr std::string_view program = "affrescoui_launcher";
/// The fewest digits of the hash in a file's name.
constexpr std::size_t leastDigits = 12;

/// Reads a file whole.
/// @param file The file.
/// @return Its bytes; nullptr if it isn't there, or is empty.
std::shared_ptr<const std::string> bytesOf(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	std::string bytes((std::istreambuf_iterator<char>(in)), {});
	return bytes.empty() ? nullptr : std::make_shared<const std::string>(std::move(bytes));
}

/// Whether a file is the program's, with a hash of its contents in its name ("program.0123456789ab.wasm").
/// @param name The file's name.
/// @param extension What it ends with (".wasm").
/// @return true if so.
bool isBuilt(std::string_view name, std::string_view extension) {
	if(!name.starts_with(program) || !name.ends_with(extension)) return false;
	name.remove_prefix(program.size());
	if(name.size() < 1 + leastDigits + extension.size() || name.front() != '.') return false;
	return name.substr(1, name.size() - 1 - extension.size()).find_first_not_of("0123456789abcdef") ==
	       std::string_view::npos;
}

} // namespace

EngineFiles EngineFiles::read(const std::filesystem::path& site) {
	static constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kinds{
	    {{".js", "text/javascript; charset=utf-8"},
		 {".wasm", "application/wasm"},
		 {".data", "application/octet-stream"}}};
	EngineFiles engine;
	std::error_code error;
	for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(site, error)) {
		const std::string name = entry.path().filename().string();
		for(const auto& [extension, type] : kinds) {
			if(!isBuilt(name, extension)) continue;
			WebFile file{.type = std::string(type), .bytes = bytesOf(entry.path())};
			if(!file.bytes) continue;
			file.smaller = bytesOf(site / (name + ".gz"));
			file.smallest = bytesOf(site / (name + ".br"));
			const std::string address = std::string(path) + name;
			if(!engine.names.emplace(std::string(program) + std::string(extension), address).second)
				throw std::runtime_error(site.string() + " holds the engine twice: build it again, in an empty folder");
			engine.files.emplace(address, std::move(file));
		}
	}
	if(engine.names.size() != kinds.size())
		throw std::runtime_error(site.string() + " doesn't hold the browser build: make it with tools/web/build.sh, "
		                                         "and name its folder \"site\"");
	return engine;
}

} // namespace affresco::pages
