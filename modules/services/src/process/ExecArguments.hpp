#pragma once

/// @file
/// @brief The words and environment a program is started with on POSIX, as the pointer arrays posix_spawn and execve
/// take, made once per start (Process.cpp, Pty.cpp).

#ifndef _WIN32

#include <affresco/services/Program.hpp> // Launch

#include <optional>
#include <string>
#include <utility>
#include <vector>

// With C linkage, as the C libraries that do declare it (glibc, Emscripten) give it, whichever declaration comes first
extern "C" {
/// @brief The environment a program gets by default: POSIX's own variable, which not every C library's unistd.h
/// declares.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables,readability-redundant-declaration)
extern char** environ;
}

namespace affresco::services {

/// @brief A launch's program, folder, words and environment, with the pointers into them, made before fork or spawn
/// (a child after fork may only call what is safe in a signal handler).
struct ExecArguments {
	std::string program;                             ///< The program's path.
	std::string directory;                           ///< Where it starts, or empty.
	std::vector<std::string> words;                  ///< Its name, then its arguments.
	std::optional<std::vector<std::string>> entries; ///< Its environment, or none for the host's.
	std::vector<char*> argv;                         ///< Pointers into words, ended by nullptr.
	std::vector<char*> environment;                  ///< Pointers into entries, ended by nullptr.

	/// @brief Prepares a launch.
	/// @param launch The launch.
	/// @param given Its environment, or std::nullopt for the host's (environ, as it is when the program starts).
	ExecArguments(const Launch& launch, std::optional<std::vector<std::string>> given)
	    : program(launch.program.string()), directory(launch.directory.string()), words{program},
	      entries(std::move(given)) {
		words.insert(words.end(), launch.arguments.begin(), launch.arguments.end());
		for(std::string& word : words) argv.push_back(word.data());
		argv.push_back(nullptr);
		if(entries)
			for(std::string& entry : *entries) environment.push_back(entry.data());
		environment.push_back(nullptr);
	}

	/// @brief The environment to start with: the one given, or the host's.
	/// @return The pointers, ended by nullptr.
	[[nodiscard]] char** envp() noexcept { return entries ? environment.data() : environ; }
};

/// @brief The host's environment, copied.
/// @return Its entries.
[[nodiscard]] inline std::vector<std::string> hostEnvironment() {
	std::vector<std::string> entries;
	for(char** entry = environ; *entry; ++entry) entries.emplace_back(*entry);
	return entries;
}

} // namespace affresco::services

#endif
