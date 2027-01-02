#pragma once

/// @file
/// Whether a path stays in a folder, wherever its links lead.

#include <filesystem>
#include <system_error>

namespace affresco {

/// Whether a path leads to somewhere in a folder, or to the folder itself, once every `..` and every link is followed.
/// What isn't there yet may be asked about; a link to something that isn't there is refused, as whoever opens it to
/// write makes what it leads to. Nothing is opened.
/// @param path The path, from the current folder if it is relative.
/// @param folder The folder, likewise.
/// @return true if so; false too if the disk can't say.
[[nodiscard]] inline bool isWithin(const std::filesystem::path& path, const std::filesystem::path& folder) {
	namespace fs = std::filesystem;
	std::error_code error;
	const fs::path here = fs::current_path(error);
	if(error) return false;
	const fs::path root = fs::weakly_canonical(here / folder, error);
	if(error) return false;
	const fs::path place = fs::weakly_canonical(here / path, error);
	if(error) return false;
	fs::path passed;
	for(const fs::path& part : place) {
		passed /= part;
		const fs::file_status status = fs::symlink_status(passed, error);
		if(status.type() == fs::file_type::not_found) break; // nor is anything below it
		if(error || status.type() == fs::file_type::symlink) return false;
	}
	const fs::path from = place.lexically_relative(root);
	return !from.empty() && *from.begin() != "..";
}

} // namespace affresco
