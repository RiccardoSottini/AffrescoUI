#pragma once

/// @file
/// SHA-256 (FIPS 180-4): small, with no dependency. Commits and documents are named by it, PKCE (RFC 7636)
/// hashes its verifier with it, and a server keeps its peers' tokens hashed with it.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

// The ARMv8 SHA-256 instructions, where the compiler says the target has them; every other target (and MSVC) keeps
// the portable code. Chosen when compiling, never at run time: no CPU is asked anything.
#if defined(__ARM_FEATURE_SHA2) && (defined(__clang__) || defined(__GNUC__))
#define AFFRESCOUI_SHA256_ARM 1
#include <arm_neon.h>
#endif

namespace affresco::sha256 {

/// The parts of the hash; not for callers.
namespace detail {

/// The first 32 bits of the fractional parts of the cube roots of the first 64 primes.
inline constexpr std::array<std::uint32_t, 64> roundConstants = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

/// Rotates right.
/// @param x The word.
/// @param n The number of bits.
/// @return The rotated word.
inline constexpr std::uint32_t rotr(std::uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }

/// Pads a message to a multiple of 64 bytes: a 1 bit, zeros, then the length in bits (big-endian).
/// @param data The message.
/// @return The padded message.
inline std::string padded(std::string_view data) {
	std::string message(data);
	const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8u;
	message.push_back(static_cast<char>(0x80));
	while(message.size() % 64 != 56) message.push_back('\0');
	for(unsigned shift = 56;; shift -= 8) {
		message.push_back(static_cast<char>((bits >> shift) & 0xffu));
		if(shift == 0) break;
	}
	return message;
}

/// Adds one 64-byte chunk to the hash: its message schedule, then the 64 rounds of the compression function.
/// @param hash The hash so far, updated.
/// @param chunk The chunk's first byte.
inline void compress(std::array<std::uint32_t, 8>& hash, const char* chunk) {
	std::array<std::uint32_t, 64> w{};
	for(std::size_t i = 0; i < 16; ++i)
		for(std::size_t b = 0; b < 4; ++b)
			w[i] = (w[i] << 8) | static_cast<std::uint32_t>(static_cast<unsigned char>(chunk[i * 4 + b]));
	for(std::size_t i = 16; i < 64; ++i) {
		const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
		const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	auto [a, b, c, d, e, f, g, h] = hash;
	for(std::size_t i = 0; i < 64; ++i) {
		const std::uint32_t t1 =
		    h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + roundConstants[i] + w[i];
		const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
		h = g;
		g = f;
		f = e;
		e = d + t1;
		d = c;
		c = b;
		b = a;
		a = t1 + t2;
	}
	const std::array<std::uint32_t, 8> add = {a, b, c, d, e, f, g, h};
	for(std::size_t i = 0; i < 8; ++i) hash[i] += add[i];
}

/// The hash before any byte: the first 32 bits of the fractional parts of the square roots of the first 8
/// primes.
inline constexpr std::array<std::uint32_t, 8> initialHash = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                                             0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

/// Writes a hash as its 32 bytes, big-endian.
/// @param hash The hash.
/// @return The digest.
inline std::array<std::uint8_t, 32> bytesOf(const std::array<std::uint32_t, 8>& hash) {
	std::array<std::uint8_t, 32> bytes{};
	for(std::size_t i = 0; i < 32; ++i) bytes[i] = static_cast<std::uint8_t>(hash[i / 4] >> (24 - 8 * (i % 4)));
	return bytes;
}

/// Hashes bytes with the portable code only, padding a copy of the whole message: the reference the faster
/// paths are tested against.
/// @param data The bytes.
/// @return The 32 bytes of the digest.
inline std::array<std::uint8_t, 32> portableDigest(std::string_view data) {
	std::array<std::uint32_t, 8> hash = initialHash;
	const std::string message = padded(data);
	for(std::size_t chunk = 0; chunk < message.size(); chunk += 64) compress(hash, message.data() + chunk);
	return bytesOf(hash);
}

#ifdef AFFRESCOUI_SHA256_ARM
/// Whether compressBlocks() uses the processor's SHA-256 instructions (known when compiling).
inline constexpr bool hardwareCompression = true;

/// compress(), for consecutive chunks, with the ARMv8 SHA-256 instructions: four rounds per instruction pair,
/// and the message schedule four words at a time.
/// @param hash The hash so far, updated.
/// @param data The first chunk's first byte.
/// @param chunks How many 64-byte chunks follow.
inline void compressBlocks(std::array<std::uint32_t, 8>& hash, const char* data, std::size_t chunks) {
	uint32x4_t abcd = vld1q_u32(hash.data());
	uint32x4_t efgh = vld1q_u32(hash.data() + 4);
	for(; chunks > 0; --chunks, data += 64) {
		const uint32x4_t abcdBefore = abcd, efghBefore = efgh;
		std::array<uint32x4_t, 4> words{};
		for(std::size_t i = 0; i < 4; ++i) // the words are big-endian
			words[i] = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(reinterpret_cast<const std::uint8_t*>(data) + 16 * i)));
		for(std::size_t group = 0; group < 16; ++group) {
			uint32x4_t& current = words[group % 4];
			const uint32x4_t added = vaddq_u32(current, vld1q_u32(roundConstants.data() + 4 * group));
			if(group < 12) // the four words that come sixteen later
				current = vsha256su1q_u32(vsha256su0q_u32(current, words[(group + 1) % 4]), words[(group + 2) % 4],
				                          words[(group + 3) % 4]);
			const uint32x4_t abcdNow = abcd;
			abcd = vsha256hq_u32(abcd, efgh, added);
			efgh = vsha256h2q_u32(efgh, abcdNow, added);
		}
		abcd = vaddq_u32(abcd, abcdBefore);
		efgh = vaddq_u32(efgh, efghBefore);
	}
	vst1q_u32(hash.data(), abcd);
	vst1q_u32(hash.data() + 4, efgh);
}
#else
/// Whether compressBlocks() uses the processor's SHA-256 instructions (known when compiling).
inline constexpr bool hardwareCompression = false;

/// compress(), for consecutive chunks.
/// @param hash The hash so far, updated.
/// @param data The first chunk's first byte.
/// @param chunks How many 64-byte chunks follow.
inline void compressBlocks(std::array<std::uint32_t, 8>& hash, const char* data, std::size_t chunks) {
	for(; chunks > 0; --chunks, data += 64) compress(hash, data);
}
#endif

} // namespace detail

/// SHA-256 fed in pieces: the hash of everything given to update(), whatever the pieces. A copy carries on from
/// where the original was, so a hash can be resumed from a point kept earlier.
class Hasher {
public:
	/// Adds bytes after those given so far.
	/// @param data The bytes.
	/// @return This hasher.
	Hasher& update(std::string_view data) {
		if(data.empty()) return *this; // its data() may be null, which memcpy must never be given
		const char* next = data.data();
		std::size_t left = data.size();
		std::size_t held = static_cast<std::size_t>(length_ % 64u);
		length_ += left;
		if(held > 0) { // complete the chunk begun earlier
			const std::size_t taken = std::min(left, 64u - held);
			std::memcpy(chunk_.data() + held, next, taken);
			next += taken;
			left -= taken;
			held += taken;
			if(held < 64u) return *this;
			detail::compressBlocks(hash_, chunk_.data(), 1);
		}
		detail::compressBlocks(hash_, next, left / 64u); // whole chunks straight from the bytes, never copied
		std::memcpy(chunk_.data(), next + left / 64u * 64u, left % 64u);
		return *this;
	}

	/// The digest of the bytes given so far; the hasher can go on after it.
	/// @return The 32 bytes of the digest.
	[[nodiscard]] std::array<std::uint8_t, 32> digest() const {
		Hasher last = *this;
		const std::uint64_t bits = length_ * 8u;
		const std::size_t held = static_cast<std::size_t>(length_ % 64u);
		std::array<char, 72> tail{}; // a 1 bit, zeros, then the length in bits (big-endian), to a whole chunk
		tail[0] = static_cast<char>(0x80);
		const std::size_t padding = (held < 56u ? 56u : 120u) - held;
		for(std::size_t i = 0; i < 8; ++i) tail[padding + i] = static_cast<char>((bits >> (56u - 8u * i)) & 0xffu);
		last.update(std::string_view(tail.data(), padding + 8u));
		return detail::bytesOf(last.hash_);
	}

	/// The digest of the bytes given so far, as hex.
	/// @return 64 lowercase hex digits.
	[[nodiscard]] std::string hex() const {
		static constexpr std::string_view digits = "0123456789abcdef";
		std::string text;
		text.reserve(64);
		for(const std::uint8_t byte : digest()) {
			text.push_back(digits[byte >> 4]);
			text.push_back(digits[byte & 0xfu]);
		}
		return text;
	}

private:
	std::array<std::uint32_t, 8> hash_ = detail::initialHash; ///< The hash of the whole chunks so far.
	std::array<char, 64> chunk_{};                            ///< The bytes after them (length_ % 64 of them).
	std::uint64_t length_ = 0;                                ///< Bytes given so far.
};

/// Hashes bytes.
/// @param data The bytes.
/// @return The 32 bytes of the digest.
[[nodiscard]] inline std::array<std::uint8_t, 32> digest(std::string_view data) {
	return Hasher().update(data).digest();
}

/// Hashes bytes, as hex.
/// @param data The bytes.
/// @return 64 lowercase hex digits.
[[nodiscard]] inline std::string hex(std::string_view data) { return Hasher().update(data).hex(); }

/// Signs bytes with a key that both ends know (HMAC-SHA-256, RFC 2104), as hex.
/// @param key The key, of any length.
/// @param data The bytes.
/// @return 64 lowercase hex digits.
[[nodiscard]] inline std::string keyedHex(std::string_view key, std::string_view data) {
	std::array<char, 64> inner{};
	if(key.size() > inner.size()) {
		const auto shorter = digest(key);
		std::ranges::transform(shorter, inner.begin(), [](std::uint8_t byte) { return static_cast<char>(byte); });
	} else {
		std::ranges::copy(key, inner.begin());
	}
	std::array<char, 64> outer = inner;
	for(char& byte : inner) byte = static_cast<char>(byte ^ 0x36);
	for(char& byte : outer) byte = static_cast<char>(byte ^ 0x5c);
	const auto within = Hasher().update({inner.data(), inner.size()}).update(data).digest();
	std::array<char, 32> bytes{};
	std::ranges::transform(within, bytes.begin(), [](std::uint8_t byte) { return static_cast<char>(byte); });
	return Hasher().update({outer.data(), outer.size()}).update({bytes.data(), bytes.size()}).hex();
}

/// Compares a secret with what somebody says it is, in a time that depends on their lengths and never on where they
/// differ.
/// @param secret The secret.
/// @param said What they say.
/// @return Whether they are the same.
[[nodiscard]] inline bool sameSecret(std::string_view secret, std::string_view said) noexcept {
	if(secret.size() != said.size()) return false;
	unsigned differs = 0;
	for(std::size_t i = 0; i < secret.size(); ++i)
		differs |= static_cast<unsigned>(static_cast<unsigned char>(secret[i])) ^
		           static_cast<unsigned>(static_cast<unsigned char>(said[i]));
	return differs == 0;
}

} // namespace affresco::sha256
