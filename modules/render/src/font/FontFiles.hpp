/// @file
/// Font files in memory, shared between the fonts that use them.

#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace affresco::detail {

/// Takes a file out of memory, for std::unique_ptr.
struct FileUnmapper {
	std::size_t size = 0; ///< Its size, in bytes.
	/// Takes it out.
	/// @param address Where it is.
	void operator()(void* address) const noexcept;
};

/// The bytes of a font file. FreeType and HarfBuzz point into them, so they never change once read.
struct FontFile {
	std::span<const unsigned char> bytes;         ///< The whole file, in one of the two below.
	std::vector<unsigned char> copied;            ///< The copy of a file that was read.
	std::unique_ptr<void, FileUnmapper> mapped{}; ///< A file that is mapped instead (FontFiles).
};

/// Reads font files, and shares a file's bytes between the fonts that use it at the same time (one file at
/// several sizes, or the same fallback for several fonts).
///
/// It doesn't own the files: each lives as long as a font that uses it. Main thread only, like the fonts.
class FontFiles {
public:
	/// Files to map into memory rather than copy, so that only the parts used are read: for large fonts that never
	/// change. Only the system's may be named, as a mapped file that is changed or cut short ends the program.
	/// @param mapped Them; empty to copy every file.
	explicit FontFiles(std::vector<std::filesystem::path> mapped = {}) : mapped_(std::move(mapped)) {}

	/// The largest font file read, in bytes. Large CJK collections are about 100 MiB.
	static constexpr std::size_t largestFile = std::size_t{256} << 20;

	/// Reads a file, or shares it if a font uses it already.
	/// @param path The file: a regular file of at most largestFile bytes.
	/// @return Its bytes.
	/// @throws std::runtime_error If it isn't a regular file, is larger, or can't be read.
	[[nodiscard]] std::shared_ptr<const FontFile> read(const std::filesystem::path& path);
	/// The memory of the files fonts use now, each counted once. A mapped one takes none that counts against a limit:
	/// the system reads its parts as they are used, and drops them by itself when memory is short.
	/// @return It, in bytes.
	[[nodiscard]] std::size_t bytes() const noexcept;

private:
	/// Maps a file, if it is one of mapped_.
	/// @param path The file.
	/// @param size Its size, in bytes.
	/// @param file What holds it from then on.
	/// @return Whether it is mapped: false to read it instead.
	[[nodiscard]] bool map(const std::filesystem::path& path, std::size_t size, FontFile& file) const;

	std::vector<std::filesystem::path> mapped_;                            ///< See the constructor.
	std::map<std::filesystem::path, std::weak_ptr<const FontFile>> files_; ///< By path; expired ones are dropped.
};

} // namespace affresco::detail
