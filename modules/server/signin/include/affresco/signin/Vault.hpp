#pragma once

/// @file
/// Where a server keeps its grants and its sessions. It never holds a secret of theirs: only where one
/// is, and its hash.

#include <affresco/core/Json.hpp>
#include <affresco/data/Where.hpp>
#include <affresco/signin/Grant.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::signin {

/// Whether two texts are the same, in a time that says nothing of where they differ. @param one A text.
/// @param other Another. @return true if so.
[[nodiscard]] bool sameText(const std::string& one, const std::string& other) noexcept;

/// A grant that counts its runs.
struct Count {
	std::string place;     ///< Its place.
	std::int64_t most = 0; ///< How many it allows.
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

	/// The server's own key, which signs its grants (signatureOf()): made once, and never beside them. @return It.
	[[nodiscard]] virtual const std::string& key() const noexcept = 0;
	/// Keeps a grant, signed. @param grant It.
	virtual void keep(const Grant& grant) = 0;
	/// A grant, its signature not checked (Book::chain() does). @param place Its secret's place. @return It, or
	/// std::nullopt.
	[[nodiscard]] virtual std::optional<Grant> grant(const std::string& place) = 0;
	/// Every grant, the newest first. @return They, at most 10,000.
	[[nodiscard]] virtual std::vector<Grant> grants() = 0;
	/// How many grants were handed on from one. @param place Its place. @return The number.
	[[nodiscard]] virtual std::size_t handedOn(const std::string& place) = 0;
	/// Counts a run against grants, all or none, whoever else counts at the same time. @param counts They.
	/// @return false, with nothing counted, if one has none left.
	[[nodiscard]] virtual bool spend(const std::vector<Count>& counts) = 0;
	/// Counts a run no more. @param counts The grants.
	virtual void giveBack(const std::vector<Count>& counts) = 0;
	/// How many runs a grant has counted. @param place Its place. @return The number.
	[[nodiscard]] virtual std::int64_t used(const std::string& place) = 0;
	/// Takes a grant back, with every one that was handed on from it, and their sessions. @param place Its secret's
	/// place. @return Whether it was there.
	virtual bool takeBack(const std::string& place) = 0;

	/// Keeps a session, new or renewed. @param session It.
	virtual void keep(const Session& session) = 0;
	/// A session. @param place Its secret's place. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Session> session(const std::string& place) = 0;
	/// Ends a session. @param place Its secret's place.
	virtual void end(const std::string& place) = 0;
	/// A number that changes when a session was ended or a grant taken back, by this process or another. @return It.
	[[nodiscard]] virtual std::int64_t endings() = 0;
	/// Ends the sessions a grant has beyond a number, those soonest over first. @param grant The place of the grant.
	/// @param most How many may stay. @return Whether any ended.
	virtual bool keepTo(const std::string& grant, std::int64_t most) = 0;
	/// Forgets what ended before a time. @param now The time, in ms since 1970.
	virtual void forget(std::int64_t now) = 0;
};

/// Opens a vault in tables of its own, which may be beside the records: a server's processes then share its sessions,
/// and what one of them takes back is taken back in all.
/// @param where Where; by itself, in memory.
/// @param key The server's key, where an infrastructure provides it. Empty: it is in `<file>.key`, which only its owner
/// may read, and is made if there is none; in memory it is a new one.
/// @return It.
/// @throws std::runtime_error If it can't be opened, if others may read the key, or if several processes may share
/// where it is and no key is given: each would refuse what another signed.
[[nodiscard]] std::unique_ptr<Vault> openVault(const data::Where& where, std::string key = {});

} // namespace affresco::signin
