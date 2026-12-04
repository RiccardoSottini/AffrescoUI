/// @file
/// @brief The folders the `packages` service copies (PackagesService.hpp): an app's data, for its export, and a base
/// app's files, for an install, neither following a link.

#include "packages/PackagesService.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace affresco::detail {

namespace {

namespace fs = std::filesystem;

/// @brief What a copy of an app leaves out, as the Launcher's copies do: C++, build files, scripts and hidden files.
constexpr std::array<std::string_view, 9> excludedSuffixes = {".cpp", ".hpp",   ".h",  ".c",  ".cc",
                                                              ".mm",  ".cmake", ".py", ".pyc"};

/// @brief Whether a folder of the data folder holds a history the host would read: a folder, not a link, and on POSIX
/// the person's own (SECURITY.md: one that is a link or another user's is neither read nor written).
/// @param folder The folder.
/// @return Whether it does.
bool readableHistory(const fs::path& folder) {
	std::error_code error;
	const fs::file_status status = fs::symlink_status(folder, error);
	if(error || !fs::is_directory(status)) return false; // a link's own status is never a folder's
#ifndef _WIN32
	struct stat info{};
	return ::lstat(folder.c_str(), &info) == 0 && info.st_uid == ::geteuid();
#else
	return true;
#endif
}

/// @brief Whether a copy of an app leaves a file or folder out.
/// @param name Its name.
/// @return Whether it does.
bool excluded(const std::string& name) {
	if(name.starts_with('.') || name == "CMakeLists.txt") return true;
	return std::ranges::any_of(excludedSuffixes, [&](std::string_view suffix) { return name.ends_with(suffix); });
}

} // namespace

void copyData(const fs::path& data, const std::string& id, const fs::path& into) {
	std::error_code error;
	const fs::path apps = data / "apps";
	for(fs::directory_iterator entry(apps, error), end; !error && entry != end; entry.increment(error)) {
		const std::string name = entry->path().filename().string();
		if(name != id && !name.starts_with(id + "~")) continue;
		if(!readableHistory(entry->path())) continue;
		std::error_code walking;
		for(fs::recursive_directory_iterator file(entry->path(), walking), last; !walking && file != last;
		    file.increment(walking)) {
			const fs::path relative = file->path().lexically_relative(entry->path());
			const fs::path target = into / "apps" / name / relative;
			std::error_code copying;
			if(file->is_symlink(copying)) {
				file.disable_recursion_pending();
			} else if(file->is_directory(copying)) {
				fs::create_directories(target, copying);
			} else if(relative.filename() != "lock") {
				fs::create_directories(target.parent_path(), copying);
				fs::copy_file(file->path(), target, fs::copy_options::overwrite_existing, copying);
			}
		}
	}
}

void copyFolder(const fs::path& from, const fs::path& to, const std::stop_token& stop) {
	std::error_code error;
	if(fs::is_symlink(from, error)) return; // it may lead anywhere: an app's folder holds what it holds itself
	fs::create_directories(to, error);
	if(error) throw PackagesFailure("failed", "the new app's folder can't be made");
	for(fs::directory_iterator entry(from, error), end; !error && entry != end; entry.increment(error)) {
		if(stop.stop_requested()) throw PackagesFailure("failed", "stopped");
		const std::string name = entry->path().filename().string();
		std::error_code kind;
		if(excluded(name) || entry->is_symlink(kind)) continue;
		if(entry->is_directory(kind)) {
			copyFolder(entry->path(), to / name, stop);
		} else if(entry->is_regular_file(kind)) {
			fs::copy_file(entry->path(), to / name, error);
			if(error) throw PackagesFailure("failed", "a file of the app can't be copied: " + name);
		}
	}
	if(error) throw PackagesFailure("failed", "the app's folder can't be read");
}

} // namespace affresco::detail
