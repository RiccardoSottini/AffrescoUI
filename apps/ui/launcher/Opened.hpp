#pragma once

/// @file
/// What affrescoui_launcher opens (host.cpp): an app's folder, its app.lisp, a screen that is its folder's app's
/// entry, or a bare screen, found and read without keeping anything on disk.

#include <affresco/format/App.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace host {

/// What the host opens.
struct Opened {
	std::filesystem::path location;         ///< The app's folder, or a bare screen file.
	bool app = false;                       ///< An app, with its app.lisp: opened with Screen::fromApp().
	affresco::format::AppManifest manifest; ///< Its manifest; a bare screen's is manifestOf() its file.
	std::filesystem::path entry;            ///< Its screen file.
	std::vector<std::string> undeclared;    ///< The capabilities its screen uses that its manifest doesn't declare.
};

/// Finds what to open and reads what it asks for, keeping nothing on disk: an app's folder or its app.lisp, a
/// screen that is its folder's app's entry (both opened as the app), or a bare screen, whose manifest declares what it
/// uses. With nothing given, the Launcher.
/// @param given The command line's file, or "".
/// @param client Which client of an app that has several (RFC 0009), or "" for the first.
/// @return What to open.
/// @throws affresco::ScreenError If it can't be read.
[[nodiscard]] Opened locate(const std::string& given, const std::string& client = {});

} // namespace host
