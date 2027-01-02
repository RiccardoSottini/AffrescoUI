#pragma once

/// @file
/// The host's own windows (the permissions it asks for, the changes it shows): screens of the host's assets,
/// never the app's.

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace host {

/// The file of one of the host's windows.
/// @param folder The host's windows' folder (examples/shared/host).
/// @param name The window: "permissions" or "changes".
/// @return The window's file.
[[nodiscard]] inline std::filesystem::path hostScreenFile(const std::filesystem::path& folder, const std::string& name) {
	return folder / (name + ".screen.lisp");
}

/// Reads one of the host's windows, keeping nothing on disk: the program it is, with its includes from its own
/// folder.
/// @param file The window's file.
/// @return The screen, not yet built.
/// @throws std::runtime_error If it can't be read.
/// @throws affresco::DocumentError If it isn't a valid screen.
[[nodiscard]] inline affresco::Screen readHostScreen(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	if(!in) throw std::runtime_error("could not open the host's window " + file.string());
	return affresco::Screen::fromString(affresco::lisp::jsonText(text, file), file.parent_path());
}

} // namespace host
