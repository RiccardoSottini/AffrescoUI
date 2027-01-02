#pragma once

/// @file
/// Where a server keeps its grants and its sessions. It never holds a secret: only where one is, and its hash.

#include <affresco/core/Json.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::signin {

/// How a secret is kept: its SHA-256, in hexadecimal, and the hash's first part, by which it is found.
struct Kept {
	std::string place; ///< The first 16 digits: what a list shows and a command names it by.
	std::string hash;  ///< All 64, compared in constant time.
};

/// Works out how a secret is kept. @param secret The secret. @return It.
[[nodiscard]] Kept kept(const std::string& secret);
/// Whether two texts are the same, in a time that says nothing of where they differ. @param one A text.
/// @param other Another. @return true if so.
[[nodiscard]] bool sameText(const std::string& one, const std::string& other) noexcept;

/// A way in, given to someone: a table's code, a device's token.
struct Grant {
	Kept secret{};                    ///< Its secret.
	std::string way{};                ///< `code` or `token`.
	std::string id{};                 ///< Whom it signs in: `table-7`.
	std::vector<std::string> roles{}; ///< Only these of the roles its way gives; empty: all of them.
	json names = json::object();      ///< What programs read beside the id: `{"table": 7}`.
	std::int64_t until = 0;           ///< When it ends, in ms since 1970; 0: never.
	std::string note{};               ///< What it is for, for the owner: "Table 7, by the window".
};

/// Someone who is signed in.
struct Session {
	Kept secret{};           ///< Its secret.
	std::string grant{};     ///< The place of the grant it came from.
	std::int64_t until = 0;  ///< When it ends unless it is used, in ms since 1970.
	std::int64_t latest = 0; ///< When it ends, however much it is used.
};

/// Keeps them. Safe to use from any thread; a failed call throws std::runtime_error.
class Vault {
public:
	Vault() = default;
	virtual ~Vault() = default;
	Vault(const Vault&) = delete;
	Vault& operator=(const Vault&) = delete;
	Vault(Vault&&) = delete;
	Vault& operator=(Vault&&) = delete;

	/// Keeps a grant. @param grant It.
	virtual void keep(const Grant& grant) = 0;
	/// A grant. @param place Its secret's place. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Grant> grant(const std::string& place) = 0;
	/// Every grant, the newest first. @return They, at most 10,000.
	[[nodiscard]] virtual std::vector<Grant> grants() = 0;
	/// Takes a grant back, with its sessions. @param place Its secret's place. @return Whether it was there.
	virtual bool takeBack(const std::string& place) = 0;

	/// Keeps a session, new or renewed. @param session It.
	virtual void keep(const Session& session) = 0;
	/// A session. @param place Its secret's place. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Session> session(const std::string& place) = 0;
	/// Ends a session. @param place Its secret's place.
	virtual void end(const std::string& place) = 0;
	/// A number that changes when a session was ended or a grant taken back, by this process or another. @return It.
	[[nodiscard]] virtual std::int64_t endings() = 0;
	/// Forgets what ended before a time. @param now The time, in ms since 1970.
	virtual void forget(std::int64_t now) = 0;
};

/// Opens a vault in tables of its own in a SQLite file, which may be the one the records are in.
/// @param file The file; empty for one in memory.
/// @return It.
/// @throws std::runtime_error If it can't be opened.
[[nodiscard]] std::unique_ptr<Vault> openVault(const std::filesystem::path& file);

} // namespace affresco::signin
