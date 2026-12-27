/// @file
/// Whether an app's home still answers at its address (probeDeviceHome()).

#include "affresco/net/DeviceLink.hpp"

#include "devices/DeviceAddress.hpp"
#include "Tcp.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

namespace affresco::net {

namespace {

constexpr std::chrono::seconds probeTimeout{4}; ///< The longest wait for the home.

/// A question under way: a thread that connects, until this goes.
class Probe {
public:
	/// Asks.
	/// @param executor See probeDeviceHome().
	/// @param home The address; std::nullopt for one that isn't a home's.
	/// @param answered See probeDeviceHome().
	Probe(Executor& executor, std::optional<device::DeviceUrl> home, std::function<void(bool)> answered)
	    : answered_(std::make_shared<std::function<void(bool)>>(std::move(answered))),
	      thread_([this, &executor, home = std::move(home)] {
		      const bool reached =
		          home && tcp::Connection::open(home->address, home->port, probeTimeout, ended_) != nullptr;
		      executor.post([asked = std::weak_ptr(answered_), reached] {
			      if(const auto tell = asked.lock(); tell && *tell) (*tell)(reached);
		      });
	      }) {}
	Probe(const Probe&) = delete;
	Probe& operator=(const Probe&) = delete;
	Probe(Probe&&) = delete;
	Probe& operator=(Probe&&) = delete;
	/// Ends it, and waits for its thread.
	~Probe() {
		ended_ = true;
		thread_.join();
	}

private:
	std::shared_ptr<std::function<void(bool)>> answered_; ///< Whom to tell; gone with this.
	std::atomic<bool> ended_{false};                      ///< This is going.
	std::thread thread_;                                  ///< Connects; started last.
};

} // namespace

std::shared_ptr<void> probeDeviceHome(Executor& executor, std::string_view url, std::function<void(bool)> answered) {
	return std::make_shared<Probe>(executor, device::parseDeviceUrl(url), std::move(answered));
}

} // namespace affresco::net
