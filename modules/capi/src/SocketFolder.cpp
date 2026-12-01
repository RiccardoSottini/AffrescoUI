/// @file
/// @brief The C API's socket folder, made private as the apps make theirs: a folder another user made or links to
/// would let that user replace the screen's socket.

#include "Handle.hpp"

#include <system_error>

#ifndef _WIN32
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
	struct stat info{};
	if(lstat(folder.c_str(), &info) != 0) return;
	if(!S_ISDIR(info.st_mode) || info.st_uid != getuid())
		throw Failure{AFR_ERROR_STATE, folder.string() + " is not a directory owned by this user"};
	chmod(folder.c_str(), S_IRWXU); // as the apps do: a folder of an earlier run, at 0755, ends at 0700
#endif
}

} // namespace affresco::capi
