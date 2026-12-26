/// @file
/// The device server: listening on the local network, admitting connections, and handing devices over.

#include "devices/DeviceAddress.hpp"
#include "devices/DeviceConnection.hpp"
#include "Tcp.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/net/DeviceLink.hpp"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace affresco::net {

namespace {

constexpr double connectionBurst = 60;      ///< Connections one address may open at once: a page loads about ten files.
constexpr double connectionsPerSecond = 10; ///< And then, each second.

} // namespace

/// The listener, the connections not settled yet, and what every connection shares.
class DeviceServer::State : public std::enable_shared_from_this<State> {
public:
	/// Takes the server's parts (start() starts it).
	/// @param shared What every connection shares.
	/// @param onConnected Receives each device.
	/// @param listeners The listening sockets.
	State(std::shared_ptr<device::DeviceShared> shared, Connected onConnected,
	      std::unique_ptr<tcp::Listeners> listeners)
	    : shared_(std::move(shared)), onConnected_(std::move(onConnected)), listeners_(std::move(listeners)),
	      rate_(connectionBurst, connectionsPerSecond) {}
	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State(State&&) = delete;
	State& operator=(State&&) = delete;
	/// Stops (stop() must have run).
	~State() = default;

	/// Listens on the addresses this machine has now.
	/// @throws std::runtime_error If it has some, and none can be listened on.
	void start() {
		std::string error;
		if(listen(error).empty() && !error.empty())
			throw std::runtime_error("Can't listen for devices on the local network: " + error);
		acceptor_ = std::thread([this] { acceptLoop(); });
	}

	/// Stops listening, ends the connections not settled yet and forgets every device.
	void stop() {
		listeners_->close();
		if(acceptor_.joinable()) acceptor_.join();
		std::unordered_map<device::DeviceConnection*, std::unique_ptr<device::DeviceConnection>> pending;
		{
			const std::scoped_lock lock(mutex_);
			pending.swap(pending_);
			ended_.clear();
		}
		pending.clear(); // waits for their threads, without the lock they take
		shared_->keys.forgetAll();
	}

	/// See DeviceServer::newCode().
	std::string newCode() {
		std::string error;
		const std::vector<std::string> addresses = listen(error); // the network may have changed since
		if(addresses.empty()) {
			shared_->keys.endCode();
			if(!error.empty()) log(LogLevel::Warning, "Can't listen for devices on the local network: " + error);
			return {};
		}
		std::string secret = shared_->keys.newCode().text();
		std::string url = "http://" + device::authorityOf(addresses.front(), listeners_->port());
		url += device::pagePath;
		url += '#';
		url += secret;
		device::eraseText(secret);
		return url;
	}

	/// Forgets a device and closes its link.
	/// @param id The device.
	void forget(std::string_view id) {
		shared_->keys.forget(id);
		const auto found = shared_->devices.find(std::string(id));
		if(found != shared_->devices.end()) found->second->hangUp();
	}

	/// The codes and the devices.
	[[nodiscard]] device::DeviceKeys& keys() const noexcept { return shared_->keys; }
	/// The port listened on.
	[[nodiscard]] std::uint16_t port() const noexcept { return listeners_->port(); }

private:
	/// Listens on the addresses this machine has now, and answers to their names alone.
	/// @param error Receives why one couldn't be listened on.
	/// @return Those listened on, best first.
	std::vector<std::string> listen(std::string& error) {
		const auto& options = shared_->options;
		const auto wanted = options.loopbackOnly ? std::vector<std::string>{"127.0.0.1"}
		                                         : device::servedAddresses(device::localAddresses());
		auto open = listeners_->listenOn(wanted, options.port, error);
		std::vector<std::string> hosts;
		hosts.reserve(open.size());
		for(const std::string& address : open) hosts.push_back(device::authorityOf(address, listeners_->port()));
		shared_->setHosts(std::move(hosts));
		return open;
	}

	/// The acceptor thread: accepts connections and clears away those that ended, until stop().
	void acceptLoop() {
		while(!listeners_->closed()) {
			auto connection = listeners_->accept();
			clearEnded();
			if(connection) admit(std::move(connection));
		}
	}

	/// Starts a new connection, or closes it: from outside the local network, too often, or too many.
	/// @param connection The connection.
	void admit(std::unique_ptr<tcp::Connection> connection) {
		const std::string& peer = connection->peer();
		if(!(shared_->options.loopbackOnly ? device::isLoopbackAddress(peer) : device::isPrivateAddress(peer))) return;
		const std::string address = countedAddress(peer);
		const Admission admission = rate_.admit(address);
		if(admission == Admission::Refused)
			log(LogLevel::Warning, "Connections from " + peer + " are refused for a while: it opens too many");
		if(admission != Admission::Admitted || !shared_->connections.enter(address)) return;
		const std::scoped_lock lock(mutex_); // before the connection can settle, so that settled() finds it
		auto started = std::make_unique<device::DeviceConnection>(
		    shared_, std::move(connection),
		    [this](device::DeviceConnection& settling, bool accepted) { settled(settling, accepted); });
		device::DeviceConnection* const key = started.get();
		pending_.emplace(key, std::move(started));
	}

	/// A connection settled, on its reader thread. This outlives it: stop() waits for every connection in pending_,
	/// and one leaves it only after this ran.
	/// @param connection The connection.
	/// @param accepted Whether it is a device's link; else it is over.
	void settled(device::DeviceConnection& connection, bool accepted) {
		if(accepted) {
			shared_->executor.post([weak = weak_from_this(), &connection] {
				if(const auto state = weak.lock()) state->handOver(&connection);
			});
			return;
		}
		{
			const std::scoped_lock lock(mutex_);
			ended_.push_back(&connection);
		}
		listeners_->wake(); // the acceptor clears it away: this thread can't wait for itself
	}

	/// Destroys the connections that ended.
	void clearEnded() {
		std::vector<std::unique_ptr<device::DeviceConnection>> over;
		{
			const std::scoped_lock lock(mutex_);
			for(device::DeviceConnection* const connection : std::exchange(ended_, {}))
				over.push_back(take(connection));
		}
		over.clear();
	}

	/// Takes a connection out of pending_; the caller holds the lock.
	/// @param connection The connection.
	/// @return It, or nullptr.
	std::unique_ptr<device::DeviceConnection> take(device::DeviceConnection* connection) {
		const auto found = pending_.find(connection);
		if(found == pending_.end()) return nullptr;
		auto taken = std::move(found->second);
		pending_.erase(found);
		return taken;
	}

	/// Hands a device over, on the main thread. One that was connected already connected again: its old link closes
	/// first.
	/// @param connection Its connection.
	void handOver(device::DeviceConnection* connection) {
		std::unique_ptr<device::DeviceConnection> owned;
		{
			const std::scoped_lock lock(mutex_);
			owned = take(connection);
		}
		if(!owned) return;
		const DeviceInfo device = owned->device();
		if(!onConnected_ || !shared_->keys.knows(device.id)) return; // forgotten meanwhile
		const auto old = shared_->devices.find(device.id);
		if(old != shared_->devices.end()) old->second->replace(); // its owner may destroy it, and take it off the map
		owned->handOver();
		onConnected_(std::move(owned), device);
	}

	std::shared_ptr<device::DeviceShared> shared_; ///< What every connection shares.
	Connected onConnected_;                        ///< See DeviceServer.
	std::unique_ptr<tcp::Listeners> listeners_;    ///< The listening sockets.
	AddressRate rate_;                             ///< How often an address may connect.
	std::mutex mutex_;                             ///< Guards pending_ and ended_.
	/// The connections not settled, and those settled that nobody took yet.
	std::unordered_map<device::DeviceConnection*, std::unique_ptr<device::DeviceConnection>> pending_;
	std::vector<device::DeviceConnection*> ended_; ///< Those of pending_ that are over.
	std::thread acceptor_;                         ///< Runs acceptLoop().
};

DeviceServer::DeviceServer(Executor& executor, Connected onConnected, DeviceServerOptions options) {
	auto shared = std::make_shared<device::DeviceShared>(executor, std::move(options));
	std::string error;
	auto listeners = tcp::Listeners::open(error);
	if(!listeners) throw std::runtime_error("Can't listen for devices: " + error);
	state_ = std::make_shared<State>(std::move(shared), std::move(onConnected), std::move(listeners));
	state_->start();
}

DeviceServer::~DeviceServer() { state_->stop(); }

std::string DeviceServer::newCode() { return state_->newCode(); }

void DeviceServer::endCode() { state_->keys().endCode(); }

bool DeviceServer::codeLive() const { return state_->keys().codeLive(); }

void DeviceServer::forget(std::string_view id) { state_->forget(id); }

std::uint16_t DeviceServer::port() const noexcept { return state_->port(); }

} // namespace affresco::net
