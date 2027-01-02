/// @file
/// Reading requests: their heads, and their bodies by length or in chunks.

#include "affresco/http/RequestReader.hpp"

#include "Text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>
#include <utility>

namespace affresco::http {

namespace {

/// The longest line of a chunk's size: eight digits.
constexpr std::size_t longestChunkLine = 8;

/// Reads the request line.
/// @param line The line.
/// @param longest The longest target.
/// @param request Receives what it says.
/// @return The status of the refusal, or 0.
int readRequestLine(std::string_view line, std::size_t longest, Request& request) {
	static constexpr auto methods =
	    std::to_array<std::string_view>({"GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"});
	const std::string_view method = takeUntil(line, ' ');
	const std::string_view target = takeUntil(line, ' ');
	if(line != "HTTP/1.1") return line == "HTTP/1.0" ? 505 : 400;
	if(target.empty() || target.front() != '/' || target.contains('#')) return 400;
	if(target.size() > longest) return 414;
	if(std::ranges::any_of(target, [](char c) { return isControl(c) || static_cast<unsigned char>(c) > 0x7F; }))
		return 400;
	if(!isToken(method)) return 400;
	if(std::ranges::find(methods, method) == methods.end()) return 501;
	request.method = method;
	std::string_view rest = target;
	request.path = takeUntil(rest, '?');
	request.query = rest;
	return 0;
}

/// Whether a header that is sent twice makes a request ambiguous.
/// @param name Its name, in lower case.
/// @return true if so.
bool mustBeAlone(std::string_view name) {
	static constexpr auto names = std::to_array<std::string_view>(
	    {"host", "origin", "cookie", "content-length", "content-type", "transfer-encoding", "connection", "expect",
		 "upgrade", "authorization", "idempotency-key", "last-event-id", "sec-websocket-key", "sec-websocket-version"});
	return std::ranges::find(names, name) != names.end();
}

/// Reads a header's line.
/// @param line The line.
/// @param request Receives it.
/// @return The status of the refusal, or 0.
int readHeaderLine(std::string_view line, Request& request) {
	if(!line.contains(':')) return 400;
	const std::string_view written = takeUntil(line, ':');
	const std::string_view value = trimmed(line);
	if(!isToken(written) || !isHeaderValue(value)) return 400; // a folded line starts with a space: no token either
	std::string name = lowered(written);
	if(mustBeAlone(name) && request.has(name)) return 400;
	request.headers.push_back({.name = std::move(name), .value = std::string(value)});
	return 0;
}

/// Whether a Host header is a name or an address, with a port perhaps.
/// @param host The header, in lower case.
/// @return true if so.
bool isHost(std::string_view host) {
	return !host.empty() && std::ranges::all_of(host, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || std::string_view(".-_:[]").contains(c);
	});
}

/// Reads a number written in digits and nothing else.
/// @param text The text.
/// @param base Its base.
/// @param number Receives it.
/// @return Whether it is one.
bool readNumber(std::string_view text, int base, std::size_t& number) {
	if(text.empty() || !std::ranges::all_of(text, [](char c) { return hexDigit(c) >= 0; })) return false;
	const auto [stopped, error] = std::from_chars(text.data(), text.data() + text.size(), number, base);
	return error == std::errc{} && stopped == text.data() + text.size();
}

} // namespace

RequestReader::State RequestReader::refuse(int status) {
	status_ = status;
	request_.keepAlive = false;
	request_.webSocketKey.clear();
	input_ = std::string();
	return state_ = State::Refused;
}

RequestReader::State RequestReader::feed(std::string_view bytes) {
	if(state_ == State::Refused) return state_;
	input_ += bytes;
	if(state_ == State::Head) return readHead();
	return state_ == State::Body ? readBody() : state_;
}

RequestReader::State RequestReader::readHead() {
	for(;;) {
		const std::size_t end = input_.find('\n', scanned_);
		if(std::min(end, input_.size()) > limits_.headBytes) return refuse(431);
		if(end == std::string::npos) {
			scanned_ = input_.size();
			return state_;
		}
		if(end == line_ || input_[end - 1] != '\r') return refuse(400); // some would read a line there, some not
		const bool blank = end - 1 == line_;
		scanned_ = end + 1;
		if(!blank) {
			line_ = scanned_;
			continue;
		}
		if(line_ == 0) return refuse(400);
		if(const int status = readLines(std::string_view(input_).substr(0, line_)); status != 0) return refuse(status);
		if(const int status = readMeaning(); status != 0) return refuse(status);
		input_.erase(0, scanned_);
		return state_ = State::Asked;
	}
}

int RequestReader::readLines(std::string_view head) {
	for(std::size_t line = 0; !head.empty(); ++line) {
		if(line > limits_.headers) return 431;
		const std::size_t end = head.find("\r\n");
		const std::string_view text = head.substr(0, end);
		head.remove_prefix(end + 2);
		if(const int status =
		       line == 0 ? readRequestLine(text, limits_.targetBytes, request_) : readHeaderLine(text, request_))
			return status;
	}
	return 0;
}

int RequestReader::readMeaning() {
	request_.host = lowered(request_.header("host"));
	if(!isHost(request_.host)) return 400;
	if(const int status = readFraming(); status != 0) return status;
	const std::string_view connection = request_.header("connection");
	request_.keepAlive = !lists(connection, "close");
	constexpr std::size_t keyLength = 24; // 16 bytes in base64
	const std::string_view key = request_.header("sec-websocket-key");
	if(request_.method == "GET" && lists(connection, "upgrade") && lowered(request_.header("upgrade")) == "websocket" &&
	   request_.header("sec-websocket-version") == "13" && key.size() == keyLength)
		request_.webSocketKey = key;
	return 0;
}

int RequestReader::readFraming() {
	const std::string_view length = request_.header("content-length");
	const std::string_view coding = request_.header("transfer-encoding");
	const bool hasLength = request_.has("content-length");
	chunked_ = request_.has("transfer-encoding");
	if(chunked_ && hasLength) return 400;
	if(chunked_ && lowered(coding) != "chunked") return 501;
	length_ = 0;
	if(hasLength && !readNumber(length, 10, length_)) return 400;
	const bool mayHaveBody = request_.method != "GET" && request_.method != "HEAD" && request_.method != "OPTIONS";
	if(!mayHaveBody && (chunked_ || length_ > 0)) return 400;
	return readExpected();
}

int RequestReader::readExpected() {
	const std::string_view expected = request_.header("expect");
	expects_ = !expected.empty();
	if(expects_ && lowered(expected) != "100-continue") return 417;
	expects_ = expects_ && (chunked_ || length_ > 0);
	return 0;
}

RequestReader::State RequestReader::takeBody(std::size_t most) {
	if(state_ != State::Asked) return state_;
	most_ = most;
	if(!chunked_ && length_ > most_) return refuse(413);
	state_ = State::Body;
	expects_ = false;
	return readBody();
}

RequestReader::State RequestReader::readBody() {
	if(chunked_) return readChunks();
	if(input_.size() < length_) return state_;
	request_.body = input_.substr(0, length_);
	at_ = length_;
	return state_ = State::Whole;
}

int RequestReader::takeLine(std::string_view& line, std::size_t longest) {
	const std::string_view rest = std::string_view(input_).substr(at_);
	const std::size_t end = rest.find("\r\n");
	if(end == std::string_view::npos) {
		// What is there so far may only be a line's beginning
		const std::string_view begun = rest.ends_with('\r') ? rest.substr(0, rest.size() - 1) : rest;
		return begun.size() > longest || begun.find_first_of("\r\n") != std::string_view::npos ? -1 : 0;
	}
	line = rest.substr(0, end);
	at_ += end + 2;
	return line.size() > longest ? -1 : 1;
}

RequestReader::State RequestReader::readChunks() {
	for(;;) {
		if(chunk_ == Chunk::Data) {
			const std::string_view rest = std::string_view(input_).substr(at_, length_);
			request_.body += rest;
			at_ += rest.size();
			length_ -= rest.size();
			if(length_ == 0) chunk_ = Chunk::End;
		}
		if(chunk_ == Chunk::Data || at_ == input_.size()) break;
		std::string_view line;
		const int taken = takeLine(line, chunk_ == Chunk::Size ? longestChunkLine : 0);
		if(taken < 0) return refuse(400);
		if(taken == 0) break;
		if(chunk_ == Chunk::Last) return state_ = State::Whole; // a trailer would have been a line: refused above
		if(chunk_ == Chunk::End) {
			chunk_ = Chunk::Size;
			continue;
		}
		if(!readNumber(line, 16, length_)) return refuse(400);
		if(length_ > most_ - request_.body.size()) return refuse(413);
		chunk_ = length_ == 0 ? Chunk::Last : Chunk::Data;
	}
	input_.erase(0, std::exchange(at_, 0));
	return state_;
}

Request RequestReader::take() {
	Request taken = std::move(request_);
	request_ = {};
	input_.erase(0, std::exchange(at_, 0));
	if(input_.empty()) input_ = std::string(); // an idle connection holds nothing
	state_ = State::Head;
	scanned_ = line_ = length_ = 0;
	chunked_ = expects_ = false;
	chunk_ = Chunk::Size;
	readHead();
	return taken;
}

std::string RequestReader::takeRest() { return std::exchange(input_, {}); }

} // namespace affresco::http
