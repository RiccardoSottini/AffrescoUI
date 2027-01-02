#pragma once

/// @file
/// The connection of an app served over the web (web/live.js) to its home, when the engine takes the page over: the one
/// the page has already, which the engine speaks through. Only in the browser build.

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>

#include <memory>
#include <string>
#include <string_view>

namespace host {

/// The page's own connection, as the engine's channel to its home. One at a time: a new one takes the place of the one
/// before, whose messages it no longer gets. Main thread only.
class PageChannel final : public affresco::Channel {
public:
	/// Whether this page has a connection to speak through (`Module.mirrorPage.channel`).
	/// @return true if so.
	[[nodiscard]] static bool offered();

	/// Asks the page for its connection. What is sent before it is there waits in the page.
	/// @param executor Delivers messages on the main thread; outlives this.
	explicit PageChannel(affresco::Executor& executor);
	/// Lets go of it.
	~PageChannel() override;
	PageChannel(const PageChannel&) = delete;            ///< The page tells this one.
	PageChannel& operator=(const PageChannel&) = delete; ///< The page tells this one.

	/// Sends a message.
	/// @param message The message.
	void send(std::string_view message) override;

	/// Hears from the page: a message, or that the connection closed.
	/// @param number Which channel is told; one that isn't there any more is ignored.
	/// @param message The message; nullptr for the close.
	static void told(int number, const char* message);

private:
	/// What a posted task needs of it.
	struct Here {
		PageChannel* channel = nullptr; ///< It; null once it has gone.
		bool closed = false;            ///< It was told of its close.
	};

	affresco::Executor& executor_; ///< See the constructor.
	std::shared_ptr<Here> here_;   ///< Held weakly by the tasks.
	int number_ = 0;               ///< Which one it is.
};

} // namespace host
