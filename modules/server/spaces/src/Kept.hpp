#pragma once

/// @file
/// What a space keeps beside its records: the versions of its program, each naming the one before it, whether it is
/// on, and what an agent proposed. And its records, counted.

#include "Text.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/server/Records.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace affresco::spaces {

/// A version of a space's program.
struct Version {
	std::int64_t number = 0; ///< 1 for the first.
	std::string parent{};    ///< The hash of the one before it, or "".
	std::string by{};        ///< Who made it: a viewer's id; "app" for the app's own files.
	std::int64_t at = 0;     ///< When, in ms since 1970.
	std::string about{};     ///< What changed, in its maker's words.
	Files files{};           ///< The program.

	/// It as it is kept. @return `{"number", "parent", "by", "at", "about", "files"}`.
	[[nodiscard]] json toJson() const;
	/// What names it. @return The SHA-256 of toJson().
	[[nodiscard]] std::string hash() const;
};

/// The versions of one space, in its store.
class Kept {
public:
	/// Opens them. @param store The space's store; outlives this. @param versions The most kept.
	/// @throws std::runtime_error If they aren't what was kept: a version doesn't have the hash that names it.
	Kept(data::Store& store, std::size_t versions);

	/// The newest. @return It, or std::nullopt before the first.
	[[nodiscard]] const std::optional<Version>& head() const noexcept { return head_; }
	/// An earlier one. @param number Its number. @return It, or std::nullopt if it isn't kept.
	[[nodiscard]] std::optional<Version> at(std::int64_t number) const;
	/// The numbers kept. @return The oldest one's; 0 before the first.
	[[nodiscard]] std::int64_t oldest() const noexcept { return oldest_; }
	/// A version as it would follow the newest. @param version It. @return It, with its number and its parent.
	[[nodiscard]] Version numbered(Version version) const;
	/// Adds one. @param version It, as numbered() gives it.
	void add(Version version);

	/// Whether the owner lets it run. @return true unless it was switched off.
	[[nodiscard]] bool on() const noexcept { return on_; }
	/// Switches it. @param on Whether it runs.
	void setOn(bool on);
	/// What an agent proposed. @return A Version as toJson() gives it, its parent what it was made from; or null.
	[[nodiscard]] json proposed() const;
	/// Keeps what an agent proposed, in place of what was there. @param proposal It; null for none.
	void propose(const json& proposal);
	/// What the app's own folder held when it was last read. @return Its files' hash, or "".
	[[nodiscard]] std::string seed() const;
	/// Keeps it. @param hash The files' hash.
	void setSeed(const std::string& hash);

private:
	/// Reads one, and checks its hash. @param number Its number. @param hash What names it. @return It.
	[[nodiscard]] Version read(std::int64_t number, const std::string& hash) const;
	/// Writes what says which versions there are, and whether it is on.
	void keepHead();

	data::Store& store_;            ///< The store.
	std::int64_t versions_;         ///< The most kept.
	std::optional<Version> head_{}; ///< See head().
	json hashes_ = json::object();  ///< The hashes of those kept, by number.
	std::int64_t oldest_ = 0;       ///< See oldest().
	bool on_ = true;                ///< See on().
};

/// A space's records, within its limits. @param store Its store; outlives them. @param limits The limits.
/// @return They: a write past a limit throws data::DataError "limit".
[[nodiscard]] std::shared_ptr<server::Records> countedRecords(data::Store& store, const Limits& limits);
/// How many records a space has, of all its models. @param store Its store. @return The number.
[[nodiscard]] std::size_t recordsOf(const data::Store& store);
/// How large its database is, with what was written last. @param store Its store. @return Bytes; 0 in memory.
[[nodiscard]] std::uintmax_t bytesOf(const data::Store& store);

} // namespace affresco::spaces
