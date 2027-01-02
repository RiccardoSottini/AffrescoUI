#pragma once
/// @file
/// Writing an app's JSON files in Lisp: the same documents, their files naming each other by their new names.

#include <affresco/core/Json.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace affresco::convert {

/// One file written in Lisp.
struct Written {
	std::filesystem::path from; ///< The JSON file, left as it is.
	std::filesystem::path to;   ///< The Lisp file.
};

/// What converting an app came to.
struct Conversion {
	std::filesystem::path opens;       ///< What to open: the app's folder, or its screen.
	std::vector<Written> files;        ///< Every file written.
	std::vector<std::string> warnings; ///< What it names that is in JSON still, one line each.
	bool history = false;              ///< Whether its screen was written from its history.
};

/// Writes an app's documents in Lisp: its manifest and entry, every screen, feature, policy, adapter and scenarios
/// file of its folder, and what they name (included parts, themes, models, first records). A folder named `json` is
/// written into the `lisp` folder beside it, with its other files; any other folder keeps its new files beside the old
/// ones. The JSON files stay as they were. Files of format version 1 are written as version 2. Signed files stay in
/// JSON: their signature is over those bytes.
///
/// What the person changed in the app is in its history, which goes on only from the very document it began with. So
/// where the data folder holds one, the app's screen is written as that document, its parts in it.
/// @param given The app's folder, its manifest, or one screen of its own.
/// @param data The data folder its history may be in.
/// @return What was written.
/// @throws std::runtime_error If nothing in it is a JSON document, a file can't be read or a Lisp file is there already
/// (nothing is written then).
[[nodiscard]] Conversion convertApp(const std::filesystem::path& given, const std::filesystem::path& data);

/// Writes one JSON file in Lisp, naming what it includes as it does.
/// @param file The file.
/// @param out The Lisp file, replaced if it is there.
/// @throws std::runtime_error If it can't be read or written.
void convertFile(const std::filesystem::path& file, const std::filesystem::path& out);

} // namespace affresco::convert
