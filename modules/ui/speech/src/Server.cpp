/// @file
/// What a local speech-to-text server is sent, and what it answers (Server.hpp).

#include "affresco/speech/Server.hpp"

#include "affresco/core/Json.hpp"
#include "affresco/net/Url.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <random>
#include <stdexcept>
#include <utility>

namespace affresco::speech {

namespace {

constexpr std::uint32_t sampleRate = 16000; ///< Samples a second.
constexpr std::size_t maxField = 200;       ///< The longest model name sent, in bytes.

/// Appends a number as the bytes a WAV file has it in, the lowest first.
/// @param out Gets them.
/// @param value The number.
/// @param bytes How many bytes.
void append(std::string& out, std::uint32_t value, int bytes) {
	for(int byte = 0; byte < bytes; ++byte) out += static_cast<char>((value >> (8 * byte)) & 0xFFU);
}

/// A boundary no part can hold but by chance: 128 random bits.
/// @return It.
std::string newBoundary() {
	constexpr std::string_view digits = "0123456789abcdef";
	std::random_device random;
	std::string boundary = "affrescoui-";
	for(int word = 0; word < 4; ++word) {
		const std::uint32_t bits = random();
		for(int digit = 0; digit < 8; ++digit) boundary += digits[(bits >> (4 * digit)) & 0xFU];
	}
	return boundary;
}

/// Adds a text field to a multipart form.
/// @param body The form so far.
/// @param boundary Its boundary.
/// @param name The field's name.
/// @param value Its value; a control character in it is left out, and so is an empty field.
void addField(std::string& body, const std::string& boundary, std::string_view name, std::string_view value) {
	std::string clean(value.substr(0, maxField));
	std::erase_if(clean, [](char c) { return static_cast<unsigned char>(c) < 0x20U || c == 0x7F; });
	if(clean.empty()) return;
	body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + std::string(name) + "\"\r\n\r\n" + clean +
	        "\r\n";
}

/// Whether a bracketed note is one of the marks models write for what isn't speech ("[BLANK_AUDIO]", "(music)"), in any
/// case. What else is in brackets is the person's: "[TODO]" is words.
/// @param inside What the brackets hold.
/// @return true if it is.
bool isMark(std::string_view inside) {
	while(inside.starts_with(' ')) inside.remove_prefix(1);
	while(inside.ends_with(' ')) inside.remove_suffix(1);
	if(inside.empty()) return true;
	std::string lower(inside);
	std::ranges::transform(lower, lower.begin(), [](char c) {
		if(c == ' ') return '_';
		return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
	});
	constexpr std::array<std::string_view, 12> marks{"blank_audio",
	                                                 "silence",
	                                                 "inaudible",
	                                                 "no_speech",
	                                                 "no_audio",
	                                                 "music",
	                                                 "music_playing",
	                                                 "applause",
	                                                 "background_noise",
	                                                 "noise",
	                                                 "speaking_in_foreign_language",
	                                                 "laughter"};
	return std::ranges::contains(marks, lower);
}

} // namespace

std::string cleanServerUrl(std::string url) {
	while(url.ends_with('/')) url.pop_back();
	const std::optional<net::Url> parsed = net::parseUrl(url);
	if(url.size() > 512 || !parsed || (parsed->scheme != "http" && parsed->scheme != "https"))
		throw std::runtime_error("the server's address must be an http:// URL on this computer");
	if(!net::isLoopback(parsed->host))
		throw std::runtime_error("only a server on this computer (127.0.0.1 or localhost) may hear what is said");
	if(url.find_first_of("?#") != std::string::npos)
		throw std::runtime_error("the server's address can't have a query");
	return url;
}

std::string wavOf(std::span<const std::int16_t> samples) {
	const auto bytes = static_cast<std::uint32_t>(samples.size() * 2);
	std::string wav;
	wav.reserve(44 + std::size_t{bytes});
	wav += "RIFF";
	append(wav, 36 + bytes, 4);
	wav += "WAVEfmt ";
	append(wav, 16, 4);             // the size of what follows
	append(wav, 1, 2);              // PCM
	append(wav, 1, 2);              // one channel
	append(wav, sampleRate, 4);     //
	append(wav, sampleRate * 2, 4); // bytes a second
	append(wav, 2, 2);              // bytes a sample
	append(wav, 16, 2);             // bits a sample
	wav += "data";
	append(wav, bytes, 4);
	for(const std::int16_t sample : samples) append(wav, static_cast<std::uint16_t>(sample), 2);
	return wav;
}

network::Request transcriptionRequest(const Server& server, std::span<const std::int16_t> samples,
                                      std::string_view language) {
	const std::string boundary = newBoundary();
	samples = samples.first(std::min(samples.size(), std::size_t{sampleRate} * maxServerSeconds));
	std::string body;
	addField(body, boundary, "model", server.model);
	addField(body, boundary, "language", language.substr(0, language.find('-')));
	addField(body, boundary, "response_format", "json");
	body += "--" + boundary +
	        "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"speech.wav\"\r\n"
	        "Content-Type: audio/wav\r\n\r\n";
	body += wavOf(samples);
	body += "\r\n--" + boundary + "--\r\n";

	network::Request request;
	request.method = "POST";
	request.url = cleanServerUrl(server.baseUrl) + "/audio/transcriptions";
	request.headers = {{"Content-Type", "multipart/form-data; boundary=" + boundary}, {"Accept", "application/json"}};
	request.body = std::move(body);
	request.timeout = std::chrono::seconds(30);
	request.maxBodyBytes = maxServerAnswer;
	return request;
}

std::optional<std::string> transcriptOf(std::string_view body) {
	json answer;
	try {
		answer = parseUntrusted(body);
	} catch(const std::exception&) {
		return std::nullopt;
	}
	if(!answer.is_object() || !answer.contains("text") || !answer["text"].is_string()) return std::nullopt;
	const auto& given = answer["text"].get_ref<const std::string&>();
	std::string text;
	for(std::size_t at = 0; at < given.size(); ++at) {
		if(given[at] == '[' || given[at] == '(') {
			const std::size_t end = given.find(given[at] == '[' ? ']' : ')', at);
			if(end != std::string::npos && isMark(std::string_view(given).substr(at + 1, end - at - 1))) {
				at = end;
				continue;
			}
		}
		text += given[at];
	}
	return text;
}

} // namespace affresco::speech
