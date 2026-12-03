#pragma once

/// @file
/// @brief What the files of `affrescoui strings` share (StringsCommand.cpp, StringsReport.cpp): a screen as the
/// command works on it, the text written in place in it, and what its language files hold and miss.

#include "Cli.hpp"

#include <affresco/format/Literals.hpp>

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::cli::strings {

/// @brief One of the files a screen is written in.
struct OwnFile {
	std::filesystem::path path; ///< Where it is.
	json document;              ///< What it holds.
};

/// @brief A screen as `strings` works on it.
struct App {
	std::filesystem::path entry; ///< Its screen file.
	std::vector<OwnFile> files; ///< That file and what it includes from its own folder, not what it shares with others.
	json merged;                ///< The document, its includes merged.
	OwnFile program;            ///< What its program builds, if it has one: its text is the program's, in no one file.
	format::TextVocabulary vocabulary; ///< What says which values a person reads.
};

/// @brief The merged document's "strings" section.
/// @param app The screen.
/// @return It, or an empty object.
json stringsOf(const App& app);

/// @brief Whether a member of "strings" is a language.
/// @param key The member's name.
/// @param value Its value.
/// @return Whether it is.
bool isLanguage(std::string_view key, const json& value);

/// @brief What's written in place in each of a screen's files.
/// @param app The screen.
/// @return The text found, with the file it is in.
std::vector<std::pair<const OwnFile*, format::LiteralText>> literalsOf(const App& app);

/// @brief The name to show for a file.
/// @param app The screen.
/// @param file The file.
/// @return Its path from the screen's folder.
std::string shownName(const App& app, const OwnFile& file);

/// @brief What the language files of a screen's own files hold and miss.
struct Coverage {
	std::map<std::string, std::set<std::string>> languages;  ///< The keys of each language.
	std::map<std::string, std::vector<std::string>> missing; ///< Each language's missing keys.
	std::vector<std::string> unused;                         ///< Keys nothing reads.
	bool computed = false;                                   ///< Keys are computed, so `unused` can't be told.
};

/// @brief Reads what a screen's own language files hold and miss.
/// @param app The screen.
/// @return It.
Coverage coverageOf(const App& app);

/// @brief `strings report` and `strings check`: lists what's written in place, and what the language files miss.
/// @param app The screen.
/// @param asJson Answer in JSON.
/// @param check Exit with Problems if there is anything to fix.
/// @return How it ended.
Exit report(const App& app, bool asJson, bool check);

} // namespace affresco::cli::strings
