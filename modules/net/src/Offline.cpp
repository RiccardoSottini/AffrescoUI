/// @file
/// The net module's transports on a phone, where it is built without libcurl (cmake/AffrescoUIPlatform.cmake): every
/// request and connection fails with "network", saying that the app is offline, after the same checks as elsewhere
/// (Client.cpp). Web pages open in the system's browser, through SDL. The devices' link isn't among them: it has its
/// own sockets (devices/DeviceSocketTcp.cpp).

#include "http/Curl.hpp"
#include "http/Delivery.hpp"
#include "http/Worker.hpp"
#include "websocket/WebSocketClient.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/net/SignIn.hpp"
#include "affresco/net/Url.hpp"

#include <SDL3/SDL_misc.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::net {

namespace curl {

bool start() noexcept { return true; } // there is nothing to start

} // namespace curl

namespace {

/// Why nothing connects.
/// @return It.
network::Failure offline() {
	return {"network", "This app has no network connections on a phone: it is offline.", 0, {}};
}

/// Opens a URL already checked in the system's browser.
/// @param url The URL.
/// @return Whether the system took it.
bool launchBrowser(const std::string& url) {
	if(SDL_OpenURL(url.c_str())) return true;
	log(LogLevel::Warning, "AffrescoUI: the system couldn't open a web page");
	return false;
}

/// A connection that never opens.
class OfflineSocket final : public network::WebSocket {
public:
	/// Holds the delivery its end was posted to.
	/// @param delivery The delivery.
	explicit OfflineSocket(std::shared_ptr<SocketDelivery> delivery) noexcept : delivery_(std::move(delivery)) {}
	/// Stops the end from being delivered, if it hasn't been.
	~OfflineSocket() override { delivery_->cancel(); }
	OfflineSocket(const OfflineSocket&) = delete;
	OfflineSocket& operator=(const OfflineSocket&) = delete;
	OfflineSocket(OfflineSocket&&) = delete;
	OfflineSocket& operator=(OfflineSocket&&) = delete;

	/// Refuses every message.
	/// @return false.
	bool send(std::string_view) override { return false; }

private:
	std::shared_ptr<SocketDelivery> delivery_; ///< See the constructor.
};

} // namespace

void Job::resetResponse() {}

Worker::Worker(Executor& executor, ClientOptions options) : executor_(executor), options_(std::move(options)) {}

Worker::~Worker() = default;

std::uint64_t Worker::submit(network::Request request, Url url, std::shared_ptr<RequestDelivery> delivery) {
	static_cast<void>(request);
	static_cast<void>(url);
	postFailure(executor_, delivery, offline()); // the executor delivers it, so no handler runs inside this call
	return ++nextId_;
}

void Worker::cancel(std::uint64_t id) { static_cast<void>(id); } // the delivery is cancelled by its owner

std::unique_ptr<network::WebSocket> openWebSocket(Executor& executor, const ClientOptions& options, Url url,
                                                  network::Headers headers, network::SocketHandlers handlers) {
	static_cast<void>(options);
	static_cast<void>(url);
	static_cast<void>(headers);
	return refusedWebSocket(executor, std::move(handlers), offline());
}

std::unique_ptr<network::WebSocket> refusedWebSocket(Executor& executor, network::SocketHandlers handlers,
                                                     network::Failure failure) {
	auto delivery = std::make_shared<SocketDelivery>(std::move(handlers));
	// NOLINTNEXTLINE(readability-redundant-lambda-parameter-list): `] mutable` without () is C++23
	executor.post([delivery, failure = std::move(failure)]() mutable {
		if(delivery->cancelled) return;
		const auto closed = std::move(delivery->handlers.closed);
		delivery->cancel();
		if(closed) closed(std::move(failure));
	});
	return std::make_unique<OfflineSocket>(std::move(delivery));
}

void openInBrowser(const std::string& url) {
	if(!isSignInPage(url)) {
		log(LogLevel::Warning, "AffrescoUI sign-in: won't open a URL that isn't https in the browser");
		return;
	}
	launchBrowser(url);
}

bool openWebAddress(const std::string& url) {
	const std::optional<Url> parsed = parseUrl(url);
	if(!parsed || (parsed->scheme != "http" && parsed->scheme != "https")) {
		log(LogLevel::Warning, "AffrescoUI: won't open a web address that isn't a well-formed http or https URL");
		return false;
	}
	return launchBrowser(url);
}

} // namespace affresco::net
