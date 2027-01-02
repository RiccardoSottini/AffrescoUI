/// @file
/// Reading a repository's index (GitIndex.hpp). Its form is git's own: gitformat-index(5).

#include "GitIndex.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <system_error>

namespace affresco::infrastructure {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t statBytes = 40;             ///< Of an entry: what the file system says of the file.
constexpr std::uint32_t mostEntries = 10'000'000; ///< More files than any repository has.
constexpr std::uintmax_t largestIndex = std::uintmax_t{1} << 30U; ///< More bytes than any index has.

/// Reads an index, a part at a time, never past its end.
class Cursor {
public:
	/// Starts one. @param bytes The index.
	explicit Cursor(std::string_view bytes) : bytes_(bytes) {}
	/// A number of some bytes, the largest first. @param size How many. @return It; 0 past the end.
	std::uint32_t number(std::size_t size) {
		std::uint32_t value = 0;
		for(const char c : take(size)) value = (value << 8U) | static_cast<unsigned char>(c);
		return value;
	}
	/// Some bytes. @param size How many. @return They; none past the end, and good() is false from then on.
	std::string_view take(std::size_t size) {
		if(!good_ || size > bytes_.size() - at_) {
			good_ = false;
			return {};
		}
		at_ += size;
		return bytes_.substr(at_ - size, size);
	}
	/// A text that ends with a zero, which is taken too. @return It.
	std::string_view text() {
		const std::size_t end = good_ ? bytes_.find('\0', at_) : std::string_view::npos;
		if(end == std::string_view::npos) {
			good_ = false;
			return {};
		}
		const std::string_view found = take(end - at_);
		++at_;
		return found;
	}
	/// How much of the last path a new one leaves out, as version 4 writes it. @return It.
	std::size_t leftOut() {
		std::uint32_t byte = number(1);
		std::size_t value = byte & 0x7fU;
		while(good_ && (byte & 0x80U) != 0 && value < bytes_.size()) {
			byte = number(1);
			value = ((value + 1) << 7U) | (byte & 0x7fU);
		}
		return value;
	}
	/// Where it is. @return How many bytes were taken.
	[[nodiscard]] std::size_t at() const noexcept { return at_; }
	/// Whether everything asked for was there. @return true if so.
	[[nodiscard]] bool good() const noexcept { return good_; }

private:
	std::string_view bytes_; ///< The index.
	std::size_t at_ = 0;     ///< See at().
	bool good_ = true;       ///< See good().
};

/// The file a repository keeps its index in. @param root Its folder. @return It; empty if it isn't a repository's.
fs::path indexOf(const fs::path& root) {
	const fs::path git = root / ".git";
	std::error_code error;
	if(fs::is_directory(git, error)) return git / "index";
	if(!fs::is_regular_file(git, error)) return {};
	std::ifstream in(git); // a worktree's: "gitdir: path"
	std::string line;
	std::getline(in, line);
	constexpr std::string_view mark = "gitdir: ";
	if(!line.starts_with(mark)) return {};
	if(line.ends_with('\r')) line.pop_back();
	return (root / fs::path(line.substr(mark.size()))) / "index";
}

/// Reads a file whole. @param file The file. @return Its bytes, or std::nullopt.
std::optional<std::string> bytesOf(const fs::path& file) {
	std::error_code error;
	if(fs::file_size(file, error) > largestIndex || error) return std::nullopt;
	const std::ifstream in(file, std::ios::binary);
	std::ostringstream bytes;
	bytes << in.rdbuf();
	return in ? std::optional(bytes.str()) : std::nullopt;
}

/// Reads an entry's path. @param cursor Where it starts; goes to the next. @param version The index's.
/// @param hashBytes How long a hash is. @param path The one before, or ""; gets this one.
/// @return Whether it is well formed.
bool nextPath(Cursor& cursor, std::uint32_t version, std::size_t hashBytes, std::string& path) {
	const std::size_t start = cursor.at();
	(void)cursor.take(statBytes + hashBytes);
	const std::uint32_t flags = cursor.number(2);
	if((flags & 0x4000U) != 0) (void)cursor.take(2);
	if(version == 4) { // what it shares with the one before isn't written
		const std::size_t out = cursor.leftOut();
		if(out > path.size()) return false;
		path.resize(path.size() - out);
	} else {
		path.clear();
	}
	path += cursor.text();
	if(!cursor.good() || path.empty()) return false;
	if((flags & 0xfffU) != std::min<std::size_t>(path.size(), 0xfffU)) return false;
	if(version < 4) (void)cursor.take((8 - (cursor.at() - start) % 8) % 8); // zeros; text() took the first
	return cursor.good();
}

} // namespace

std::optional<std::vector<std::string>> pathsOfIndex(std::string_view index, std::size_t hashBytes) {
	Cursor cursor(index);
	if(cursor.take(4) != "DIRC") return std::nullopt;
	const std::uint32_t version = cursor.number(4);
	const std::uint32_t count = cursor.number(4);
	if(version < 2 || version > 4 || count > mostEntries || !cursor.good()) return std::nullopt;
	std::vector<std::string> paths;
	paths.reserve(std::min<std::size_t>(count, index.size() / statBytes));
	std::string path;
	for(std::uint32_t i = 0; i < count; ++i) {
		if(!nextPath(cursor, version, hashBytes, path)) return std::nullopt;
		paths.push_back(path);
	}
	return paths;
}

std::optional<bool> isTracked(const std::filesystem::path& file) {
	std::error_code error;
	const fs::path real = fs::weakly_canonical(file, error);
	if(error) return std::nullopt;
	for(fs::path root = real.parent_path(); !root.empty(); root = root.parent_path()) {
		if(const fs::path index = indexOf(root); !index.empty()) {
			if(!fs::is_directory(index.parent_path(), error))
				return std::nullopt;                    // a worktree, away from its repository
			if(!fs::exists(index, error)) return false; // nothing was added yet
			const std::optional<std::string> bytes = bytesOf(index);
			if(!bytes) return std::nullopt;
			std::optional<std::vector<std::string>> paths = pathsOfIndex(*bytes, 20);
			if(!paths) paths = pathsOfIndex(*bytes, 32);
			if(!paths) return std::nullopt;
			return std::ranges::contains(*paths, real.lexically_relative(root).generic_string());
		}
		if(root == root.parent_path()) break;
	}
	return false;
}

} // namespace affresco::infrastructure
