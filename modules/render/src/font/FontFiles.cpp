/// @file
/// Reading font files, or mapping them (font/FontFiles.hpp).

#include "font/FontFiles.hpp"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <string>
#include <system_error>

namespace affresco::detail {

std::shared_ptr<const FontFile> FontFiles::read(const std::filesystem::path& path) {
	const std::filesystem::path key = path.lexically_normal();
	if(const auto found = files_.find(key); found != files_.end())
		if(auto file = found->second.lock()) return file;
	std::erase_if(files_, [](const auto& entry) { return entry.second.expired(); });

	// Only regular files, and not too large: a revision can name any path, such as a device that never ends
	std::error_code error;
	const bool regular = std::filesystem::is_regular_file(path, error);
	const std::uintmax_t size = regular ? std::filesystem::file_size(path, error) : 0;
	if(!regular || error) throw std::runtime_error("AffrescoUI: could not open font file " + path.string());
	if(size > largestFile)
		throw std::runtime_error("AffrescoUI: font file larger than " + std::to_string(largestFile >> 20) +
		                         " MiB: " + path.string());

	auto file = std::make_shared<FontFile>();
	if(!map(path, static_cast<std::size_t>(size), *file)) {
		std::ifstream stream(path, std::ios::binary);
		if(!stream) throw std::runtime_error("AffrescoUI: could not open font file " + path.string());
		file->copied.resize(static_cast<std::size_t>(size));
		stream.read(reinterpret_cast<char*>(file->copied.data()), static_cast<std::streamsize>(size));
		if(stream.gcount() != static_cast<std::streamsize>(size))
			throw std::runtime_error("AffrescoUI: could not read font file " + path.string());
		file->bytes = file->copied;
	}

	files_[key] = file;
	return file;
}

std::size_t FontFiles::bytes() const noexcept {
	std::size_t total = 0;
	for(const auto& [path, file] : files_)
		if(const auto alive = file.lock()) total += alive->copied.size();
	return total;
}

#ifdef _WIN32

void FileUnmapper::operator()(void* address) const noexcept { static_cast<void>(address); } // none is mapped

bool FontFiles::map(const std::filesystem::path& path, std::size_t size, FontFile& file) const {
	static_cast<void>(path);
	static_cast<void>(size);
	static_cast<void>(file);
	return false;
}

#else

void FileUnmapper::operator()(void* address) const noexcept { ::munmap(address, size); }

bool FontFiles::map(const std::filesystem::path& path, std::size_t size, FontFile& file) const {
	if(size == 0 || !std::ranges::contains(mapped_, path)) return false;
	const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC); // NOLINT(*-vararg): POSIX's
	if(descriptor < 0) return false;
	void* address = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, descriptor, 0);
	::close(descriptor);                    // the mapping keeps the file
	if(address == MAP_FAILED) return false; // NOLINT(*-cstyle-cast, *-int-to-ptr): the system's macro
	file.mapped = {address, FileUnmapper{size}};
	file.bytes = {static_cast<const unsigned char*>(address), size};
	return true;
}

#endif

} // namespace affresco::detail
