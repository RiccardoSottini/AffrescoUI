#pragma once

/// @file
/// A grant (RFC 0009 section 9): what lets somebody in, and what of it they may do. The first of a chain is given by
/// whoever runs the server (a table's code, a device's token); the others hand on part of the one before them.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::signin {

/// How a secret is kept: its SHA-256, in hexadecimal, and the hash's first part, by which it is found.
struct Kept {
	std::string place; ///< The first 16 digits: what a list shows and a command names it by.
	std::string hash;  ///< All 64, compared in constant time.
};

/// Works out how a secret is kept. @param secret The secret. @return It.
[[nodiscard]] Kept kept(const std::string& secret);

/// The bounds of a grant that somebody asks for, checked before anything else is done with it.
struct GrantLimits {
	static constexpr std::size_t bytes = 8192;          ///< All of it, as it is kept.
	static constexpr std::size_t name = 64;             ///< Who it is for.
	static constexpr std::size_t note = 500;            ///< Its sentence.
	static constexpr std::size_t roles = 16;            ///< Roles it names.
	static constexpr std::size_t may = 256;             ///< Commands it names.
	static constexpr std::size_t handedOn = 100;        ///< Grants handed on from one grant, at the same time.
	static constexpr std::int64_t runs = 1'000'000'000; ///< Runs it may count.
};

/// A grant. What a chain allows is what every grant in it allows, so one can only narrow the one before it.
struct Grant {
	Kept secret{};                    ///< Its secret, as it is kept.
	std::string way{};                ///< `code` or `token`: how it is shown. One that was handed on has the first's.
	std::string id{};                 ///< Whom it signs in: `table-7`. One that was handed on has the first's.
	std::vector<std::string> roles{}; ///< Only these of the roles there are; empty: all of them.
	json names = json::object();      ///< What programs read beside the id: `{"table": 7}`. As `id`.
	std::int64_t until = 0;           ///< When it ends, in ms since 1970; 0: never.
	std::string note{};               ///< What it is for: "Table 7, by the window".

	std::string to{};     ///< Who holds it, `agent/assistant`; "" for the one it signs in.
	std::string by{};     ///< Who gave it: a viewer's id, or `agent/...`; "" for whoever runs the server.
	std::string parent{}; ///< The place of the grant it is part of; "" for the first.
	std::optional<std::vector<std::string>> may{}; ///< Only `read` and these commands, if it says.
	std::string when{};            ///< Only the records where this holds: `(<= it.total 6000)`; "": all.
	std::vector<std::string> on{}; ///< The models `when` is about, worked out when it was given.
	std::int64_t runs = 0;         ///< It runs so many commands at most; 0: it doesn't count them.
	std::int64_t made = 0;         ///< When it was given, in ms since 1970.
	std::string signature{};       ///< See signatureOf().
};

/// A grant as it is kept and signed. @param grant It. @return Every field of it but the signature.
[[nodiscard]] json recordOf(const Grant& grant);
/// Reads one back. The bytes may be anything: every field is checked, and one that isn't known refuses it, so that a
/// grant is never read as allowing more than it says.
/// @param record It, as text. @param signature Its signature. @return The grant.
/// @throws DocumentError If it isn't one.
[[nodiscard]] Grant readRecord(std::string_view record, std::string signature);
/// Reads what somebody asks to hand on: `{"to", "about", "roles", "may", "when", "until", "runs"}`, as
/// server::readGrantForm() gives it. Whether they may isn't looked at.
/// @param asked It. Untrusted. @return A grant with these fields.
/// @throws DocumentError If a field is unknown, malformed or too large.
[[nodiscard]] Grant askedFor(const json& asked);

/// The signature of a grant with the server's own key (HMAC-SHA-256): over all of it and the signature of the one it
/// is part of, so that a grant can't be changed, or moved to another chain.
/// @param grant It. @param parent The signature of the grant before it, or "". @param key The key.
/// @return 64 hexadecimal digits.
[[nodiscard]] std::string signatureOf(const Grant& grant, std::string_view parent, std::string_view key);

} // namespace affresco::signin
