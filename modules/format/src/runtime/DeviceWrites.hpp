#pragma once

/// @file
/// format::DeviceWrites: at an app's home, what follows from a write another device sent. The steps a `watch`, an
/// `onShow` or an `onHide` then runs have the authority code by a stranger has, as after an agent's run.

#include "DeviceMarks.hpp"
#include "ProgramAuthority.hpp"
#include "Reads.hpp"
#include "StepAuthority.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

struct Engine;

/// Whose code led to steps that follow from another device's write: "device", as the permission rules name it,
/// with a name no author of a revision has.
inline constexpr std::string_view deviceWriteAuthor = "device/write";

/// Whether steps follow from a write another device sent.
/// @param authors Who led to them (StepAuthority::authors).
/// @return Whether they do.
[[nodiscard]] bool followsDeviceWrite(std::span<const std::string> authors);

/// The places of the state and the records a device's write changed, or what followed from one, until the update that
/// brings the UI in line with them ends. A handler that update sets off by reading one of them runs with
/// deviceWriteAuthor among its authors, and so does all it leads to: what it writes in turn is noted here too. So a
/// control or a review step, and a use of a service or a connection, is refused there, however many handlers lie in
/// between. The app's own timers read the state as any other value, with the app's authority.
/// Invariants: main thread only; costs nothing while no device wrote.
class DeviceWrites {
public:
	/// Nothing yet.
	/// @param engine The runtime; outlives this object.
	explicit DeviceWrites(Engine& engine) noexcept : engine_(engine), marks_(engine) {}

	/// Which places hold what another device wrote.
	/// @return They.
	[[nodiscard]] DeviceMarks& marks() noexcept { return marks_; }
	/// As marks().
	/// @return They.
	[[nodiscard]] const DeviceMarks& marks() const noexcept { return marks_; }

	/// Runs a write another device sent: what it changes is noted.
	/// @param write Writes the state (Mirror::replace()) or the records.
	void run(const std::function<void()>& write);
	/// A place was written: noted if what runs now follows from a device's write.
	/// @param place The place of the state or the records, "" for any of the state.
	void wrote(std::string_view place);

	/// The authority a handler set off by the running update has, if what it read was written so.
	/// @param reads What it read; nullptr when that isn't known: any such write counts.
	/// @return It, with whoever leads to the update besides; std::nullopt when the write was the app's or its person's.
	[[nodiscard]] std::optional<StepAuthority> authority(const ReadSet* reads) const;
	/// Whether the last update brought in what followed from a device's write, or the next one will.
	/// @return It.
	[[nodiscard]] bool ledTo() const noexcept { return ledTo_ || !noted_.empty(); }

	/// An update, as long as it lives.
	class UpdateScope {
	public:
		/// Takes the places noted so far.
		/// @param writes The writes; outlive the scope.
		explicit UpdateScope(DeviceWrites& writes);
		/// Forgets them.
		~UpdateScope() {
			writes_.shown_.clear();
			writes_.marks_.updated();
		}
		UpdateScope(const UpdateScope&) = delete;
		UpdateScope& operator=(const UpdateScope&) = delete;
		UpdateScope(UpdateScope&&) = delete;
		UpdateScope& operator=(UpdateScope&&) = delete;

	private:
		DeviceWrites& writes_; ///< The writes.
	};

private:
	/// Whether a place read was written so.
	/// @param place The place, of the state, the records or a computed value.
	/// @param depth How many computed values led here.
	/// @return It; true when it can't be told.
	[[nodiscard]] bool reached(std::string_view place, int depth) const;

	Engine& engine_;                 ///< The runtime.
	std::vector<std::string> noted_; ///< Written since the last update began; "" for any place.
	std::vector<std::string> shown_; ///< Those the running update brings in.
	bool ledTo_ = false;             ///< See ledTo().
	DeviceMarks marks_;              ///< See marks().
};

/// Scheduling a handler the running update set off, as long as it lives: with DeviceWrites::authority(), if there is
/// one, else as whatever leads to the update.
class SetOffScope {
public:
	/// Sets it.
	/// @param engine The runtime; outlives the scope.
	/// @param reads What the handler was set off by reading; nullptr when that isn't known.
	SetOffScope(Engine& engine, const ReadSet* reads);
	~SetOffScope() = default;
	SetOffScope(const SetOffScope&) = delete;
	SetOffScope& operator=(const SetOffScope&) = delete;
	SetOffScope(SetOffScope&&) = delete;
	SetOffScope& operator=(SetOffScope&&) = delete;

private:
	std::optional<StepAuthority> authority_; ///< See DeviceWrites::authority().
	std::optional<AuthorityScope> scope_;    ///< Set while there is one.
};

} // namespace affresco::format
