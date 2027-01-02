/// @file
/// The keys people sign their decisions with (affresco/change/Keys.hpp).

#include "affresco/change/Keys.hpp"

#include <affresco/core/JsonDigest.hpp>

#include <monocypher-ed25519.h>
#include <monocypher.h>

#include <algorithm>
#include <span>

namespace affresco::change {

namespace {

/// What every key and signature starts with.
constexpr std::string_view prefix = "ed25519:";

/// Bytes as `ed25519:` and hex digits. @param bytes They. @return It.
std::string written(std::span<const std::uint8_t> bytes) {
	constexpr std::string_view digits = "0123456789abcdef";
	std::string text(prefix);
	for(const std::uint8_t byte : bytes) {
		text += digits[byte >> 4U];
		text += digits[byte & 15U];
	}
	return text;
}

/// Reads what written() wrote, and nothing else: one key has one spelling. @tparam count How many bytes.
/// @param text The text. @return They, or std::nullopt.
template <std::size_t count> std::optional<std::array<std::uint8_t, count>> bytesOf(std::string_view text) {
	if(!text.starts_with(prefix) || text.size() != prefix.size() + 2 * count) return std::nullopt;
	text.remove_prefix(prefix.size());
	std::array<std::uint8_t, count> bytes{};
	for(std::size_t i = 0; i < text.size(); ++i) {
		const char c = text[i];
		const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
		if(digit < 0) return std::nullopt;
		bytes.at(i / 2) = static_cast<std::uint8_t>(bytes.at(i / 2) * 16 + digit);
	}
	return bytes;
}

/// Whether anybody can sign for a key: one of the few points that a multiple of eight makes nothing of.
/// @param key The key. @return true if so.
bool weak(const std::array<std::uint8_t, 32>& key) {
	std::array<std::uint8_t, 32> point{}, scalar{}, shared{};
	scalar.fill(7);
	crypto_eddsa_to_x25519(point.data(), key.data());
	crypto_x25519(shared.data(), scalar.data(), point.data());
	return std::ranges::all_of(shared, [](std::uint8_t byte) { return byte == 0; });
}

} // namespace

std::string Signed::text() const {
	const json fields = {{"by", by},   {"decision", decision}, {"proposal", proposal},
	                     {"saw", saw}, {"server", server},     {"words", words}};
	return "affrescoui decision 1\n" + jsonDigest(fields);
}

std::optional<std::string> Keys::add(const std::string& person, std::string_view key) {
	if(person.empty()) return "a key is somebody's";
	const auto bytes = bytesOf<32>(key);
	if(!bytes) return "a key is \"ed25519:\" and 64 hex digits, in lower case";
	if(weak(*bytes)) return "anybody can sign for this key";
	std::set<std::string>& theirs = keys_[person];
	if(theirs.size() >= mostKeys && !theirs.contains(std::string(key))) return "too many keys: take one out first";
	theirs.emplace(key);
	return std::nullopt;
}

bool Keys::remove(const std::string& person, std::string_view key) {
	const auto theirs = keys_.find(person);
	return theirs != keys_.end() && theirs->second.erase(std::string(key)) > 0;
}

bool Keys::signedBy(const Signed& decision, std::string_view signature) const {
	const auto bytes = bytesOf<64>(signature);
	const auto theirs = keys_.find(decision.by);
	if(!bytes || theirs == keys_.end()) return false;
	const std::string text = decision.text();
	return std::ranges::any_of(theirs->second, [&](const std::string& key) {
		const auto point = bytesOf<32>(key);
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): text as the bytes it is
		const auto* message = reinterpret_cast<const std::uint8_t*>(text.data());
		return point && crypto_ed25519_check(bytes->data(), point->data(), message, text.size()) == 0;
	});
}

json Keys::toJson() const {
	json kept = json::object();
	for(const auto& [person, keys] : keys_)
		if(!keys.empty()) kept[person] = keys;
	return kept;
}

Keys Keys::fromJson(const json& kept) {
	Keys keys;
	if(!kept.is_object()) return keys;
	for(const auto& [person, theirs] : kept.items())
		if(theirs.is_array())
			for(const json& key : theirs)
				if(key.is_string()) static_cast<void>(keys.add(person, key.get<std::string>()));
	return keys;
}

SigningKey::SigningKey(std::array<std::uint8_t, 32> seed) {
	crypto_ed25519_key_pair(secret_.data(), public_.data(), seed.data()); // wipes the seed
}

SigningKey::~SigningKey() { crypto_wipe(secret_.data(), secret_.size()); }

std::string SigningKey::key() const { return written(public_); }

std::string SigningKey::sign(const Signed& decision) const {
	const std::string text = decision.text();
	std::array<std::uint8_t, 64> signature{};
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): text as the bytes it is
	const auto* message = reinterpret_cast<const std::uint8_t*>(text.data());
	crypto_ed25519_sign(signature.data(), secret_.data(), message, text.size());
	return written(signature);
}

} // namespace affresco::change
