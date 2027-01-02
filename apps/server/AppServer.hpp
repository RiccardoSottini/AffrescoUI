#pragma once

/// @file
/// server::AppServer: an app over the web: its pages (modules/ui/pages) joined to the listener (modules/server/http).

#include <affresco/http/Server.hpp>
#include <affresco/pages/AppPages.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace affresco::server {

/// Where an AppServer listens, and what people call it.
struct WebAddress {
	std::string listen = "127.0.0.1:7420"; ///< "host:port"; port 0 for any free one.
	bool allowRemote = false;              ///< Whether it may listen on another address than the loopback.
	/// The address people open it at ("https://app.example.com"), through a proxy that ends TLS and is the only one
	/// that can reach it: then a request's address is the one the proxy saw (X-Forwarded-For). Empty: this computer's
	/// own addresses, over http.
	std::string url{};
};

/// What an AppServer's listener takes: pages are few, and what one has waiting may be a whole app's.
/// @return The limits.
[[nodiscard]] http::Limits pageLimits();

/// What an AppServer serves, and to whom.
struct AppServerOptions {
	pages::ServedApp app;       ///< The app.
	std::filesystem::path data; ///< Where the data of the people who signed in is.
	WebAddress address{};       ///< Where it listens.
	bool openToAll = false;     ///< Whether the operator opens it to all, whatever the app says.
	/// The folder of the browser build's site, for the engine to take the pages over; empty: they stay live from here.
	std::filesystem::path engine{};
	std::shared_ptr<net::TokenVerifier> people{}; ///< Says whose a token is; null: nobody can sign in.
	pages::AppLimits limits{};                    ///< See AppLimits.
	pages::PageLimits page{};                     ///< See PageLimits.
	http::Limits web = pageLimits();              ///< See pageLimits().
};

/// Serves one app. Its sessions run on the thread that calls turn(), the main one.
class AppServer {
public:
	/// Loads the app, to see that it can be, and listens.
	/// @param loop Runs tasks on the main thread; outlives this.
	/// @param application Where the sessions' windows are; outlives this.
	/// @param options What it serves.
	/// @throws std::exception If the app can't be loaded, or the address can't be listened on.
	AppServer(Executor& loop, Application& application, const AppServerOptions& options);
	/// Ends every session, and stops listening.
	~AppServer();
	AppServer(const AppServer&) = delete;
	AppServer& operator=(const AppServer&) = delete;
	AppServer(AppServer&&) = delete;
	AppServer& operator=(AppServer&&) = delete;

	/// Stops politely, before it is destroyed: no request waits any more for the main thread, which is this one, those
	/// under way are answered, and each page's socket is closed as "going away", so that the page connects again.
	/// @param most The longest wait.
	/// @return Whether everything had ended by then.
	bool drain(std::chrono::milliseconds most);

	/// Gives each session its turn, and ends those whose time is over.
	void turn() { pages_.turn(); }
	/// How long turn() may wait.
	/// @return The wait; 0 when there is more to do at once.
	[[nodiscard]] std::chrono::milliseconds wait() const { return pages_.wait(); }
	/// The address to open it at.
	/// @return It.
	[[nodiscard]] std::string url() const { return listener_->url(); }
	/// The port it listens on.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept { return listener_->port(); }
	/// Whether the engine takes the app's pages over (AppPages::handsOver()).
	/// @return true if so.
	[[nodiscard]] bool handsOver() const noexcept { return pages_.handsOver(); }
	/// How many sessions run.
	/// @return The count.
	[[nodiscard]] std::size_t sessions() const noexcept { return pages_.sessions(); }
	/// How many files are given out.
	/// @return The count.
	[[nodiscard]] std::size_t files() const { return pages_.files(); }

private:
	Executor& loop_;                                             ///< See the constructor.
	pages::AppPages pages_;                                      ///< The app.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards what still comes to the main thread.
	std::unique_ptr<http::Server> listener_;                     ///< Last: its threads use everything above.
};

} // namespace affresco::server
