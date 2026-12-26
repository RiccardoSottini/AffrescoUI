#pragma once

/// @file
/// The device link's protocol, without a transport: what a phone's browser and the machine that showed the code say to
/// each other, and the cryptography under it (Monocypher). Both ends use this file, natively and in the browser.
///
/// **Why it encrypts itself.** The page comes over plain HTTP from an address on the local network, so there is no
/// TLS, and a browser gives such a page no WebCrypto. Every message is therefore sealed here, inside the program.
///
/// **The secret.** A code's address ends in "#" and 43 characters: 32 random bytes in base64url. A browser never sends
/// what follows the "#", so the secret reaches the device only through its camera. A *ticket* has the same form: the
/// server gives one over the link, for the device to connect again.
///
/// **Notation.** H(key, label, data) is BLAKE2b-256 keyed with key over "AffrescoUI device link 1: ", label, a zero
/// byte and data. A secret S of a kind K ("code" or "ticket") gives an id, the first 16 bytes of H(S, K " id"), and a
/// key P = H(S, K " key"). The server keeps the id and P, never S.
///
/// **The opening**, three binary WebSocket messages on `/link`:
///
/// 1. Hello, from the device (83 bytes): 1, the version (1), the kind (0 a code, 1 a ticket), the id (16), a fresh
/// nonce
///    (32), a fresh X25519 public key (32).
/// 2. Challenge, from the server (97 bytes): 2, a fresh nonce (32), a fresh X25519 public key (32), the server's proof.
/// 3. Proof, from the device (33 bytes): 3, the device's proof.
///
/// With Z the X25519 shared secret (all zeros is refused) and T the whole Hello and the Challenge up to its proof,
/// M = H(P, "master", Z T). The proofs are H(M, "server proof") and H(M, "device proof"), and the keys of the two
/// directions H(M, "to device") and H(M, "to server"). Each end compares the other's proof in constant time, and the
/// server takes a code (once) only after the device's proof. Fresh nonces on both sides stop an old opening from being
/// played again; the X25519 exchange keeps recorded traffic closed even to someone who later learns the secret.
///
/// **After the opening**, each binary WebSocket message is one record: XChaCha20-Poly1305 of a kind byte and at most
/// maxRecordBytes, then its 16-byte tag, under the direction's key and a nonce that is the record's number (from 0, 64
/// bits little-endian, then zeros). The number isn't sent: a record that was changed, repeated, reordered or left out
/// fails to open, and the first failure closes the link. The kinds are RecordKind's. A message longer than one record
/// is cut into parts; it is delivered only whole, so a cut connection never delivers a shortened one.
///
/// **Tickets.** The server's first record is a ticket, new at every connection. The device answers TicketKept once its
/// page has it, and only then (or once the new one is used) does the ticket before it stop working: a ticket lost on
/// the way costs nothing.
///
/// **Silence.** The server sends a Ping every heartbeat, the device answers a Pong, and either end closes a link that
/// said nothing for silenceLimit. These are records, not WebSocket pings, which a browser answers even for a page that
/// is frozen.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco::net::device {

/// The path of the link's WebSocket.
inline constexpr std::string_view linkPath = "/link";
/// The page a code opens.
inline constexpr std::string_view pagePath = "/device.html";
/// A secret in base64url, without padding.
inline constexpr std::size_t secretTextLength = 43;
/// The most a record carries.
inline constexpr std::size_t maxRecordBytes = std::size_t{64} << 10;
/// The longest record once sealed: its kind, what it carries, its tag.
inline constexpr std::size_t maxSealedBytes = 1 + maxRecordBytes + 16;
/// The longest message of the opening.
inline constexpr std::size_t maxOpeningBytes = 97;
/// How often the server says something on a quiet link.
inline constexpr std::chrono::seconds heartbeat{10};
/// How long the other end may say nothing before the link is closed: found at the next heartbeat, so by 30 seconds.
inline constexpr std::chrono::seconds silenceLimit{25};

/// The WebSocket close codes of the link.
enum class CloseCode : std::uint16_t {
	Normal = 1000,   ///< Closed on purpose.
	Protocol = 1008, ///< The other end broke the protocol.
	Refused = 4401,  ///< The code or the ticket doesn't work (any more): only a new code helps.
	Busy = 4429,     ///< Too many devices or attempts: the same secret may work later.
};

/// 32 secret bytes, erased from memory when they go.
class Secret {
public:
	static constexpr std::size_t size = 32; ///< Its length.

	/// All zeros, until assigned.
	Secret() noexcept = default;
	/// Copies bytes.
	/// @param bytes The bytes.
	explicit Secret(std::span<const std::uint8_t, size> bytes) noexcept;
	/// Erases it.
	~Secret();
	/// Copies it: both are erased when they go.
	Secret(const Secret&) noexcept = default;
	/// Copies another: both are erased when they go.
	/// @return This.
	Secret& operator=(const Secret&) noexcept = default;
	/// Takes another's bytes and erases them there.
	/// @param other The other.
	Secret(Secret&& other) noexcept;
	/// Takes another's bytes and erases them there.
	/// @param other The other.
	/// @return This.
	Secret& operator=(Secret&& other) noexcept;

	/// New random bytes.
	/// @throws std::runtime_error If the system gives none.
	[[nodiscard]] static Secret random();
	/// Reads base64url text.
	/// @param text The text: secretTextLength characters, written the one way text() writes them.
	/// @return It, or nullopt.
	[[nodiscard]] static std::optional<Secret> parse(std::string_view text);
	/// It as base64url text; the caller erases it (eraseText()).
	[[nodiscard]] std::string text() const;
	/// Its bytes.
	[[nodiscard]] const std::array<std::uint8_t, size>& bytes() const noexcept { return bytes_; }
	/// Its bytes, to fill.
	[[nodiscard]] std::array<std::uint8_t, size>& bytes() noexcept { return bytes_; }
	/// Compares in constant time.
	/// @param other The other.
	[[nodiscard]] bool same(const Secret& other) const noexcept;

private:
	std::array<std::uint8_t, size> bytes_{}; ///< The bytes.
};

/// Erases a text that held a secret, and empties it.
/// @param text The text.
void eraseText(std::string& text) noexcept;

/// What a secret is.
enum class SecretKind : std::uint8_t {
	Code = 0,   ///< The one on the screen: works once, for a short time.
	Ticket = 1, ///< The one a device was given, to connect again.
};

/// Names a secret without giving it away.
using SecretId = std::array<std::uint8_t, 16>;

/// What one end keeps of a secret: enough for the opening, not the secret.
struct Credential {
	SecretKind kind = SecretKind::Code; ///< What it is.
	SecretId id{};                      ///< Its name, sent in clear.
	Secret key;                         ///< P in the file comment.
};

/// Derives what is kept of a secret.
/// @param kind What it is.
/// @param secret The secret.
[[nodiscard]] Credential credentialOf(SecretKind kind, const Secret& secret);

/// The random numbers one end brings to an opening.
struct Fresh {
	Secret nonce;     ///< Its nonce.
	Secret ephemeral; ///< Its X25519 secret key.

	/// New ones.
	/// @throws std::runtime_error If the system gives no random bytes.
	[[nodiscard]] static Fresh random();
};

/// The keys of an open link, one per direction.
struct LinkKeys {
	Secret toDevice; ///< Seals what the server sends.
	Secret toServer; ///< Seals what the device sends.
};

/// What a Hello says, for the server to find the credential.
struct Hello {
	SecretKind kind = SecretKind::Code; ///< What the device has.
	SecretId id{};                      ///< Which one.
};

/// Reads a Hello.
/// @param message The message.
/// @return It, or nullopt if it isn't one of this version.
[[nodiscard]] std::optional<Hello> parseHello(std::string_view message);

/// The device's side of an opening.
class DeviceOpening {
public:
	/// Starts one.
	/// @param credential What the device has.
	/// @param fresh Its random numbers, used for this opening only.
	DeviceOpening(Credential credential, const Fresh& fresh);

	/// The first message.
	[[nodiscard]] const std::string& hello() const noexcept { return hello_; }
	/// Reads the server's Challenge.
	/// @param challenge The message.
	/// @param keys Receives the link's keys.
	/// @return The Proof to send, or nullopt if the server doesn't have the secret.
	[[nodiscard]] std::optional<std::string> answer(std::string_view challenge, LinkKeys& keys);

private:
	Credential credential_; ///< See the constructor.
	Secret ephemeral_;      ///< Its X25519 secret key; erased by answer().
	std::string hello_;     ///< See hello().
};

/// The server's side of an opening.
class ServerOpening {
public:
	/// Answers a Hello.
	/// @param credential What the server keeps of the secret the Hello names.
	/// @param hello The message, as received (parseHello() took it).
	/// @param fresh The server's random numbers, used for this opening only.
	ServerOpening(const Credential& credential, std::string_view hello, const Fresh& fresh);

	/// The Challenge to send; empty if the device's public key is one no device makes.
	[[nodiscard]] const std::string& challenge() const noexcept { return challenge_; }
	/// Reads the device's Proof.
	/// @param proof The message.
	/// @return The link's keys, or nullopt if the device doesn't have the secret.
	[[nodiscard]] std::optional<LinkKeys> finish(std::string_view proof);

private:
	std::string challenge_; ///< See challenge().
	Secret master_;         ///< M in the file comment; erased by finish().
};

/// What a record holds.
enum class RecordKind : std::uint8_t {
	Part = 0,       ///< A part of a message, more follow.
	Last = 1,       ///< The last part of a message, or a whole one.
	Ping = 2,       ///< Empty; answered with a Pong.
	Pong = 3,       ///< Empty.
	Ticket = 4,     ///< To the device: the ticket to connect again with, as text.
	TicketKept = 5, ///< To the server, empty: the page has the last ticket.
};

/// An opened record.
struct Record {
	RecordKind kind = RecordKind::Last; ///< What it holds.
	std::string data;                   ///< What it carries.
};

/// Seals the records of one direction.
class Sealer {
public:
	/// Starts at record 0.
	/// @param key The direction's key.
	explicit Sealer(Secret key) noexcept : key_(std::move(key)) {}
	/// Seals the next record.
	/// @param kind What it holds.
	/// @param data What it carries, at most maxRecordBytes.
	/// @return The bytes to send.
	[[nodiscard]] std::string seal(RecordKind kind, std::string_view data = {});

private:
	Secret key_;             ///< See the constructor.
	std::uint64_t next_ = 0; ///< The next record's number.
};

/// Opens the records of one direction, in order.
class Opener {
public:
	/// Starts at record 0.
	/// @param key The direction's key.
	explicit Opener(Secret key) noexcept : key_(std::move(key)) {}
	/// Opens the next record.
	/// @param sealed The bytes received.
	/// @return It, or nullopt if it isn't the one that was sealed next; nothing opens after that.
	[[nodiscard]] std::optional<Record> open(std::string_view sealed);

private:
	Secret key_;             ///< See the constructor.
	std::uint64_t next_ = 0; ///< The next record's number.
	bool failed_ = false;    ///< A record didn't open.
};

/// Puts a message's parts together again.
class MessageParts {
public:
	/// What add() made of a part.
	enum class Added : std::uint8_t {
		More,    ///< The message goes on.
		Whole,   ///< It is whole: take().
		Refused, ///< It is longer than allowed, or isn't UTF-8.
	};

	/// Starts empty.
	/// @param limit The longest message.
	explicit MessageParts(std::size_t limit) noexcept : limit_(limit) {}
	/// Adds a part.
	/// @param record A Part or a Last.
	/// @return What it made.
	[[nodiscard]] Added add(const Record& record);
	/// The whole message, and starts the next one.
	[[nodiscard]] std::string take() noexcept;

private:
	std::size_t limit_;   ///< See the constructor.
	std::string message_; ///< The parts so far.
};

/// Cuts the next part off a message to send.
/// @param rest The message, or what is left of it; loses the part.
/// @param kind Receives Part, or Last when nothing is left.
/// @return The part.
[[nodiscard]] std::string_view nextPart(std::string_view& rest, RecordKind& kind) noexcept;

} // namespace affresco::net::device
