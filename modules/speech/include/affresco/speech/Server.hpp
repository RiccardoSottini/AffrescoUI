#pragma once

/// @file
/// A speech-to-text server on the person's own computer, as whisper.cpp's and others offer it: what is sent to it and
/// what it answers. The protocol is OpenAI's `POST /v1/audio/transcriptions`, spoken to the loopback only.

#include "affresco/core/Network.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::speech {

/// A server the person runs.
struct Server {
	std::string baseUrl; ///< Its base URL up to the version, "http://127.0.0.1:8080/v1".
	std::string model;   ///< The model asked for; empty to name none.
};

/// The longest audio sent, in seconds: a listening's own limit, and a little more.
inline constexpr int maxServerSeconds = 65;
/// The largest answer read, in bytes.
inline constexpr std::size_t maxServerAnswer = std::size_t{1} << 20;

/// Checks a server's base URL: http:// or https:// to this computer's loopback ("localhost", 127.x.y.z or [::1]) and
/// nothing else, at most 512 characters, without a query. What is said never leaves the computer.
/// @param url The URL.
/// @return It, without a trailing "/".
/// @throws std::runtime_error If it isn't one: why, for people.
[[nodiscard]] std::string cleanServerUrl(std::string url);

/// Samples as a WAV file in memory: mono, 16 bits, 16,000 a second.
/// @param samples The samples.
/// @return The file's bytes.
[[nodiscard]] std::string wavOf(std::span<const std::int16_t> samples);

/// The request that has a server transcribe samples.
/// @param server The server; its URL is checked again here.
/// @param samples What was heard, cut at maxServerSeconds.
/// @param language The language spoken, as a tag ("fr-CA" asks for "fr"); empty to let the server tell.
/// @return The request.
/// @throws std::runtime_error If the URL isn't on the loopback.
[[nodiscard]] network::Request transcriptionRequest(const Server& server, std::span<const std::int16_t> samples,
                                                    std::string_view language);

/// The text of a server's answer: its "text", without the marks a model writes for what isn't speech ("[BLANK_AUDIO]",
/// "[ Silence ]").
/// @param body The answer.
/// @return The text, perhaps empty, or nullopt if it isn't such an answer.
[[nodiscard]] std::optional<std::string> transcriptOf(std::string_view body);

} // namespace affresco::speech
