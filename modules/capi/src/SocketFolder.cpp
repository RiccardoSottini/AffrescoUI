/// @file
/// @brief The C API's socket folder, made private as the apps make theirs: a folder another user made or links to
/// would let that user replace the screen's socket.

#include "Handle.hpp"

#include <system_error>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace affresco::capi {

void prepareSocketFolder(const std::filesystem::path& folder) {
	std::error_code error;
	std::filesystem::create_directories(folder, error); // if it fails, listening there reports why
#ifdef _WIN32
	// Windows: a link or a junction is refused; who owns the folder isn't checked here (the apps check it).
	const std::filesystem::file_status status = std::filesystem::symlink_status(folder, error);
	if(error || !std::filesystem::exists(status)) return;
	if(!std::filesystem::is_directory(status))
		throw Failure{AFR_ERROR_STATE, folder.string() + " is not a directory owned by this user"};
#else
	// The folder is checked and tightened through one descriptor, opened without following a link: checking the path
	// and then changing it by name would let a link put in its place meanwhile take the change.
	const int descriptor = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if(descriptor < 0) {
		// A link (ELOOP, or EMLINK on some systems) or not a folder is refused; any other error, listening reports
		const bool refused = errno == ELOOP || errno == EMLINK || errno == ENOTDIR;
		if(!refused) return;
		throw Failure{AFR_ERROR_STATE, folder.string() + " is not a directory owned by this user"};
	}
	struct stat info{};
	const bool owned = fstat(descriptor, &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == getuid();
	if(owned) fchmod(descriptor, S_IRWXU); // as the apps do: a folder of an earlier run, at 0755, ends at 0700
	close(descriptor);
	if(!owned) throw Failure{AFR_ERROR_STATE, folder.string() + " is not a directory owned by this user"};
#endif
}

} // namespace affresco::capi
