#pragma once

/// @file
/// The browser build of the engine (tools/web/build.sh), as a served page loads it to take itself over.

#include "affresco/pages/WebFiles.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace affresco::pages {

/// The engine's program, its WebAssembly and its data.
struct EngineFiles {
	/// Where they are on the server: a file there never changes, as its name holds a hash of it.
	static constexpr std::string_view path = "/engine/";

	std::map<std::string, WebFile, std::less<>> files{}; ///< By address.
	std::map<std::string, std::string> names{};          ///< Their addresses, by the plain names the program asks for.

	/// Reads them from the folder the build wrote its site in, with the smaller copies beside them. Nothing else of the
	/// folder is given out.
	/// @param site The folder.
	/// @return They.
	/// @throws std::runtime_error If one isn't there, or is there twice.
	[[nodiscard]] static EngineFiles read(const std::filesystem::path& site);
};

} // namespace affresco::pages
