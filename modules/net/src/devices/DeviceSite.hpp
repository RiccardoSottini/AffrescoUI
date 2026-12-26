#pragma once

/// @file
/// The web server of a device link: the requests it reads, and the few files of the browser build it gives out.

#include "Tcp.hpp"

#include <chrono>
#include <cstddef>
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

/// The files of the browser build that a device may ask for: a list made once from the folder, so a request only ever
/// picks one of its names and never makes a path.
///
/// On the list: device.html, and the files right in the folder that a page is made of (programs, their data, styles,
/// icons, fonts), whose real place is inside the folder. Other pages, hidden files, subfolders and links that lead out
/// are not. A file with a compressed copy beside it (`name.gz`) is sent as that copy to a browser that takes gzip.
class DeviceSite {
public:
	/// Reads the folder's list.
	/// @param folder The browser build.
	/// @throws std::runtime_error If device.html isn't there.
	explicit DeviceSite(const std::filesystem::path& folder);

	/// Whether a path names a file of the list.
	/// @param path The request's path.
	[[nodiscard]] bool has(std::string_view path) const { return files_.contains(path); }
	/// Answers a request: the file, 304 if the browser has it already, or 404.
	/// @param connection The connection.
	/// @param request The request, its Host already checked: the page may open a WebSocket to it and nowhere else.
	void serve(tcp::Connection& connection, const DeviceRequest& request) const;

private:
	/// A file of the list.
	struct File {
		std::filesystem::path path;       ///< Its real place.
		std::filesystem::path compressed; ///< Its gzip copy, or empty.
		std::string_view type;            ///< Its Content-Type.
	};

	/// The real place of a file if it is a regular one inside the folder.
	/// @param root The folder's real place.
	/// @param path The file.
	/// @return It, or empty.
	[[nodiscard]] static std::filesystem::path inside(const std::filesystem::path& root,
	                                                  const std::filesystem::path& path);

	std::map<std::string, File, std::less<>> files_; ///< By request path ("/device.html").
};

} // namespace affresco::net::device
