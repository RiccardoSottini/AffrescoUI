/// @file
/// personFile(), readPersonFile() and writePersonFile(): the person's small files beside an app's data.

#include "PersonFiles.hpp"

#include <affresco/affresco.hpp>

#include <atomic>
#include <cstdint>
#include <format>
#include <fstream>
#include <ios>
#include <random>
#include <system_error>

namespace host {

namespace {

/// Gives a folder made for the person's data their permissions alone.
/// @param folder The folder, which may exist.
/// @return false if it couldn't be made.
bool makePrivateFolder(const std::filesystem::path& folder) {
	namespace fs = std::filesystem;
	std::error_code error;
	if(folder.empty() || fs::is_directory(folder, error)) return true; // empty: the working folder
	if(folder == folder.parent_path()) return false;                   // a root that isn't there
	if(!makePrivateFolder(folder.parent_path())) return false;
	if(!fs::create_directory(folder, error) && !fs::is_directory(folder, error)) return false;
	fs::permissions(folder, fs::perms::owner_all, fs::perm_options::replace, error);
	return true;
}

/// A name no other write of a person's file uses, this process's or another's, for the file written before it is
/// renamed over the old one: a name known in advance could be put there first.
/// @param file The person's file.
/// @return `<file>.new-<random>-<count>`.
std::filesystem::path writingName(const std::filesystem::path& file) {
	static std::atomic<std::uint64_t> count{0};
	static const std::uint64_t process = [] {
		std::random_device device;
		return (std::uint64_t{device()} << 32U) ^ device();
	}();
	std::filesystem::path name = file;
	name += std::format(".new-{:016x}-{}", process, count.fetch_add(1));
	return name;
}

} // namespace

std::filesystem::path personFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                 const std::filesystem::path& entry, std::string_view kind) {
	const std::string file = std::string(kind) + ".json";
	if(!appId.empty()) return affresco::Screen::appDataDirectory(dataDirectory, appId) / file;
	std::string name = entry.filename().string();
	for(const std::string_view extension : {".json", ".lisp", ".screen"}) // either notation: the same name
		if(name.ends_with(extension)) name.resize(name.size() - extension.size());
	if(name == "index" && entry.has_parent_path()) name = entry.parent_path().filename().string();
	return dataDirectory / (name + "." + file);
}

std::optional<std::string> readPersonFile(const std::filesystem::path& file, std::size_t maxBytes) {
	namespace fs = std::filesystem;
	std::error_code error;
	const fs::file_status status = fs::symlink_status(file, error);
	if(error || status.type() != fs::file_type::regular || fs::file_size(file, error) > maxBytes || error)
		return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	if(!in) return std::nullopt; // not readable: no text, rather than an empty one
	std::string text(maxBytes + 1U, '\0');
	in.read(text.data(), static_cast<std::streamsize>(text.size()));
	text.resize(static_cast<std::size_t>(in.gcount()));
	if(text.size() > maxBytes) return std::nullopt; // it grew since its size was read
	return text;
}

bool writePersonFile(const std::filesystem::path& file, std::string_view text) {
	namespace fs = std::filesystem;
	if(!makePrivateFolder(file.parent_path())) return false;
	const fs::path written = writingName(file);
	std::error_code error;
	{
		std::ofstream out(written, std::ios::binary | std::ios::trunc);
		if(!out) return false;
		fs::permissions(written, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, error);
		out.write(text.data(), static_cast<std::streamsize>(text.size()));
		if(!out.flush()) {
			out.close();
			fs::remove(written, error);
			return false;
		}
	}
	fs::rename(written, file, error);
	if(!error) return true;
	fs::remove(written, error); // its own error must not hide the rename's
	return false;
}

} // namespace host
