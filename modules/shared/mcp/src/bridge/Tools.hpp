#pragma once

/// @file
/// The tools of the bridge to a running app: what each needs, and the table that names them (Bridge.hpp).

#include "bridge/HostLink.hpp"
#include "bridge/Replies.hpp"
#include "bridge/Requests.hpp"

#include <affresco/mcp/Bridge.hpp>
#include <affresco/mcp/Server.hpp>

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::mcp {

/// What the tools share: the app, the requests waiting, and what the agent last read.
struct Workbench {
	/// Makes it.
	/// @param given How to reach the app.
	/// @param host The link's options.
	Workbench(BridgeOptions given, HostOptions host) : options(std::move(given)), link(std::move(host)) {}

	const BridgeOptions options;     ///< How to reach the app, and what is used besides it.
	Requests requests;               ///< What people asked for from the app.
	HostLink link;                   ///< The app.
	std::function<bool()> listening; ///< Whether the agent listens to channel events.
	mutable std::mutex mutex;        ///< Guards what follows.
	std::string client = "agent";    ///< The name the client gave itself: the revisions' author.
	std::optional<json> seen;        ///< The document, with the live state, the agent last read whole.

	/// Gives the client's name.
	/// @return It.
	[[nodiscard]] std::string author() const {
		const std::scoped_lock lock(mutex);
		return client;
	}
	/// Asks the app something.
	/// @param message The message.
	/// @return The answer.
	[[nodiscard]] json ask(json message) { return link.request(std::move(message)); }
	/// Tells the app that a request asked from inside it reached the agent: its chat shows the agent working until the
	/// reply. A client on another socket shows its requests' progress itself, so nothing is sent for those.
	/// @param request The request.
	void working(const json& request);
};

/// A tool's work: reads the call, and answers.
using Work = Answer (*)(Workbench&, const Request&);

/// Gives the tools' work, by name.
/// @return The table.
[[nodiscard]] const std::map<std::string_view, Work>& bridgeTools();

/// The get_screen tool: the facts, then the document (whole, or what changed since the last read), one node or the
/// outline.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
[[nodiscard]] Answer getScreen(Workbench& bench, const Request& call);

/// The run_scenarios tool: plays a scenarios file, or the agent's own scenarios on its screen, on the running screen's
/// document.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
[[nodiscard]] Answer runScenarios(Workbench& bench, const Request& call);
/// The get_contributions tool: an app's contribution points, exports and installable parts.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
[[nodiscard]] Answer getContributions(Workbench& bench, const Request& call);
/// The check_composition tool: proves a feature from another app on the running document.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer: the proof's reasons, never the document.
[[nodiscard]] Answer checkComposition(Workbench& bench, const Request& call);
/// The install_feature tool: proves a feature, and proposes the install revision the proof made.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
[[nodiscard]] Answer installFeature(Workbench& bench, const Request& call);

} // namespace affresco::mcp
