#pragma once

/// @file
/// The operations a server's callers registered, by the hash of their text, and what of the server each caller uses
/// (RFC 0009 sections 6.2 and 10.2). A public server answers registered operations only: nobody can ask it a question
/// it hasn't seen.

#include <affresco/data/Where.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::graphql {

/// How many operations a server keeps.
inline constexpr std::size_t maxRegistered = 10'000;
/// How many callers are told apart in a day, for one part and one role; the others are counted together, as "".
inline constexpr std::size_t maxCallersOfAPart = 1'000;
/// How many days uses are kept.
inline constexpr std::int64_t daysOfUses = 30;

/// An operation that was registered.
struct Registered {
	std::string hash{};  ///< The SHA-256 of its text, in hexadecimal.
	std::string role{};  ///< The role it is for.
	std::string text{};  ///< Its document.
	std::string by{};    ///< Who registered it.
	std::int64_t at = 0; ///< When, in ms since 1970.
};

/// That a caller used a part of the server.
struct Use {
	std::string part{};      ///< Its place in the server's document: `/models/dishes/fields/price`.
	std::string role{};      ///< The role the caller asked as.
	std::string caller{};    ///< The caller's id; "" for the callers past maxCallersOfAPart.
	std::int64_t day = 0;    ///< The day, in days since 1970; the latest, where several are summed.
	std::uint64_t count = 0; ///< How many operations used it.
};

/// Where both are kept. Safe to use from any thread; a failed call throws data::DataError.
class Ledger {
public:
	Ledger() = default;
	virtual ~Ledger() = default;
	Ledger(const Ledger&) = delete;
	Ledger& operator=(const Ledger&) = delete;
	Ledger(Ledger&&) = delete;
	Ledger& operator=(Ledger&&) = delete;

	/// Keeps an operation; one that is there stays as it is. @param operation It.
	/// @return false if there are maxRegistered already.
	virtual bool keep(const Registered& operation) = 0;
	/// An operation. @param role The role. @param hash Its hash. @return It, or std::nullopt.
	[[nodiscard]] virtual std::optional<Registered> find(const std::string& role, const std::string& hash) = 0;
	/// Every operation, by role and then in the order they came. @return They.
	[[nodiscard]] virtual std::vector<Registered> registered() = 0;
	/// Takes an operation out: it is refused from then on. @param role The role. @param hash Its hash.
	/// @return Whether it was there.
	virtual bool remove(const std::string& role, const std::string& hash) = 0;

	/// Counts uses, beside those that are there. @param uses They.
	virtual void add(const std::vector<Use>& uses) = 0;
	/// Who uses a part, or anything in it. @param part The part: `/models/dishes`. @param since The first day.
	/// @return A sum for each caller and role, the largest first, at most 1,000. A caller's operation counts for each
	/// part it uses.
	[[nodiscard]] virtual std::vector<Use> usesOf(const std::string& part, std::int64_t since) = 0;
	/// Forgets uses. @param before The first day that is kept.
	virtual void forget(std::int64_t before) = 0;
};

/// Opens a ledger in tables of its own, which may be beside the records: a server's processes then share it.
/// @param where Where; by itself, in memory.
/// @return It.
/// @throws data::DataError If it can't be opened.
[[nodiscard]] std::unique_ptr<Ledger> openLedger(const data::Where& where);

/// Reads an operation's id, as a request names it. @param id `sha256:` and 64 digits. @return The digits, or
/// std::nullopt.
[[nodiscard]] std::optional<std::string> hashOf(std::string_view id);

} // namespace affresco::graphql
