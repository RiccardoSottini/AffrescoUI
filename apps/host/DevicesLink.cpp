/// @file
/// host::deviceShareLink(): the panel's link over net::DeviceServer and DeviceHome.

#include "DevicesLink.hpp"

#include "Assets.hpp"

#include <affresco/DeviceSync.hpp>
#include <affresco/net/DeviceLink.hpp>

#include <chrono>
#include <exception>
#include <memory>
#include <string>
#include <utility>

namespace host {

namespace {

/// What the link holds while it is started.
struct Sharing {
	affresco::Executor& executor;                          ///< The main thread.
	affresco::Screen& screen;                              ///< The app's screen.
	std::filesystem::path site;                            ///< The browser build's folder, or empty.
	bool loopbackOnly = false;                             ///< Whether only this computer can reach it.
	std::unique_ptr<affresco::DeviceHome> home{};          ///< Shares the screen; outlives the server's callbacks.
	std::unique_ptr<affresco::net::DeviceServer> server{}; ///< Takes the devices.

	/// Starts listening.
	/// @param arrived Told of each device that comes.
	/// @param gone Told of each device whose channel closes by itself.
	/// @return What is in the way.
	ShareProblem start(std::function<void(DeviceArrival)> arrived, std::function<void(std::string)> gone) {
		if(site.empty()) return ShareProblem::NoSite;
		try {
			home = std::make_unique<affresco::DeviceHome>(screen);
			home->onGone.connect([gone = std::move(gone)](const std::string& id) { gone(id); });
			server = std::make_unique<affresco::net::DeviceServer>(
			    executor,
			    [this, arrived = std::move(arrived)](std::unique_ptr<affresco::Channel> channel,
				                                     affresco::net::DeviceInfo device) {
				    home->add(std::move(channel), device.id);
				    arrived({std::move(device.id), std::move(device.name)});
			    },
			    options());
		} catch(const std::exception& error) { // the page went, or the system refused the port
			affresco::log(affresco::LogLevel::Warning,
			              std::string("AffrescoUI host: could not share with other devices: ") + error.what());
			stop();
			return ShareProblem::Refused;
		}
		return ShareProblem::None;
	}

	/// What the server accepts: the site, who can reach it, and the defaults.
	/// @return It.
	[[nodiscard]] affresco::net::DeviceServerOptions options() const {
		affresco::net::DeviceServerOptions options;
		options.site = site;
		options.loopbackOnly = loopbackOnly;
		return options;
	}

	/// Ends the server, then the home, which closes the devices' channels.
	void stop() {
		server.reset();
		home.reset();
	}

	/// Disconnects a device for good.
	/// @param id Its id.
	void forget(const std::string& id) const {
		if(server) server->forget(id);
		if(home) home->remove(id);
	}
};

} // namespace

DeviceShareLink deviceShareLink(affresco::Executor& executor, affresco::Screen& screen, std::filesystem::path site,
                                bool loopbackOnly) {
	const auto sharing = std::make_shared<Sharing>(
	    Sharing{.executor = executor, .screen = screen, .site = std::move(site), .loopbackOnly = loopbackOnly});
	DeviceShareLink link;
	link.start = [sharing](std::function<void(DeviceArrival)> arrived, std::function<void(std::string)> gone) {
		return sharing->start(std::move(arrived), std::move(gone));
	};
	link.newCode = [sharing] { return sharing->server ? sharing->server->newCode() : std::string(); };
	link.endCode = [sharing] {
		if(sharing->server) sharing->server->endCode();
	};
	link.codeLive = [sharing] { return sharing->server && sharing->server->codeLive(); };
	link.forget = [sharing](const std::string& id) { sharing->forget(id); };
	link.canUndo = [sharing] { return sharing->home && sharing->home->canUndo(); };
	link.undo = [sharing] {
		if(sharing->home) static_cast<void>(sharing->home->undo());
	};
	link.stop = [sharing] { sharing->stop(); };
	link.now = [] { return std::chrono::steady_clock::now(); };
	link.codeLifetime =
	    std::chrono::duration_cast<std::chrono::seconds>(affresco::net::DeviceServerOptions{}.codeLifetime);
	return link;
}

std::filesystem::path deviceSiteOfRun(const std::filesystem::path& given) {
	const std::filesystem::path built = AFFRESCOUI_EXAMPLES_ASSETS; // a source tree's examples, gone in a release
	return deviceSite(given, programFile().parent_path(),
	                  assetsDirectory() == built ? built.parent_path() : std::filesystem::path());
}

} // namespace host
