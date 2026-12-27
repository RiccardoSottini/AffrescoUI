#pragma once

/// @file
/// The web server of a device link: the requests it reads, and the few files of the browser build it gives out.

#include "Tcp.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace affresco::net::device {

/// The longest request (its request line and headers); a longer one is refused with 431.
inline constexpr std::size_t maxRequestBytes = std::size_t{16} << 10;

/// What a request says, or why it is refused.
struct DeviceRequest {
	int status = 0;           ///< 0 if it may go on, else the HTTP status of the refusal.
	std::string method;       ///< "GET" or "HEAD".
	std::string path;         ///< The target, without its query. As sent: nothing is decoded.
	std::string host;         ///< The Host header.
	std::string agent;        ///< The User-Agent header; never shown or logged.
	std::string knownTag;     ///< The If-None-Match header.
	bool acceptsGzip = false; ///< Whether the browser takes gzip.
	bool upgrade = false;     ///< Whether it asks to upgrade the connection (a WebSocket).
};

/// Reads a request's head.
/// @param head The head, up to and with its blank line.
/// @return What it says, or the refusal: 400 for a malformed one (no Host, or two), 405 for another method, 431 for one
/// too long.
[[nodiscard]] DeviceRequest parseDeviceRequest(std::string_view head);

/// A whole answer without a file.
/// @param status The HTTP status, 400 or more.
/// @return The bytes.
[[nodiscard]] std::string deviceRefusal(int status);

/// How fast a device must take a file. It is an average over the whole file, so a short stall costs nothing.
///
/// 32 KiB a second: the slowest rate of Wi-Fi (1 Mbit/s) carries about 90 KB a second, and a page loads its program and
/// its data side by side, so each still gets more than that. A program of 7.4 MB may take four minutes.
struct FilePace {
	std::uintmax_t bytesPerSecond = std::uintmax_t{32} << 10; ///< The slowest average.
	std::chrono::milliseconds grace{10'000};                  ///< What it may be behind that.

	/// How long after its start a file may still be on its way.
	/// @param sent How much of it was sent.
	/// @return The time, never more than five minutes.
	[[nodiscard]] std::chrono::milliseconds allowed(std::uintmax_t sent) const noexcept;
};

/// The files of the browser build that a device may ask for: a list made once from its page, so a request only ever
/// picks one of its names and never makes a path.
///
/// On the list: device.html, the files its elements load (`href`, `src`), and those its `data-files` names, under their
/// plain names and those the build gave them (with a hash of what is in them). Each must be right in the folder, its
/// real place too, with a plain name and the type of a page's part (a program, its data, a style, an icon, a font):
/// whatever else the folder holds isn't given out. A file with a compressed copy beside it (`name.gz`) is sent as that
/// copy to a browser that takes gzip.
class DeviceSite {
public:
	/// Reads the folder's list.
	/// @param folder The browser build.
	/// @throws std::runtime_error If device.html isn't there, or names no program, or one that isn't there.
	explicit DeviceSite(const std::filesystem::path& folder);

	/// Whether a path names a file of the list.
	/// @param path The request's path.
	[[nodiscard]] bool has(std::string_view path) const { return files_.contains(path); }
	/// Answers a request: the file, 304 if the browser has it already, or 404.
	/// @param connection The connection.
	/// @param request The request, its Host already checked: the page may open a WebSocket to it and nowhere else.
	/// @param pace How fast the file must be taken; a slower connection ends before the file does.
	void serve(tcp::Connection& connection, const DeviceRequest& request, const FilePace& pace = {}) const;

private:
	/// How long a browser may keep a file.
	enum class Keeping : std::uint8_t {
		Never,   ///< Not at all: the page, which names the others.
		Checked, ///< As long as this server says it is the same: a phone that wakes up doesn't load it again.
		Always   ///< For good: its name has a hash of what is in it.
	};
	/// A file of the list.
	struct File {
		std::filesystem::path path;         ///< Its real place.
		std::filesystem::path compressed;   ///< Its gzip copy, or empty.
		std::string_view type;              ///< Its Content-Type.
		Keeping keeping = Keeping::Checked; ///< How long a browser may keep it.
	};

	/// The Cache-Control header of a file.
	/// @param keeping How long it may be kept.
	/// @return Its value.
	[[nodiscard]] static std::string_view cacheControl(Keeping keeping) noexcept;
	/// Whether the browser has a file already.
	/// @param file The file.
	/// @param request What it asked, with the tag it knows.
	/// @param tag The file's tag now.
	/// @return Whether it may use its own copy.
	[[nodiscard]] static bool isKnown(const File& file, const DeviceRequest& request, const std::string& tag);
	/// The head of the answer that gives a file.
	/// @param file The file.
	/// @param request The request.
	/// @param tag The file's tag.
	/// @param size How many bytes are sent.
	/// @param compressed Whether they are the gzip copy's.
	/// @return It, with the empty line that ends it: a 304 when isKnown().
	[[nodiscard]] static std::string fileHead(const File& file, const DeviceRequest& request, const std::string& tag,
	                                          std::uintmax_t size, bool compressed);
	/// The real place of a file if it is a regular one inside the folder.
	/// @param root The folder's real place.
	/// @param path The file.
	/// @return It, or empty.
	[[nodiscard]] static std::filesystem::path inside(const std::filesystem::path& root,
	                                                  const std::filesystem::path& path);

	std::map<std::string, File, std::less<>> files_; ///< By request path ("/device.html").
};

} // namespace affresco::net::device
