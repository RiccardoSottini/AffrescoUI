/// @file
/// @brief Unit tests for SHA-256 (affresco/core/Sha256.hpp): the FIPS 180-4 vectors, and the streaming hasher (with the
/// processor's instructions where the target has them) against the portable reference, whole and in pieces.

#include <affresco/core/Sha256.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ostream> // doctest prints a std::string_view with <<
#include <random>
#include <string>
#include <string_view>
#include <utility>

namespace sha256 = affresco::sha256;

namespace {

/// @brief Writes a digest as hex.
/// @param bytes The digest.
/// @return 64 lowercase hex digits.
std::string hexOf(const std::array<std::uint8_t, 32>& bytes) {
	static constexpr std::string_view digits = "0123456789abcdef";
	std::string text;
	for(const std::uint8_t byte : bytes) {
		text.push_back(digits[byte >> 4]);
		text.push_back(digits[byte & 0xfu]);
	}
	return text;
}

/// @brief Random bytes.
/// @param random The generator.
/// @param size How many.
/// @return The bytes.
std::string randomBytes(std::mt19937& random, std::size_t size) {
	std::string bytes(size, '\0');
	for(char& byte : bytes) byte = static_cast<char>(random() & 0xffu);
	return bytes;
}

/// @brief Hashes bytes fed in random pieces (empty ones included).
/// @param random The generator.
/// @param data The bytes.
/// @return The digest.
std::array<std::uint8_t, 32> digestInPieces(std::mt19937& random, std::string_view data) {
	sha256::Hasher hasher;
	std::size_t at = 0;
	while(at < data.size()) {
		const std::size_t piece = std::min<std::size_t>(data.size() - at, random() % 150u);
		hasher.update(data.substr(at, piece));
		at += piece;
	}
	return hasher.digest();
}

} // namespace

TEST_CASE("sha256: the FIPS 180-4 test vectors, by every path") {
	const std::string million(1'000'000, 'a');
	const std::array<std::pair<std::string_view, std::string_view>, 5> vectors = {{
	    {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
	    {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
	    {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
		 "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
	    {"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrst"
		 "nopqrstu",
		 "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"},
	    {million, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
	}};
	std::mt19937 random(7); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	for(const auto& [message, expected] : vectors) {
		CAPTURE(message.size());
		CHECK(sha256::hex(message) == expected);
		CHECK(hexOf(sha256::digest(message)) == expected);
		CHECK(hexOf(sha256::detail::portableDigest(message)) == expected);
		CHECK(sha256::Hasher().update(message).hex() == expected);
		CHECK(hexOf(digestInPieces(random, message)) == expected);
	}
}

TEST_CASE("sha256: the hasher gives the portable digest for any length, whole or in pieces") {
	INFO("the processor's SHA-256 instructions: ", sha256::detail::hardwareCompression ? "used" : "not on this target");
	std::mt19937 random(2026); // NOLINT(bugprone-random-generator-seed): fixed, so a failure reproduces
	for(int i = 0; i < 1000; ++i) {
		const std::string data = randomBytes(random, random() % 5001u);
		CAPTURE(data.size());
		const auto expected = sha256::detail::portableDigest(data);
		REQUIRE(sha256::digest(data) == expected);
		REQUIRE(digestInPieces(random, data) == expected);
	}
	const std::string large = randomBytes(random, 3u << 20u);
	CHECK(sha256::digest(large) == sha256::detail::portableDigest(large));
	CHECK(digestInPieces(random, large) == sha256::detail::portableDigest(large));
}

TEST_CASE("sha256: a copy of a hasher resumes where it was, and digest() leaves it able to go on") {
	sha256::Hasher hasher;
	hasher.update("tree of ");
	const sha256::Hasher kept = hasher; // the state before the rest, as a tree's sections are resumed
	hasher.update("sections");
	CHECK(hasher.hex() == sha256::hex("tree of sections"));
	CHECK(hasher.hex() == sha256::hex("tree of sections")); // digest() changes nothing
	sha256::Hasher resumed = kept;
	CHECK(resumed.update("another end").hex() == sha256::hex("tree of another end"));
	hasher.update(" and more");
	CHECK(hasher.hex() == sha256::hex("tree of sections and more"));
}

TEST_CASE("sha256: the padding at every length around a chunk's end") {
	for(std::size_t length = 0; length <= 200; ++length) {
		const std::string data(length, static_cast<char>('a' + length % 26));
		CAPTURE(length);
		CHECK(sha256::digest(data) == sha256::detail::portableDigest(data));
	}
}
