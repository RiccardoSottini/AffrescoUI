#pragma once

/// @file
/// @brief detail::writeStateFile: writes a screen's "persist" state file, readable by this user only when it is new;
/// detail::makePrivateFolders: makes the folders a screen's data goes in, this user's only when they are new.

#include <algorithm>
#include <filesystem>
#include <cstddef>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace affresco::detail {

/// @brief Writes a screen's "persist" state file, replacing what it holds.
///
/// The state is the screen's, as its history is, so a new file is its owner's only (`0600`) whatever the process's
/// umask, as the history's files are. A file that is already there keeps its permissions. It is written through
/// the descriptor opened here, which never follows a link and must be a plain file of this user: the data folder may
/// sit in a shared place, and a link planted in the state file's place would have the state written over its target.
/// @param file The file; its folder must exist.
/// @param text What it holds.
/// @return Whether it was written; false for a link or anything but a plain file of this user.
[[nodiscard]] inline bool writeStateFile(const std::filesystem::path& file, const std::string& text) {
#ifndef _WIN32
	const int descriptor = ::open(file.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if(descriptor < 0) return false;
	struct stat status{};
	bool written = ::fstat(descriptor, &status) == 0 && S_ISREG(status.st_mode) && status.st_uid == ::geteuid() &&
	               ::ftruncate(descriptor, 0) == 0;
	for(std::size_t offset = 0; written && offset < text.size();) {
		const ::ssize_t count = ::write(descriptor, text.data() + offset, text.size() - offset);
		if(count < 0 && errno == EINTR) continue;
		written = count > 0;
		offset += written ? static_cast<std::size_t>(count) : 0;
	}
	return ::close(descriptor) == 0 && written;
#else
	std::error_code error;
	if(std::filesystem::is_symlink(file, error)) return false;
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	return static_cast<bool>(out << text);
#endif
}

/// @brief Makes a folder for a screen's data and the folders above it that are missing, as
/// std::filesystem::create_directories() does, each new one its owner's only (`0700`) whatever the process's umask,
/// as the history's folder is: the data folder holds the person's history, state, data and decisions. A folder that is
/// already there keeps its permissions, as a state file does.
/// @param folder The folder.
/// @param error Set if a folder can't be made; a folder another process makes meanwhile is no error.
inline void makePrivateFolders(const std::filesystem::path& folder, std::error_code& error) {
	error.clear();
	std::vector<std::filesystem::path> missing; // the folders to make, found deepest first
	std::error_code ignored;                    // a folder that can't be looked at is reported when it is made
	for(std::filesystem::path at = folder; !at.empty() && !std::filesystem::exists(at, ignored);
	    at = at.parent_path()) {
		missing.push_back(at);
		if(at == at.parent_path()) break; // a root
	}
	std::ranges::reverse(missing); // each folder made inside one already there
	for(const std::filesystem::path& at : missing) {
#ifndef _WIN32
		// Made 0700 at once (the umask can only take from it), so it is never anyone else's for a moment; then set to
		// exactly 0700 through a descriptor, which never follows a link planted in its place meanwhile
		if(::mkdir(at.c_str(), S_IRWXU) != 0) {
			if(errno == EEXIST) continue; // made meanwhile by someone else: theirs keeps its permissions
			error = std::error_code(errno, std::generic_category());
			return;
		}
		const int descriptor = ::open(at.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if(descriptor >= 0) {
			static_cast<void>(::fchmod(descriptor, S_IRWXU)); // made, and usable as it is if this fails
			::close(descriptor);
		}
#else
		if(!std::filesystem::create_directory(at, error)) {
			if(error) return;
			continue; // made meanwhile by someone else: theirs keeps its permissions
		}
		std::filesystem::permissions(at, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace,
		                             ignored); // made, and usable as it is if this fails
#endif
	}
	if(!std::filesystem::is_directory(folder, ignored) && !error)
		error = std::make_error_code(std::errc::not_a_directory); // a file in its place
}

} // namespace affresco::detail
