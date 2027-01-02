/// @file
/// The device link's protocol (DeviceProtocol.hpp says it whole), over Monocypher.

#include "devices/DeviceProtocol.hpp"

#include "affresco/net/Random.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <monocypher.h>

#include <algorithm>
#include <utility>

namespace affresco::net::device {

namespace {

/// What starts every derivation: nothing derived here is ever equal to something another protocol derives.
constexpr std::string_view domain = "AffrescoUI device link 1: ";
/// The version a Hello names.
constexpr char protocolVersion = 1;
constexpr char helloType = 1;     ///< The first byte of a Hello.
constexpr char challengeType = 2; ///< The first byte of a Challenge.
constexpr char proofType = 3;     ///< The first byte of a Proof.

constexpr std::size_t helloIdAt = 3;                                    ///< Where a Hello's id starts.
constexpr std::size_t helloKeyAt = helloIdAt + 16 + Secret::size;       ///< Where its public key starts.
constexpr std::size_t helloBytes = helloKeyAt + Secret::size;           ///< Its length.
constexpr std::size_t challengeKeyAt = 1 + Secret::size;                ///< Where a Challenge's public key starts.
constexpr std::size_t challengeProofAt = challengeKeyAt + Secret::size; ///< Where its proof starts.
constexpr std::size_t challengeBytes = challengeProofAt + Secret::size; ///< Its length.
constexpr std::size_t proofBytes = 1 + Secret::size;                    ///< The length of a Proof.
constexpr std::size_t tagBytes = 16;                                    ///< The length of a record's tag.
static_assert(challengeBytes == maxOpeningBytes && helloBytes < maxOpeningBytes);

/// Text's bytes, as Monocypher takes them.
/// @param text The text.
const std::uint8_t* bytesOf(std::string_view text) noexcept {
	return reinterpret_cast<const std::uint8_t*>(text.data());
}

/// Bytes as text.
/// @param secret The bytes.
std::string_view textOf(const Secret& secret) noexcept {
	return {reinterpret_cast<const char*>(secret.bytes().data()), secret.bytes().size()};
}

/// 32 bytes of a message.
/// @param message The message.
/// @param at Where they start; the message is long enough.
Secret secretAt(std::string_view message, std::size_t at) noexcept {
	Secret secret;
	std::copy_n(bytesOf(message) + at, Secret::size, secret.bytes().begin());
	return secret;
}

/// H in the file comment of DeviceProtocol.hpp.
/// @param key The key.
/// @param label What the result is for.
/// @param first Data.
/// @param second More data, right after it.
Secret derive(const Secret& key, std::string_view label, std::string_view first = {}, std::string_view second = {}) {
	crypto_blake2b_ctx context;
	crypto_blake2b_keyed_init(&context, Secret::size, key.bytes().data(), key.bytes().size());
	const std::uint8_t zero = 0;
	crypto_blake2b_update(&context, bytesOf(domain), domain.size());
	crypto_blake2b_update(&context, bytesOf(label), label.size());
	crypto_blake2b_update(&context, &zero, 1);
	crypto_blake2b_update(&context, bytesOf(first), first.size());
	crypto_blake2b_update(&context, bytesOf(second), second.size());
	Secret result;
	crypto_blake2b_final(&context, result.bytes().data()); // erases the context too
	return result;
}

/// The public key of an X25519 secret key.
/// @param ephemeral The secret key.
Secret publicKey(const Secret& ephemeral) noexcept {
	Secret key;
	crypto_x25519_public_key(key.bytes().data(), ephemeral.bytes().data());
	return key;
}

/// M in the file comment of DeviceProtocol.hpp.
/// @param key What both ends keep of the secret.
/// @param ephemeral This end's X25519 secret key.
/// @param theirs The other end's public key.
/// @param hello The whole Hello.
/// @param challenge The Challenge up to its proof.
/// @return It, or nullopt if the other end's public key gives a shared secret of zeros.
std::optional<Secret> master(const Secret& key, const Secret& ephemeral, const Secret& theirs, std::string_view hello,
                             std::string_view challenge) {
	Secret shared;
	crypto_x25519(shared.bytes().data(), ephemeral.bytes().data(), theirs.bytes().data());
	if(shared.same(Secret{})) return std::nullopt;
	std::string transcript(hello);
	transcript += challenge;
	return derive(key, "master", textOf(shared), transcript);
}

/// The keys both ends derive from M.
/// @param from M.
LinkKeys linkKeys(const Secret& from) {
	return {.toDevice = derive(from, "to device"), .toServer = derive(from, "to server")};
}

/// A record's nonce: its number, then zeros.
/// @param number The number.
std::array<std::uint8_t, 24> nonceOf(std::uint64_t number) noexcept {
	std::array<std::uint8_t, 24> nonce{};
	for(std::size_t i = 0; i < 8; ++i) nonce[i] = static_cast<std::uint8_t>(number >> (8 * i));
	return nonce;
}

/// The value of a base64url character.
/// @param c The character.
/// @return 0 to 63, or nullopt.
std::optional<std::uint32_t> base64Value(char c) noexcept {
	if(c >= 'A' && c <= 'Z') return static_cast<std::uint32_t>(c - 'A');
	if(c >= 'a' && c <= 'z') return static_cast<std::uint32_t>(c - 'a' + 26);
	if(c >= '0' && c <= '9') return static_cast<std::uint32_t>(c - '0' + 52);
	if(c == '-') return 62;
	if(c == '_') return 63;
	return std::nullopt;
}

} // namespace

Secret::Secret(std::span<const std::uint8_t, size> bytes) noexcept { std::ranges::copy(bytes, bytes_.begin()); }

Secret::~Secret() { crypto_wipe(bytes_.data(), bytes_.size()); }

Secret::Secret(Secret&& other) noexcept : bytes_(other.bytes_) {
	crypto_wipe(other.bytes_.data(), other.bytes_.size());
}

Secret& Secret::operator=(Secret&& other) noexcept {
	if(this == &other) return *this;
	bytes_ = other.bytes_;
	crypto_wipe(other.bytes_.data(), other.bytes_.size());
	return *this;
}

Secret Secret::random() {
	Secret secret;
	fillRandom(std::as_writable_bytes(std::span(secret.bytes_)));
	return secret;
}

std::optional<Secret> Secret::parse(std::string_view text) {
	if(text.size() != secretTextLength) return std::nullopt;
	Secret secret;
	std::uint32_t held = 0; // the bits read and not yet written
	int bits = 0;           // how many
	std::size_t at = 0;
	for(const char c : text) {
		const auto value = base64Value(c);
		if(!value) return std::nullopt;
		held = (held << 6) | *value;
		bits += 6;
		if(bits < 8) continue;
		bits -= 8;
		secret.bytes_[at++] = static_cast<std::uint8_t>(held >> bits);
		held &= (std::uint32_t{1} << bits) - 1;
	}
	if(held != 0) return std::nullopt; // the last character has bits that no secret writes
	return secret;
}

std::string Secret::text() const {
	std::string text = base64(textOf(*this));
	while(text.ends_with('=')) text.pop_back();
	std::ranges::replace(text, '+', '-');
	std::ranges::replace(text, '/', '_');
	return text;
}

bool Secret::same(const Secret& other) const noexcept {
	return crypto_verify32(bytes_.data(), other.bytes_.data()) == 0;
}

void eraseText(std::string& text) noexcept {
	crypto_wipe(text.data(), text.size());
	text.clear();
}

Credential credentialOf(SecretKind kind, const Secret& secret) {
	const bool code = kind == SecretKind::Code;
	Credential credential;
	credential.kind = kind;
	const Secret name = derive(secret, code ? "code id" : "ticket id");
	std::copy_n(name.bytes().begin(), credential.id.size(), credential.id.begin());
	credential.key = derive(secret, code ? "code key" : "ticket key");
	return credential;
}

Fresh Fresh::random() { return {.nonce = Secret::random(), .ephemeral = Secret::random()}; }

std::optional<Hello> parseHello(std::string_view message) {
	if(message.size() != helloBytes || message[0] != helloType || message[1] != protocolVersion) return std::nullopt;
	if(message[2] != 0 && message[2] != 1) return std::nullopt;
	Hello hello;
	hello.kind = message[2] == 0 ? SecretKind::Code : SecretKind::Ticket;
	std::copy_n(bytesOf(message) + helloIdAt, hello.id.size(), hello.id.begin());
	return hello;
}

DeviceOpening::DeviceOpening(Credential credential, const Fresh& fresh)
    : credential_(std::move(credential)), ephemeral_(fresh.ephemeral) {
	hello_ = {helloType, protocolVersion, static_cast<char>(credential_.kind)};
	hello_.append(reinterpret_cast<const char*>(credential_.id.data()), credential_.id.size());
	hello_ += textOf(fresh.nonce);
	hello_ += textOf(publicKey(ephemeral_));
}

std::optional<std::string> DeviceOpening::answer(std::string_view challenge, LinkKeys& keys) {
	const Secret ephemeral = std::move(ephemeral_);
	if(challenge.size() != challengeBytes || challenge[0] != challengeType) return std::nullopt;
	const auto shared = master(credential_.key, ephemeral, secretAt(challenge, challengeKeyAt), hello_,
	                           challenge.substr(0, challengeProofAt));
	if(!shared || !derive(*shared, "server proof").same(secretAt(challenge, challengeProofAt))) return std::nullopt;
	keys = linkKeys(*shared);
	std::string proof(1, proofType);
	proof += textOf(derive(*shared, "device proof"));
	return proof;
}

ServerOpening::ServerOpening(const Credential& credential, std::string_view hello, const Fresh& fresh) {
	if(hello.size() != helloBytes) return;
	std::string challenge(1, challengeType);
	challenge += textOf(fresh.nonce);
	challenge += textOf(publicKey(fresh.ephemeral));
	auto shared = master(credential.key, fresh.ephemeral, secretAt(hello, helloKeyAt), hello, challenge);
	if(!shared) return;
	master_ = std::move(*shared);
	challenge += textOf(derive(master_, "server proof"));
	challenge_ = std::move(challenge);
}

std::optional<LinkKeys> ServerOpening::finish(std::string_view proof) {
	const Secret shared = std::move(master_);
	if(challenge_.empty() || proof.size() != proofBytes || proof[0] != proofType) return std::nullopt;
	challenge_.clear(); // one try
	if(!derive(shared, "device proof").same(secretAt(proof, 1))) return std::nullopt;
	return linkKeys(shared);
}

std::string Sealer::seal(RecordKind kind, std::string_view data) {
	std::string sealed;
	sealed.reserve(1 + data.size() + tagBytes);
	sealed += static_cast<char>(kind);
	sealed += data;
	const std::size_t size = sealed.size();
	sealed.resize(size + tagBytes);
	auto* const bytes = reinterpret_cast<std::uint8_t*>(sealed.data());
	const auto nonce = nonceOf(next_++);
	crypto_aead_lock(bytes, bytes + size, key_.bytes().data(), nonce.data(), nullptr, 0, bytes, size);
	return sealed;
}

std::optional<Record> Opener::open(std::string_view sealed) {
	if(failed_) return std::nullopt;
	failed_ = true; // until it opened
	if(sealed.size() < 1 + tagBytes || sealed.size() > maxSealedBytes) return std::nullopt;
	const std::size_t size = sealed.size() - tagBytes;
	std::string plain(size, '\0');
	const auto nonce = nonceOf(next_);
	if(crypto_aead_unlock(reinterpret_cast<std::uint8_t*>(plain.data()), bytesOf(sealed) + size, key_.bytes().data(),
	                      nonce.data(), nullptr, 0, bytesOf(sealed), size) != 0)
		return std::nullopt;
	const auto kind = static_cast<std::uint8_t>(plain[0]);
	if(kind > static_cast<std::uint8_t>(RecordKind::TicketKept)) return std::nullopt;
	++next_;
	failed_ = false;
	plain.erase(0, 1);
	return Record{.kind = static_cast<RecordKind>(kind), .data = std::move(plain)};
}

MessageParts::Added MessageParts::add(const Record& record) {
	if(record.data.size() > limit_ - message_.size()) return Added::Refused; // message_ is within the limit
	message_ += record.data;
	if(record.kind == RecordKind::Part) return Added::More;
	return isUtf8(message_) ? Added::Whole : Added::Refused;
}

std::string MessageParts::take() noexcept { return std::exchange(message_, {}); }

std::string_view nextPart(std::string_view& rest, RecordKind& kind) noexcept {
	std::string_view part = rest;
	part.remove_suffix(rest.size() - std::min(rest.size(), maxRecordBytes));
	rest.remove_prefix(part.size());
	kind = rest.empty() ? RecordKind::Last : RecordKind::Part;
	return part;
}

} // namespace affresco::net::device
