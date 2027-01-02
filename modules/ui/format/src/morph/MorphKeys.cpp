/// @file
/// format::MorphKeys: the five rules that give a panel its morph key, on a stable hash.

#include "MorphKeys.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <string>

namespace affresco::format {

namespace {

constexpr std::uint64_t prime = 0x100000001b3ULL; ///< FNV-1a's 64-bit prime.

/// A hash that is a key: 0 means "no key", so a hash that happens to be 0 becomes 1.
/// @param hash The hash.
/// @return It, never 0.
std::uint64_t keyOf(std::uint64_t hash) noexcept { return hash == 0U ? 1U : hash; }

/// Hashes bytes, without their length.
/// @param hash The hash so far.
/// @param text The bytes.
/// @return The hash.
std::uint64_t mix(std::uint64_t hash, std::string_view text) noexcept {
	for(const char c : text) {
		hash ^= static_cast<unsigned char>(c);
		hash *= prime;
	}
	return hash;
}

/// Hashes a value's compact JSON text as morphHash() hashes a string, without writing the text where it can: an
/// integer, a string that needs no escape, a boolean or null. Anything else is written first, with any byte that isn't
/// valid UTF-8 written as U+FFFD (a text cut by bytes), which keeps a key and never throws out of the build.
/// @param hash The hash so far.
/// @param value The value.
/// @return The hash.
std::uint64_t hashJson(std::uint64_t hash, const json& value) {
	if(value.is_number_integer()) {
		std::array<char, 24> digits{};
		const auto written = value.is_number_unsigned()
		                         ? std::to_chars(digits.data(), digits.data() + digits.size(), value.get<std::uint64_t>())
		                         : std::to_chars(digits.data(), digits.data() + digits.size(), value.get<std::int64_t>());
		return morphHash(hash, std::string_view(digits.data(), written.ptr));
	}
	if(value.is_string()) {
		const std::string& text = value.get_ref<const std::string&>();
		const bool plain = std::ranges::none_of(
		    text, [](char c) { return c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20U || c == 0x7f; });
		const bool ascii = std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80U; });
		if(plain && ascii) return morphHash(mix(mix(mix(hash, "\""), text), "\""), std::uint64_t{text.size() + 2U});
	}
	if(value.is_boolean()) return morphHash(hash, value.get<bool>() ? "true" : "false");
	if(value.is_null()) return morphHash(hash, "null");
	return morphHash(hash, value.dump(-1, ' ', false, json::error_handler_t::replace));
}

} // namespace

std::uint64_t morphHash(std::uint64_t hash, std::string_view text) noexcept {
	return morphHash(mix(hash, text), std::uint64_t{text.size()}); // so "ab" + "c" and "a" + "bc" differ
}

std::uint64_t morphHash(std::uint64_t hash, std::uint64_t number) noexcept {
	for(unsigned shift = 0; shift < 64U; shift += 8U) {
		hash ^= (number >> shift) & 0xffU;
		hash *= prime;
	}
	return hash;
}

std::uint64_t morphChildAddress(std::uint64_t parent, std::size_t element) noexcept {
	return morphHash(parent, std::uint64_t{element});
}

std::uint64_t morphComponentAddress(std::string_view component) noexcept {
	return morphHash(morphHash(morphSeed, "component"), component);
}

std::uint64_t morphPlaceKey(std::string_view place) noexcept {
	return keyOf(morphHash(morphHash(morphSeed, "place"), place));
}

std::uint64_t morphIdKey(std::string_view id) noexcept { return keyOf(morphHash(morphHash(morphSeed, "id:"), id)); }

std::uint64_t morphRowKey(std::uint64_t address, const json& key) {
	return keyOf(hashJson(morphHash(address, "key:"), key));
}

std::uint64_t morphItemIdentity(std::uint64_t address, const json& item) {
	if(!item.is_object()) return 0;
	// The item's identity: its "id", else its "ref" ("key" is the repeat's); each hashed with its own name
	for(const auto& [name, prefix] : {std::pair{"id", "id:"}, std::pair{"ref", "ref:"}}) {
		const auto field = item.find(name);
		if(field != item.end() && (field->is_string() || field->is_number()))
			return keyOf(hashJson(morphHash(address, prefix), *field));
	}
	return 0;
}

std::uint64_t MorphSiblings::next(const MorphSource& source, std::string_view type, std::string_view id) {
	if(!framed_ && source.written && !id.empty()) return morphIdKey(id); // 1: an author's id
	if(source.own != 0U) return source.own;                              // 2 and 3, and a named place
	if(framed_)                                                          // 4: the path inside the row or the instance
		return keyOf(morphHash(
		    morphHash(morphHash(morphHash(parent_, "path"), std::uint64_t{source.element}), std::uint64_t{source.row}),
		    type));
	auto counted = std::ranges::find(counts_, type, &std::pair<std::string_view, std::uint64_t>::first);
	if(counted == counts_.end()) counted = counts_.insert(counts_.end(), {type, 0U});
	return keyOf(morphHash(morphHash(morphHash(parent_, "type"), type), counted->second++)); // 5: its number by type
}

} // namespace affresco::format
