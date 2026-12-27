#pragma once

/// @file
/// The files a served page asks for beside itself: its scripts, its fonts and its pictures, each under a name nobody
/// can guess or that never changes; and what makes them small.

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::server {

/// Compresses bytes as a gzip file.
/// @param bytes The bytes, fewer than 2 GiB.
/// @return The file; empty if it couldn't be made.
[[nodiscard]] std::string gzip(std::string_view bytes);

/// A random name, from the system's cryptographic generator.
/// @return 32 hexadecimal digits: 128 bits.
[[nodiscard]] std::string randomName();

/// A file as it is sent.
struct WebFile {
	std::string type{};                            ///< Its Content-Type.
	std::shared_ptr<const std::string> bytes{};    ///< The file.
	std::shared_ptr<const std::string> smaller{};  ///< The same with gzip; null where that isn't much smaller.
	std::shared_ptr<const std::string> smallest{}; ///< The same with Brotli, where a build made it; else null.
};

/// Makes a file, compressed too where that is worth it.
/// @param type Its Content-Type.
/// @param bytes It.
/// @return The file.
[[nodiscard]] WebFile makeWebFile(std::string type, std::string bytes);

/// The files that can be asked for now, by name. A file is there for as long as someone holds it: a session's
/// pictures go with the session. Thread-safe.
class FileShelf {
public:
	/// Makes a file's bytes, once, on the thread of the first request for it: a picture nobody asks for costs nothing.
	using Maker = std::function<std::string()>;

	/// A file on the shelf, and its name.
	class Held {
	public:
		/// A file that isn't made yet.
		/// @param type Its Content-Type.
		/// @param make Makes it.
		Held(std::string type, Maker make) : name_(randomName()), type_(std::move(type)), make_(std::move(make)) {}
		/// What it is asked for by.
		/// @return It.
		[[nodiscard]] const std::string& name() const noexcept { return name_; }
		/// The file; made now if it wasn't.
		/// @return It.
		[[nodiscard]] const WebFile& file() const;

	private:
		std::string name_;            ///< See name().
		std::string type_;            ///< Its Content-Type.
		mutable Maker make_;          ///< Makes it; empty once it did.
		mutable std::once_flag made_; ///< Set when it did.
		mutable WebFile file_;        ///< See file().
	};

	/// Puts a file on the shelf under a random name.
	/// @param type Its Content-Type.
	/// @param make Makes it.
	/// @return What keeps it there.
	[[nodiscard]] std::shared_ptr<const Held> put(std::string type, Maker make);
	/// A file by its name.
	/// @param name The name.
	/// @return It, or nullptr.
	[[nodiscard]] std::shared_ptr<const Held> find(std::string_view name) const;
	/// How many files are on it.
	/// @return The count.
	[[nodiscard]] std::size_t size() const;

private:
	mutable std::mutex mutex_;                                              ///< Guards files_.
	std::map<std::string, std::weak_ptr<const Held>, std::less<>> files_{}; ///< By name; swept as files are added.
};

} // namespace affresco::server
