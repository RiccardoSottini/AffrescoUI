#pragma once

/// @file
/// Which parts of a value came from another device: what an evaluation traces while DeviceMarks holds any, and what the
/// variables around it carry (modules/ui/screen/README.md, "One app on several devices").

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

/// The parts of a value that came from another device, or were worked out from what did, as places inside it: "" is all
/// of it, "/path" its member; empty: none of it.
using MarkedParts = std::vector<std::string>;

/// The most parts kept one by one: more are the whole value.
inline constexpr std::size_t maxMarkedParts = 256;

/// The parts of a value that lie at a place inside it.
/// @param parts The value's.
/// @param place The place, as a JSON Pointer; "" for all of it.
/// @return Those of the value there.
[[nodiscard]] MarkedParts partsWithin(const MarkedParts& parts, std::string_view place);

/// Adds the parts of a value put inside another.
/// @param parts The other value's.
/// @param inside Those of the value put there.
/// @param place Where it is put, as a JSON Pointer.
void addParts(MarkedParts& parts, const MarkedParts& inside, std::string_view place = {});

/// Which parts of a scope's variables, and of the event its steps see, came from another device.
struct ScopeMarks {
	MarkedParts vars{};                 ///< Of its variables, "/<name>/..." each.
	std::optional<MarkedParts> event{}; ///< Of the event, from here inwards; nothing: as further out.
	/// Its event's marks, if it says any.
	/// @return They, valid as long as it is; null when they are as further out.
	[[nodiscard]] const MarkedParts* ofEvent() const { return event ? &*event : nullptr; }
	/// Whether two scopes' are the same.
	/// @return It.
	[[nodiscard]] bool operator==(const ScopeMarks&) const = default;
};

/// The marks of a scope whose steps see an event of the app's own: nothing of it came from another device.
/// @return They.
[[nodiscard]] inline const std::shared_ptr<const ScopeMarks>& ownEvent() {
	static const auto own = std::make_shared<const ScopeMarks>(ScopeMarks{{}, MarkedParts{}});
	return own;
}

/// Where the marks of what another device wrote are read: DeviceMarks, at an app's home. An evaluation asks it only
/// while it traces what it reads (MarkedReads).
class MarkSource {
public:
	/// Nothing to do.
	virtual ~MarkSource() = default;
	/// The marked parts of what a place holds.
	/// @param place The place, of the state or a record.
	/// @return They.
	[[nodiscard]] virtual MarkedParts parts(std::string_view place) const = 0;
	/// As parts(), for a value copied from the place before the running event: a mark that went or moved since counts.
	/// @param place The place.
	/// @return They.
	[[nodiscard]] virtual MarkedParts partsShown(std::string_view place) const = 0;
	/// Whether a computed value was worked out from a marked place.
	/// @param name Its name.
	/// @return It; true when it can't be told.
	[[nodiscard]] virtual bool marksComputed(std::string_view name) const = 0;
	/// The marked parts of a value of a screen-wide variable: `data`, `settings`, `proposals`, one the host builds.
	/// @param name Its name.
	/// @param place The place read inside it.
	/// @return They.
	[[nodiscard]] virtual MarkedParts variable(std::string_view name, std::string_view place) const = 0;

protected:
	MarkSource() = default;
	MarkSource(const MarkSource&) = default;
	MarkSource& operator=(const MarkSource&) = default;
	MarkSource(MarkSource&&) = default;
	MarkSource& operator=(MarkSource&&) = default;
};

/// What an evaluation read that came from another device.
struct MarkedReads {
	const MarkSource* marks = nullptr; ///< Where the marks are.
	bool any = false;                  ///< Whether it read any.
	bool earlier = false;              ///< Whether it had before its last read.
	bool choices = false;              ///< Whether what only chooses what is read counts too.
	MarkedParts last{};                ///< The parts of what it read last.

	/// Notes a read.
	/// @param parts The parts of the value read.
	void note(MarkedParts parts) {
		earlier = any;
		any = any || !parts.empty();
		last = std::move(parts);
	}
	/// The parts of the value it gave.
	/// @param read Whether the value is what was read last, as it lay: a path and nothing around it.
	/// @return They: all of it when it was worked out from any.
	[[nodiscard]] MarkedParts parts(bool read) const {
		if(!any) return {};
		return read && !earlier ? last : MarkedParts{std::string()};
	}
};

} // namespace affresco::format
