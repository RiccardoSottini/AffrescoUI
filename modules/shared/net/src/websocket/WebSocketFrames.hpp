#pragma once

/// @file
/// The WebSocket protocol (RFC 6455) without the transport: the handshake's keys, encoding frames, and a
/// reader that turns received bytes into messages, bounded and strict.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::net {

/// The opcodes of RFC 6455.
enum class Opcode : std::uint8_t {
	Continuation = 0x0, ///< The next fragment of a message.
	Text = 0x1,         ///< A text message (or its first fragment).
	Binary = 0x2,       ///< A binary message (or its first fragment).
	Close = 0x8,        ///< The end.
	Ping = 0x9,         ///< Answered with a pong.
	Pong = 0xa,         ///< The answer to a ping.
};

/// Encodes bytes in base64 (with padding).
/// @param bytes The bytes.
/// @return The base64 text.
[[nodiscard]] std::string base64(std::string_view bytes);

/// The SHA-1 digest of bytes, used only for the handshake's Sec-WebSocket-Accept (RFC 6455 prescribes it; it
/// guards nothing).
/// @param bytes The bytes.
/// @return The 20 bytes of the digest.
[[nodiscard]] std::array<std::uint8_t, 20> sha1(std::string_view bytes);

/// The Sec-WebSocket-Accept answer to a Sec-WebSocket-Key.
/// @param key The client's key (base64 of 16 random bytes).
/// @return base64(SHA-1(key + the protocol's GUID)).
[[nodiscard]] std::string acceptKey(std::string_view key);

/// Encodes one frame, whole (FIN set).
/// @param opcode Its opcode.
/// @param payload Its payload (at most 125 bytes for a control frame).
/// @param mask The masking key, for a frame a client sends; nullopt for one a server sends.
/// @return The bytes to send.
[[nodiscard]] std::string encodeFrame(Opcode opcode, std::string_view payload,
                                      std::optional<std::array<std::uint8_t, 4>> mask = std::nullopt);

/// The code a FrameReader gives a close frame that carries none: RFC 6455 section 7.4.1 reserves it for that, so
/// it is never sent.
inline constexpr std::uint16_t noCloseCode = 1005;

/// The close frame's payload: a status code, then a reason (cut to fit 125 bytes).
/// @param code E.g. 1000 (normal), 1008 (policy), 1009 (too large).
/// @param reason Why, for people.
[[nodiscard]] std::string closePayload(std::uint16_t code, std::string_view reason);

/// What a FrameReader found.
struct FrameEvent {
	/// Its kind.
	enum class Kind {
		Message, ///< A whole message, in `data`.
		Ping,    ///< A ping, its payload in `data`: answer with a pong carrying it.
		Pong,    ///< A pong.
		Close,   ///< The peer closes: `code` and the reason in `data`.
		Error,   ///< The peer broke the protocol, or went over a limit: close with `code`, the reason in `data`.
	};
	Kind kind = Kind::Message; ///< See Kind.
	std::string data;          ///< See Kind.
	std::uint16_t code = 0;    ///< For Close and Error.
};

/// Reads frames from the bytes received, one event at a time.
///
/// Checks what RFC 6455 requires: masked frames from a client and unmasked ones from a server, no reserved bits,
/// known opcodes, control frames of at most 125 bytes and not fragmented, continuations only within a message, text
/// that is UTF-8. It takes messages of one kind, text or binary, and refuses the other (1003). A message longer than
/// the limit is an error (1009), found from the frame's header, before its payload is received. After an error it reads
/// nothing more.
class FrameReader {
public:
	/// Starts empty.
	/// @param expectMasked true on the server side (frames from a client are masked), false on the client side.
	/// @param messageLimit The longest message, all its fragments together.
	/// @param messages The messages taken: Opcode::Text (the live protocol) or Opcode::Binary (the device link).
	FrameReader(bool expectMasked, std::size_t messageLimit, Opcode messages = Opcode::Text) noexcept
	    : expectMasked_(expectMasked), messages_(messages), maxMessageBytes_(messageLimit) {}

	/// Adds received bytes.
	/// @param bytes The bytes.
	void feed(std::string_view bytes);
	/// The next event, if the bytes received hold one.
	/// @return It, or nullopt until more bytes arrive.
	[[nodiscard]] std::optional<FrameEvent> next();
	/// How many bytes are held, not yet read into an event.
	[[nodiscard]] std::size_t buffered() const noexcept { return buffer_.size() - start_; }
	/// Raises the longest message, for example once the peer has proven who it is. Never lowers it, so a message being
	/// read stays within it.
	/// @param messageLimit The longest message, all its fragments together.
	void raiseLimit(std::size_t messageLimit) noexcept { maxMessageBytes_ = std::max(maxMessageBytes_, messageLimit); }

private:
	/// Notes an error and stops reading.
	/// @param code The close code to send.
	/// @param reason Why.
	/// @return The error event.
	FrameEvent fail(std::uint16_t code, std::string reason);
	/// Handles one whole frame's payload.
	/// @param opcode Its opcode.
	/// @param final Whether FIN was set.
	/// @param payload Its payload, unmasked.
	/// @return An event, or nullopt for a fragment that doesn't end its message.
	std::optional<FrameEvent> frame(Opcode opcode, bool final, std::string payload);
	/// Handles a close frame: the peer's code (noCloseCode if none) and its reason, after which nothing is read.
	/// @param payload Its payload, unmasked.
	/// @return The close event, or an error for a payload of one byte or a reason that isn't UTF-8.
	FrameEvent closeFrame(std::string_view payload);
	/// Drops the bytes already read from the front of the buffer, so it holds only what is still to be read.
	void compact();

	bool expectMasked_;          ///< See the constructor.
	Opcode messages_;            ///< See the constructor.
	std::size_t maxMessageBytes_; ///< See the constructor.
	std::string buffer_;         ///< Bytes received: those from start_ on are not yet read.
	/// How many bytes at the front of buffer_ are already read. Frames are read by moving it forward and the
	/// buffer is compacted once, not once per frame, so a burst of small frames costs its size, not its square.
	std::size_t start_ = 0;
	std::string message_;        ///< The fragments so far of a message.
	bool inMessage_ = false;     ///< Whether a message is being read in fragments.
	bool failed_ = false;        ///< An error was found: nothing more is read.
};

/// Whether bytes are well-formed UTF-8 (no overlong forms, surrogates or code points past U+10FFFF).
/// @param text The bytes.
[[nodiscard]] bool isUtf8(std::string_view text) noexcept;

} // namespace affresco::net
