#pragma once

/// @file
/// The keys people sign their decisions with (RFC 0009 section 10): a decision is worth what its signature is.

#include <affresco/core/Json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace affresco::change {

/// What somebody decided, as it is signed. Everything a reader of the history relies on is in it, so a signature can't
/// be taken from one decision to another: not another server's, not another proposal's, nor the same one changed since.
struct Signed {
	std::string server;   ///< The server's name.
	std::string proposal; ///< `p_32`.
	std::string decision; ///< `accept`, `reject` or `sendBack`.
	std::string saw;      ///< The hash of the review that was shown.
	std::string words;    ///< What they said with it.
	std::string by;       ///< Who: their id.

	/// The text that is signed: `affrescoui decision 1`, a line break, and the SHA-256 (`sha256:` and 64 hex digits) of
	/// the other fields as compact JSON with its members in the order of their names. @return It.
	[[nodiscard]] std::string text() const;
};

/// The public keys of the people who decide, by their id.
class Keys {
public:
	/// How many keys one person may have: one for each device.
	static constexpr std::size_t mostKeys = 16;

	/// Takes a key as somebody's. Whoever calls this vouches for it: the infrastructure, or the person's own sign-in.
	/// @param person Their id. @param key `ed25519:` and 64 hex digits.
	/// @return Why it isn't taken (it isn't a key, or one that anybody can sign for); std::nullopt if it is.
	std::optional<std::string> add(const std::string& person, std::string_view key);
	/// Forgets a key. @param person Whose. @param key It. @return false if it isn't there.
	bool remove(const std::string& person, std::string_view key);
	/// Whether a decision is signed with one of its person's keys. @param decision It. @param signature `ed25519:` and
	/// 128 hex digits. @return true if so.
	[[nodiscard]] bool signedBy(const Signed& decision, std::string_view signature) const;

	/// Them all, to keep. @return `{person: [key]}`.
	[[nodiscard]] json toJson() const;
	/// Reads them back; what isn't a key is left out. @param kept toJson(). @return They.
	[[nodiscard]] static Keys fromJson(const json& kept);

private:
	std::map<std::string, std::set<std::string>, std::less<>> keys_; ///< By person.
};

/// A key a person signs with, on their own device: the server never has it.
class SigningKey {
public:
	/// Makes one. @param seed 32 random bytes; forgotten once used.
	explicit SigningKey(std::array<std::uint8_t, 32> seed);
	~SigningKey();
	SigningKey(const SigningKey&) = delete;
	SigningKey& operator=(const SigningKey&) = delete;
	SigningKey(SigningKey&&) = delete;
	SigningKey& operator=(SigningKey&&) = delete;

	/// The public key. @return `ed25519:` and 64 hex digits.
	[[nodiscard]] std::string key() const;
	/// Signs a decision. @param decision It. @return `ed25519:` and 128 hex digits.
	[[nodiscard]] std::string sign(const Signed& decision) const;

private:
	std::array<std::uint8_t, 64> secret_{}; ///< The key.
	std::array<std::uint8_t, 32> public_{}; ///< Its public half.
};

} // namespace affresco::change
