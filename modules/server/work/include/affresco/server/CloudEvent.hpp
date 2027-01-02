#pragma once

/// @file
/// An event of a server as others are told it: a CloudEvent 1.0, as JSON (RFC 0009 section 13).

#include <affresco/core/Json.hpp>
#include <affresco/data/Unit.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::server {

/// An event. Whoever receives it drops one whose `source` and `id` it has had.
struct CloudEvent {
	static constexpr std::size_t maxBytes = std::size_t{256} << 10U; ///< The largest one read.
	static constexpr std::size_t maxAttributeBytes = 1024;           ///< The longest of its attributes.

	std::string id;            ///< The journal's entry that left it: `4813`, and `4813.1` for the second one it left.
	std::string source;        ///< The server: `https://osteria.example`.
	std::string type;          ///< The topic, under the server's name backwards: `example.osteria.orderPlaced`.
	std::string time{};        ///< When, in UTC: `2027-01-15T19:31:04Z`.
	std::string subject{};     ///< The record it is about, or "".
	std::string dataschema{};  ///< Where the topic's fields are described, or "".
	std::string traceparent{}; ///< Where it stands in a trace, or "".
	json data = nullptr;       ///< The topic's fields.

	/// Its topic: what its type ends in. @return It.
	[[nodiscard]] std::string topic() const;
	/// It as JSON, for the media type `application/cloudevents+json`. @return It.
	[[nodiscard]] json toJson() const;
};

/// A topic's message as an event. @param program The program that published it. @param message The message.
/// @param source The server's address. @return It.
[[nodiscard]] CloudEvent eventOf(const Program& program, const data::Message& message, const std::string& source);

/// Reads an event from another server. @param text The bytes, from anyone. @return It, or std::nullopt if they aren't
/// one: `specversion` 1.x, an `id`, a `source` and a `type`, JSON data, everything within its bounds. A `traceparent`
/// that isn't one is left out.
[[nodiscard]] std::optional<CloudEvent> readEvent(std::string_view text);

} // namespace affresco::server
