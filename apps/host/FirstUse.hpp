#pragma once

/// @file
/// What the host asks the person about when an app first uses it, instead of before the app shows: a page of a browser
/// has little of what a computer has, so asking for all of it at once would ask about things no page can give.

#include "Permissions.hpp"

#include <affresco/format/App.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// Whether a page of a browser can give an app a capability at all. Only the network: a page runs no program, opens no
/// folder of the computer, window or local socket, and this build has no sound, microphone, file dialog or provider of
/// intelligence. What it can't give, an app doesn't get, and says so where it matters.
/// @param capability The capability.
/// @return Whether it can.
[[nodiscard]] bool pageGives(const affresco::format::AppCapability& capability) noexcept;

/// The servers an app declares and the person has not decided about, asked one by one as the app first reaches for
/// them. An app is only ever asked about what its manifest declares, and a server refused is not asked about again
/// until the app is opened again.
class FirstUse {
public:
	/// Reads what there is to ask.
	/// @param app The app's manifest.
	/// @param decisions What the person decided before.
	FirstUse(const affresco::format::AppManifest& app, const Decisions& decisions);

	/// Whether there is nothing to ask about.
	[[nodiscard]] bool empty() const noexcept { return servers_.empty(); }

	/// The capability to ask about, now that the app was refused an address; it is then the one asked, until answered()
	/// or postponed().
	/// @param url The address.
	/// @return It, or std::nullopt: no capability undecided has it, or a question is open.
	[[nodiscard]] std::optional<affresco::format::AppCapability> wanted(std::string_view url);
	/// Says the open question was answered: that server is not asked about again.
	void answered();
	/// Says the open question couldn't be shown: the next use asks again.
	void postponed() noexcept { asking_.reset(); }

private:
	std::vector<affresco::format::AppCapability> servers_; ///< The servers not decided yet.
	std::optional<std::string> asking_;                    ///< The one asked about, by its key.
};

} // namespace host
