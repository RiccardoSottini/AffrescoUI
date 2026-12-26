#pragma once

/// @file
/// devices::ChangeLog: when each shared place and each record last changed at an app's home, and who changed it.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::devices {

/// A record: its collection and its id.
using RecordKey = std::pair<std::string, std::string>;

/// The latest change of each shared place and record, never the values: what a device lacks is told by a number, and
/// its values are read when they are sent. So a device that reads slowly makes the home keep nothing more, and it gets
/// each value once, as it is then.
///
/// Changes are numbered from 1, across the state and the records. Bounded: with too many places a shared root counts as
/// changed whole, and with too many records a collection does.
class ChangeLog {
public:
	static constexpr std::size_t maxPlaces = 4096;   ///< Places told one by one.
	static constexpr std::size_t maxRecords = 16384; ///< Records told one by one.

	/// The latest change.
	/// @return Its number; 0 before the first.
	[[nodiscard]] std::uint64_t latest() const noexcept { return latest_; }
	/// Begins a change: what is noted until the next has its number.
	/// @return The number.
	std::uint64_t begin() noexcept { return ++latest_; }
	/// Notes that a place changed. The places inside it are told by it from now on.
	/// @param place The place.
	/// @param root The shared root it is in.
	/// @param author The device that changed it, or "" for the home.
	void note(const std::string& place, const std::string& root, const std::string& author);
	/// Notes that a record was stored, changed or deleted.
	/// @param record The record.
	/// @param author The device that did it, or "".
	void note(const RecordKey& record, const std::string& author);
	/// Notes that any record of a collection may have changed.
	/// @param collection The collection.
	void noteAll(const std::string& collection);

	/// Whether someone else changed a place, or one around it or inside it, after a change.
	/// @param place The place.
	/// @param after The number of the change.
	/// @param author Whose own changes don't count.
	/// @return Whether someone did.
	[[nodiscard]] bool changedByOthers(std::string_view place, std::uint64_t after, std::string_view author) const;
	/// Whether someone else changed a record after a change.
	/// @param record The record.
	/// @param after The number of the change.
	/// @param author Whose own changes don't count.
	/// @return Whether someone did.
	[[nodiscard]] bool changedByOthers(const RecordKey& record, std::uint64_t after, std::string_view author) const;

	/// The places changed after a change.
	/// @param after Its number.
	/// @param author Whose own changes are left out: it has them.
	/// @return They, none inside another.
	[[nodiscard]] std::vector<std::string> placesSince(std::uint64_t after, std::string_view author) const;
	/// The records changed after a change, but those of a collection that changed whole.
	/// @param after Its number.
	/// @return They, by collection.
	[[nodiscard]] std::vector<RecordKey> recordsSince(std::uint64_t after) const;
	/// The collections that changed whole after a change.
	/// @param after Its number.
	/// @return Their names.
	[[nodiscard]] std::vector<std::string> collectionsSince(std::uint64_t after) const;

private:
	/// A change.
	struct Change {
		std::uint64_t number = 0; ///< Its number.
		std::string author;       ///< Who made it.
		std::string root;         ///< For a place, the shared root it is in.
	};
	/// Makes each shared root one place.
	void gatherPlaces();

	std::uint64_t latest_ = 0;                                      ///< See latest().
	std::map<std::string, Change, std::less<>> places_;             ///< The latest change of each place.
	std::map<RecordKey, Change> records_;                           ///< The latest change of each record.
	std::map<std::string, std::uint64_t, std::less<>> collections_; ///< When each collection last changed whole.
};

} // namespace affresco::devices
