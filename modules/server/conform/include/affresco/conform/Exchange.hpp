#pragma once

/// @file
/// A conformance file (RFC 0009 section 20): a recorded exchange with a server, one message on each line, and how what
/// a server says is compared with what the file says it must.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::conform {

/// The bounds of a file: lines, and bytes.
struct ExchangeLimits {
	static constexpr std::size_t lines = 1000;      ///< Lines of one file.
	static constexpr std::size_t bytes = 1U << 20U; ///< One file.
	static constexpr std::size_t times = 1000;      ///< How often a line may be sent.
	static constexpr std::size_t names = 200;       ///< Values a file may name.
};

/// What a line is.
enum class LineKind : std::uint8_t {
	Note,    ///< `{"note": ...}`: for people.
	Needs,   ///< `{"needs": ...}`: something that must be so from here on, which no message brings about.
	Request, ///< `{"from": "guest", "method": "GET", "path": ...}`: a request over HTTP.
	Answer,  ///< `{"from": "server", "status": 200, "body": ...}`: its answer.
	Event,   ///< `{"from": "server", "stream": "order", "event": "change", "data": ...}`: an event of a stream.
	Live     ///< `{"from": "guest", "type": "read", ...}`: a message of the live binding. From the
	         ///< server, `"to"` says whose connection it comes on: else that of whoever spoke last.
};

/// One line.
struct Line {
	std::size_t number = 0;         ///< Which, from 1.
	LineKind kind = LineKind::Note; ///< What it is.
	json message;                   ///< It.
};

/// A file, read.
struct Exchange {
	std::string name;        ///< The file's name.
	std::string about;       ///< Its first note.
	std::vector<Line> lines; ///< Its lines.
};

/// Reads a file.
/// @param name Its name, for what is said of it. @param text It.
/// @return It.
/// @throws DocumentError With the line, if one isn't a message this format has.
[[nodiscard]] Exchange readExchange(std::string name, std::string_view text);

/// The values an exchange has named: `<order>` stands for whatever the server said there first.
class Names {
public:
	/// Makes a value that nobody has used yet, for a name that begins with `new `: `<new key>`.
	using Fresh = std::function<std::string()>;

	/// Starts. @param fresh Makes new values.
	explicit Names(Fresh fresh) : fresh_(std::move(fresh)) {}
	/// Gives a name its value. @param name It, without its brackets. @param value The value.
	void give(const std::string& name, json value) { values_[name] = std::move(value); }
	/// Puts the values where a message names them, in every text of it.
	/// @param message The message. @return It.
	/// @throws DocumentError If it names one that nobody has given.
	[[nodiscard]] json filled(const json& message);
	/// Compares what a server said with what it must say: an object may say more than is written, a list may not; a
	/// text that is one name, `<order>`, is anything the first time, and the same from then on.
	/// @param expected What is written. @param said What came. @param at The place, for what differs.
	/// @return What differs first, or std::nullopt.
	[[nodiscard]] std::optional<std::string> differs(const json& expected, const json& said, const std::string& at);

private:
	/// Puts the values in a text. @param text The text. @return It.
	[[nodiscard]] json filledText(const std::string& text);
	/// A name's value. @param name It. @return It.
	[[nodiscard]] json valueOf(const std::string& name);
	/// Compares a text that is written, which may be a name (differs()).
	/// @param expected The text. @param said What came. @param at The place. @return What differs, or std::nullopt.
	[[nodiscard]] std::optional<std::string> textDiffers(const json& expected, const json& said, const std::string& at);
	/// Compares what is written of an object with an object (differs()).
	/// @param expected What is written. @param said What came. @param at The place.
	/// @return What differs first, or std::nullopt.
	[[nodiscard]] std::optional<std::string> membersDiffer(const json& expected, const json& said,
	                                                       const std::string& at);
	/// Compares two lists of the same length (differs()).
	/// @param expected What is written. @param said What came. @param at The place.
	/// @return What differs first, or std::nullopt.
	[[nodiscard]] std::optional<std::string> itemsDiffer(const json& expected, const json& said, const std::string& at);

	Fresh fresh_;                        ///< Makes new values.
	std::map<std::string, json> values_; ///< The values.
};

} // namespace affresco::conform
