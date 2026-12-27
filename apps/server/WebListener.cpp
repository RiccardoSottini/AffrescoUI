/// @file
/// The web server a served app is behind: listening, and the connections it has.

#include "WebListener.hpp"

#include "WebConnection.hpp"

#include <affresco/net/Url.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace affresco::server {

namespace {

/// Checks the address people open a server at.
/// @param url The address.
/// @return Its host, with its port if it isn't the scheme's own.
/// @throws std::runtime_error If it isn't "https://host" (or "http://" on the loopback), with nothing after.
std::string hostOf(const std::string& url) {
	const auto parsed = net::parseUrl(url);
	const std::size_t start = url.find("://");
	if(!parsed || start == std::string::npos ||
	   !(parsed->scheme == "https" || (parsed->scheme == "http" && net::isLoopback(parsed->host))) ||
	   url.find_first_of("/?#@", start + 3) != std::string::npos)
		throw std::runtime_error("'" + url + "' isn't the address of a site, as https://app.example.com");
	std::string host = url.substr(start + 3);
	std::ranges::transform(host, host.begin(),
	                       [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	return host;
}

} // namespace

/// The listening socket, and the connections that aren't WebSockets handed over.
class WebListener::State : public std::enable_shared_from_this<State> {
public:
	/// Takes its parts (start() starts it).
	/// @param shared What the connections share.
	/// @param listener The listening socket.
	State(std::shared_ptr<WebShared> shared, std::unique_ptr<net::tcp::Listener> listener)
	    : shared_(std::move(shared)), listener_(std::move(listener)) {}
	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State(State&&) = delete;
	State& operator=(State&&) = delete;
	/// Stops (stop() must have run).
	~State() = default;

	/// Starts accepting.
	void start() {
		acceptor_ = std::thread([this] { acceptLoop(); });
	}

	/// Stops accepting, and ends the connections.
	void stop() {
		listener_->close();
		if(acceptor_.joinable()) acceptor_.join();
		std::unordered_map<WebConnection*, std::unique_ptr<WebConnection>> open;
		{
			const std::scoped_lock lock(mutex_);
			open.swap(connections_);
		}
	}

	/// What the connections share.
	/// @return It.
	[[nodiscard]] WebShared& shared() const noexcept { return *shared_; }
	/// The port listened on.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept { return listener_->port(); }

private:
	/// Accepts connections until stop().
	void acceptLoop() {
		while(auto connection = listener_->accept()) {
			if(!shared_->enter(net::countedAddress(connection->peer()))) {
				connection->close(); // full: an answer to each would cost more than it says
				continue;
			}
			const std::scoped_lock lock(mutex_); // before the reader can say what it is, so it is found
			auto made = std::make_unique<WebConnection>(shared_, std::move(connection),
			                                            [weak = weak_from_this()](WebConnection& settled, bool socket) {
				                                            const auto state = weak.lock();
				                                            if(!state) return;
				                                            // The reader can't destroy itself: the main thread does,
				                                            // and waits for it
				                                            state->shared_->executor.post([weak, &settled, socket] {
					                                            if(const auto alive = weak.lock())
						                                            alive->settle(&settled, socket);
				                                            });
			                                            });
			WebConnection* const key = made.get();
			connections_.emplace(key, std::move(made));
		}
	}

	/// Takes a connection out: hands a WebSocket over, destroys any other. Main thread.
	/// @param connection The connection.
	/// @param socket Whether it is a WebSocket.
	void settle(WebConnection* connection, bool socket) {
		std::unique_ptr<WebConnection> owned;
		{
			const std::scoped_lock lock(mutex_);
			const auto found = connections_.find(connection);
			if(found == connections_.end()) return;
			owned = std::move(found->second);
			connections_.erase(found);
		}
		if(!socket) return;
		std::string path = owned->path(), pass = owned->pass();
		WebClient client = owned->client();
		shared_->handlers.opened(std::move(owned), std::move(path), std::move(pass), std::move(client));
	}

	std::shared_ptr<WebShared> shared_;                                              ///< See shared().
	std::unique_ptr<net::tcp::Listener> listener_;                                   ///< The listening socket.
	std::mutex mutex_;                                                               ///< Guards connections_.
	std::unordered_map<WebConnection*, std::unique_ptr<WebConnection>> connections_; ///< Those open here.
	std::thread acceptor_;                                                           ///< Runs acceptLoop().
};

WebListener::WebListener(Executor& executor, WebAddress address, WebHandlers handlers, WebLimits limits) {
	auto split = net::tcp::splitAddress(address.listen);
	if(!split) throw std::runtime_error("'" + address.listen + "' isn't a host:port address");
	auto& [host, port] = *split;
	if(host == "localhost") host = "127.0.0.1";
	if(!address.allowRemote && !net::isLoopback(host))
		throw std::runtime_error("The web server listens on the loopback unless --allow-remote is given (put a proxy "
		                         "that ends TLS in front instead)");
	const std::string named = address.url.empty() ? std::string() : hostOf(address.url);
	std::string error;
	auto listener = net::tcp::Listener::open(host, port, error);
	if(!listener) throw std::runtime_error("Can't listen on '" + address.listen + "': " + error);
	auto shared = std::make_shared<WebShared>(executor, std::move(handlers), limits);
	if(named.empty())
		for(const std::string_view own : {"127.0.0.1", "localhost", "[::1]"})
			shared->hosts.push_back(std::string(own) + ":" + std::to_string(listener->port()));
	else shared->hosts.push_back(named);
	shared->publicUrl = std::move(address.url);
	state_ = std::make_shared<State>(std::move(shared), std::move(listener));
	state_->start();
}

WebListener::~WebListener() { state_->stop(); }

std::uint16_t WebListener::port() const noexcept { return state_->port(); }

std::size_t WebListener::connections() const {
	const std::scoped_lock lock(state_->shared().mutex);
	return state_->shared().total;
}

std::string WebListener::url() const {
	const std::string& given = state_->shared().publicUrl;
	return given.empty() ? "http://127.0.0.1:" + std::to_string(port()) : given;
}

} // namespace affresco::server
