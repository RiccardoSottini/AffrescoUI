/// @file
/// The web server of a device link.

#include "devices/DeviceSite.hpp"

#include "devices/DeviceProtocol.hpp"
#include "http/Http.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::net::device {

namespace {

constexpr std::size_t maxHeaderLines = 64;                   ///< The most header lines of a request.
constexpr std::size_t maxPathBytes = 256;                    ///< The longest target.
constexpr std::size_t maxFiles = 64;                         ///< The most files a page names.
constexpr std::size_t maxPageBytes = std::size_t{256} << 10; ///< The longest page.
constexpr std::size_t leastHashDigits = 12;                  ///< The fewest digits of a hash in a file's name.
constexpr std::size_t chunkBytes = 65536;                    ///< How much of a file is read and sent at once.

/// The longest one chunk may take to send.
constexpr std::chrono::milliseconds chunkTimeout{10'000};
/// The longest a whole file may take to send, however long it is.
constexpr std::chrono::milliseconds fileTimeout{300'000};

/// The Content-Type of a file a page is made of.
/// @param name The file's name.
/// @return It, or empty for a file that isn't given out.
std::string_view typeOf(std::string_view name) {
	static constexpr std::array<std::pair<std::string_view, std::string_view>, 13> types{{
	    {".js", "text/javascript; charset=utf-8"},
	    {".mjs", "text/javascript; charset=utf-8"},
	    {".wasm", "application/wasm"},
	    {".data", "application/octet-stream"},
	    {".css", "text/css; charset=utf-8"},
	    {".svg", "image/svg+xml"},
	    {".png", "image/png"},
	    {".ico", "image/x-icon"},
	    {".jpg", "image/jpeg"},
	    {".webp", "image/webp"},
	    {".woff2", "font/woff2"},
	    {".ttf", "font/ttf"},
	    {".webmanifest", "application/manifest+json"},
	}};
	static constexpr std::string_view page = pagePath.substr(1);
	if(name == page) return "text/html; charset=utf-8"; // no other page
	const auto dot = name.rfind('.');
	if(dot == std::string_view::npos) return {};
	name.remove_prefix(dot);
	for(const auto& [extension, type] : types)
		if(name == extension) return type;
	return {};
}

/// Whether a file's name can be a request's path as it is: letters, digits, dashes, underscores and dots, not hidden.
/// @param name The name.
bool isPlainName(std::string_view name) noexcept {
	static constexpr std::string_view allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.";
	return !name.empty() && name.size() < maxPathBytes && name.front() != '.' &&
	       name.find_first_not_of(allowed) == std::string_view::npos;
}

/// Whether a file's name holds a hash of its contents, as the browser build writes it ("program.0123456789ab.wasm"):
/// what is under it never changes.
/// @param name The name.
/// @return It.
bool isHashedName(std::string_view name) {
	const auto end = name.rfind('.');
	if(end == std::string_view::npos || end == 0) return false;
	const auto start = name.rfind('.', end - 1);
	if(start == std::string_view::npos) return false;
	const std::string_view hash = name.substr(start + 1, end - start - 1);
	return hash.size() >= leastHashDigits && hash.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

/// Reads a page.
/// @param path The page.
/// @return Its text.
/// @throws std::runtime_error If it isn't there, or is too long for one.
std::string readPage(const std::filesystem::path& path) {
	std::error_code error;
	const auto size = path.empty() ? 0 : std::filesystem::file_size(path, error);
	if(path.empty() || error) throw std::runtime_error("The browser build has no " + std::string(pagePath.substr(1)));
	if(size > maxPageBytes) throw std::runtime_error("The browser build's page is too long");
	std::string text(static_cast<std::size_t>(size), '\0');
	std::ifstream file(path, std::ios::binary);
	file.read(text.data(), static_cast<std::streamsize>(text.size()));
	text.resize(static_cast<std::size_t>(file.gcount()));
	return text;
}

/// The values an attribute has in a page the browser build wrote: in double quotes, on any element.
/// @param page The page.
/// @param attribute Its name.
/// @return They, as written.
std::vector<std::string_view> attributesOf(std::string_view page, std::string_view attribute) {
	const std::string opening = " " + std::string(attribute) + "=\"";
	std::vector<std::string_view> values;
	for(auto at = page.find(opening); at != std::string_view::npos; at = page.find(opening, at)) {
		at += opening.size();
		const auto end = page.find('"', at);
		if(end == std::string_view::npos) break;
		values.push_back(page.substr(at, end - at));
		at = end;
	}
	return values;
}

/// The files a page is made of: those its elements load, and those its `data-files` names: an object from each file's
/// plain name to a list that begins with the name the build gave it. Those must be there.
/// @param page The page.
/// @param built Receives the names the build gave.
/// @return The names, unchecked.
/// @throws std::runtime_error If it names no program.
std::set<std::string, std::less<>> namesIn(std::string_view page, std::set<std::string, std::less<>>& built) {
	std::set<std::string, std::less<>> names;
	for(const std::string_view attribute : {"href", "src"})
		for(const std::string_view value : attributesOf(page, attribute)) names.emplace(value);
	for(const std::string_view value : attributesOf(page, "data-files")) {
		std::string text(value);
		for(auto at = text.find("&quot;"); at != std::string::npos; at = text.find("&quot;", at + 1))
			text.replace(at, 6, "\"");
		const nlohmann::json files = nlohmann::json::parse(text, nullptr, false);
		if(!files.is_object()) continue;
		for(const auto& [name, file] : files.items()) {
			if(!file.is_array() || file.empty() || !file[0].is_string()) continue;
			names.insert(name);
			built.insert(file[0].get<std::string>());
		}
	}
	if(built.empty()) throw std::runtime_error("The browser build's page names no program: build it again");
	names.insert(built.begin(), built.end());
	return names;
}

/// The reason phrase of a status.
/// @param status The status.
std::string_view phrase(int status) noexcept {
	switch(status) {
	case 200:
		return "OK";
	case 304:
		return "Not Modified";
	case 400:
		return "Bad Request";
	case 403:
		return "Forbidden";
	case 404:
		return "Not Found";
	case 405:
		return "Method Not Allowed";
	case 408:
		return "Request Timeout";
	case 431:
		return "Request Header Fields Too Large";
	case 503:
		return "Service Unavailable";
	default:
		return "Error";
	}
}

/// An answer's status line and the headers every answer has.
/// @param status The HTTP status.
/// @param policy The Content-Security-Policy.
/// @return The lines, without the blank one that ends them.
std::string headOf(int status, std::string_view policy) {
	std::string head = "HTTP/1.1 " + std::to_string(status) + " ";
	head += phrase(status);
	head += "\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
	        "Cross-Origin-Resource-Policy: same-origin\r\nContent-Security-Policy: ";
	head += policy;
	head += "\r\n";
	return head;
}

/// The policy of the page: its own scripts, styles, pictures and sounds, starting the WebAssembly program, and
/// connections to this server alone. No inline script or style, no frame, no form, nothing from elsewhere.
/// @param host This server, as the page's address names it.
std::string pagePolicy(std::string_view host) {
	return "default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; img-src 'self' data: blob:; "
	       "font-src 'self'; media-src 'self' data: blob:; manifest-src 'self'; connect-src 'self' ws://" +
	       std::string(host) + "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
}

/// A file as it is now.
struct Version {
	std::uintmax_t size = 0; ///< Its size.
	std::string tag;         ///< Its ETag.
};

/// Looks at a file.
/// @param path The file.
/// @return It, or nullopt if it is gone.
std::optional<Version> versionOf(const std::filesystem::path& path) {
	std::error_code error;
	const auto size = std::filesystem::file_size(path, error);
	if(error) return std::nullopt;
	const auto time = std::filesystem::last_write_time(path, error);
	if(error) return std::nullopt;
	const auto ticks = static_cast<long long>(time.time_since_epoch().count());
	// The compressed copy is another file, with its own time and size: it has its own tag
	return Version{.size = size, .tag = "\"" + std::to_string(size) + "-" + std::to_string(ticks) + "\""};
}

/// Sends a file's bytes.
/// @param connection The connection.
/// @param path The file.
/// @param size How many, as the answer's head said.
/// @param pace How fast the device must take them.
void sendFile(tcp::Connection& connection, const std::filesystem::path& path, std::uintmax_t size,
              const FilePace& pace) {
	std::ifstream file(path, std::ios::binary);
	std::vector<char> chunk(chunkBytes);
	const auto start = std::chrono::steady_clock::now();
	std::uintmax_t sent = 0;
	while(sent < size && file) {
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(start + pace.allowed(sent) -
		                                                                        std::chrono::steady_clock::now());
		if(left.count() <= 0) return;
		file.read(chunk.data(), static_cast<std::streamsize>(std::min<std::uintmax_t>(chunk.size(), size - sent)));
		const auto count = static_cast<std::size_t>(file.gcount());
		if(count == 0 || !connection.send({chunk.data(), count}, std::min(left, chunkTimeout))) return;
		sent += count;
	}
}

/// The request line's parts.
/// @param line The line.
/// @param request Receives them.
/// @return 0, or the status of the refusal.
int readRequestLine(std::string_view line, DeviceRequest& request) {
	const auto first = line.find(' ');
	const auto last = line.rfind(' ');
	if(first == std::string_view::npos || first == last || line.substr(last + 1) != "HTTP/1.1") return 400;
	const std::string_view target = line.substr(first + 1, last - first - 1);
	if(!target.starts_with('/') || target.size() > maxPathBytes) return 400;
	if(!std::ranges::all_of(target, [](char c) { return c > ' ' && c < 0x7f; })) return 400;
	request.method = line.substr(0, first);
	request.path = target.substr(0, target.find('?'));
	return request.method == "GET" || request.method == "HEAD" ? 0 : 405;
}

} // namespace

DeviceRequest parseDeviceRequest(std::string_view head) {
	DeviceRequest request;
	const auto refuse = [](int status) {
		DeviceRequest refused;
		refused.status = status;
		return refused;
	};
	if(head.size() > maxRequestBytes) return refuse(431);
	if(head.contains('\0')) return refuse(400);
	const auto block = parseHeaderBlock(head);
	if(!block) return refuse(400);
	if(block->headers.size() > maxHeaderLines) return refuse(431);
	if(const int status = readRequestLine(block->firstLine, request); status != 0) return refuse(status);
	if(std::ranges::count(block->headers, "host", [](const auto& header) { return std::string_view(header.first); }) !=
	   1)
		return refuse(400);
	request.host = findHeader(block->headers, "host").value_or("");
	request.agent = findHeader(block->headers, "user-agent").value_or("");
	request.knownTag = findHeader(block->headers, "if-none-match").value_or("");
	request.acceptsGzip = hasToken(findHeader(block->headers, "accept-encoding").value_or(""), "gzip");
	request.upgrade = findHeader(block->headers, "upgrade").has_value();
	return request;
}

std::string deviceRefusal(int status) {
	const std::string body = std::string(phrase(status)) + "\n";
	std::string answer = headOf(status, "default-src 'none'; frame-ancestors 'none'");
	if(status == 405) answer += "Allow: GET, HEAD\r\n";
	return answer + "Cache-Control: no-store\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
	       std::to_string(body.size()) + "\r\n\r\n" + body;
}

std::filesystem::path DeviceSite::inside(const std::filesystem::path& root, const std::filesystem::path& path) {
	std::error_code error;
	const auto real = std::filesystem::canonical(path, error);
	if(error || !std::filesystem::is_regular_file(real, error)) return {};
	const auto [end, rest] = std::ranges::mismatch(root, real);
	static_cast<void>(rest);
	return end == root.end() ? real : std::filesystem::path{};
}

std::chrono::milliseconds FilePace::allowed(std::uintmax_t sent) const noexcept {
	const std::uintmax_t seconds = sent / bytesPerSecond;
	if(seconds >= static_cast<std::uintmax_t>(fileTimeout.count() / 1000)) return fileTimeout;
	const auto taking = std::chrono::milliseconds(sent * 1000 / bytesPerSecond); // small: it is minutes at most
	return std::min(grace + taking, fileTimeout);
}

DeviceSite::DeviceSite(const std::filesystem::path& folder) {
	std::error_code error;
	const auto root = std::filesystem::canonical(folder, error);
	const std::string page(pagePath.substr(1));
	std::set<std::string, std::less<>> built;
	std::set<std::string, std::less<>> names = namesIn(readPage(inside(root, root / page)), built);
	if(names.size() > maxFiles) throw std::runtime_error("The browser build's page names too many files");
	names.insert(page);
	for(const std::string& name : names) {
		const std::string_view type = isPlainName(name) ? typeOf(name) : std::string_view{};
		auto real = type.empty() ? std::filesystem::path{} : inside(root, root / name);
		if(real.empty()) {
			if(built.contains(name))
				throw std::runtime_error("The browser build has no \"" + name + "\": build it again");
			continue;
		}
		const Keeping keeping = name == page                                 ? Keeping::Never
		                        : built.contains(name) && isHashedName(name) ? Keeping::Always
		                                                                     : Keeping::Checked;
		files_.emplace("/" + name, File{.path = std::move(real),
		                                .compressed = inside(root, root / (name + ".gz")),
		                                .type = type,
		                                .keeping = keeping});
	}
}

std::string_view DeviceSite::cacheControl(Keeping keeping) noexcept {
	switch(keeping) {
	case Keeping::Never:
		return "no-store";
	case Keeping::Always:
		return "private, max-age=31536000, immutable";
	case Keeping::Checked:
		break;
	}
	return "private, no-cache";
}

std::string DeviceSite::fileHead(const File& file, const DeviceRequest& request, const std::string& tag,
                                 std::uintmax_t size, bool compressed) {
	const bool known = isKnown(file, request, tag);
	std::string head = headOf(known ? 304 : 200, pagePolicy(request.host));
	head += "Cache-Control: ";
	head += cacheControl(file.keeping);
	head += "\r\n";
	if(file.keeping != Keeping::Never) head += "ETag: " + tag + "\r\n";
	if(!file.compressed.empty()) head += "Vary: Accept-Encoding\r\n";
	if(!known) {
		head += "Content-Type: " + std::string(file.type) + "\r\nContent-Length: " + std::to_string(size) + "\r\n";
		if(compressed) head += "Content-Encoding: gzip\r\n";
	}
	return head + "\r\n";
}

bool DeviceSite::isKnown(const File& file, const DeviceRequest& request, const std::string& tag) {
	return file.keeping != Keeping::Never && request.knownTag == tag;
}

void DeviceSite::serve(tcp::Connection& connection, const DeviceRequest& request, const FilePace& pace) const {
	const auto found = files_.find(request.path);
	const bool compressed = found != files_.end() && request.acceptsGzip && !found->second.compressed.empty();
	const auto version =
	    found == files_.end() ? std::nullopt : versionOf(compressed ? found->second.compressed : found->second.path);
	if(!version) {
		static_cast<void>(connection.send(deviceRefusal(404), chunkTimeout));
		return;
	}
	const File& file = found->second;
	const std::string head = fileHead(file, request, version->tag, version->size, compressed);
	const bool known = isKnown(file, request, version->tag);
	if(!connection.send(head, chunkTimeout) || known || request.method == "HEAD") return;
	sendFile(connection, compressed ? file.compressed : file.path, version->size, pace);
}

} // namespace affresco::net::device
