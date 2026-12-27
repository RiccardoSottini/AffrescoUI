#pragma once

/// @file
/// The session's side of the engine that takes a page over in the browser: it becomes the app's home, and the browser
/// one of its devices, over the connection the page has already. Main thread only.

#include <affresco/DeviceSync.hpp>
#include <affresco/Screen.hpp>

#include <functional>
#include <string>

namespace affresco::server {

/// The home of one page's engine. A visitor's device only uses the app: it changes nothing of it, and asks nobody.
class PageEngine {
public:
	/// Sends a text to the page.
	using Tell = std::function<void(std::string text)>;

	/// The first letter of what passes between the page and its session for the engine: "e+" begins a connection, "e-"
	/// ends it, and "e:" carries a message.
	static constexpr char letter = 'e';
	/// The page's word for: hand over now.
	static constexpr char handOverLetter = 's';

	/// Shares the session's app.
	/// @param screen The app, with its window; outlives this.
	/// @param tell Sends to the page; called until this has gone.
	PageEngine(Screen& screen, Tell tell);
	/// Ends the connection.
	~PageEngine();
	PageEngine(const PageEngine&) = delete;
	PageEngine& operator=(const PageEngine&) = delete;
	PageEngine(PageEngine&&) = delete;
	PageEngine& operator=(PageEngine&&) = delete;

	/// Hears from the page.
	/// @param text What it sent: "e+", "e-", or "e:" and a message of the engine's.
	/// @return Whether it is one of these.
	bool hear(const std::string& text);
	/// The page's connection broke, or another page took its place.
	void close();
	/// Hands the engine what the person is in the middle of: it shows the app from now on.
	/// @return Whether it was sent: false while the engine hasn't opened the app.
	bool handOver();

private:
	class Pipe;

	Tell tell_;            ///< See the constructor.
	Pipe* pipe_ = nullptr; ///< The home's end of the connection, which the home owns; null without one.
	DeviceHome home_;      ///< After what its channel tells as it goes.
};

} // namespace affresco::server
