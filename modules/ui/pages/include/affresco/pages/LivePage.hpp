#pragma once

/// @file
/// A session and the page that shows it: what the person did comes in, in order, and what changed goes out. It goes
/// on when the connection breaks, and a connection made again takes up where the last one ended. Main thread only.

#include "affresco/pages/AppSession.hpp"
#include "affresco/pages/FirstPage.hpp"
#include "affresco/pages/PageEngine.hpp"
#include "affresco/pages/PageFonts.hpp"
#include "affresco/pages/PageMessage.hpp"
#include "affresco/pages/WebFiles.hpp"

#include <affresco/core/Channel.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::pages {

/// What a LivePage takes and sends.
struct PageLimits {
	double inputsPerSecond = 120.0;   ///< What the person may do in a second, once the burst is used.
	double inputBurst = 600.0;        ///< What they may do at once: what waited for a connection.
	std::size_t inputsWaiting = 2000; ///< Inputs waiting for their turn; more end the connection.
	std::size_t inputBytesWaiting = std::size_t{2} << 20; ///< Bytes of text in them.
	std::size_t messagesAhead = 4;                ///< Messages the page hasn't applied; more changes wait for it.
	std::size_t bytesKept = std::size_t{4} << 20; ///< Bytes of those kept, to send again after a break.
	std::chrono::milliseconds pace{33};           ///< Between messages that answer nothing the person did.
	bool engine = false;                          ///< Whether the engine may take the page over (PageEngine).
};

/// Connections that have been told goodbye. One can't be destroyed in the middle of its own message, nor before what it
/// was told last has left: it stays here a moment.
class Farewells {
public:
	using Clock = std::chrono::steady_clock; ///< What the moment is counted by.

	/// Lets a connection go.
	/// @param channel It; nullptr is ignored.
	void add(std::unique_ptr<Channel> channel);
	/// Ends those whose moment is over. Not from a message or the close of one of them.
	/// @param now The time.
	void sweep(Clock::time_point now);
	/// How many are here.
	/// @return The count.
	[[nodiscard]] std::size_t size() const noexcept { return leaving_.size(); }

private:
	/// One, and since when.
	struct Leaving {
		std::unique_ptr<Channel> channel; ///< It.
		Clock::time_point since;          ///< When it was let go.
	};
	std::vector<Leaving> leaving_; ///< In order.
};

/// The page a browser was given before it was joined to its session.
struct ShownPage {
	html::Page light;              ///< In light colours.
	std::vector<html::Patch> dark; ///< What makes it dark (darkStyles()).

	/// The page as a browser shows it.
	/// @param isDark Whether its person prefers dark colours.
	/// @return It.
	[[nodiscard]] html::Page in(bool isDark) const;
};

/// One session's page.
class LivePage {
public:
	using Clock = std::chrono::steady_clock; ///< The clock of its rates and its waits.

	/// Reads a session as a page.
	/// @param session The session.
	/// @param fonts The app's font files; outlive this.
	/// @param shelf Where its pictures go; outlives this.
	/// @param farewells Where its connections go when they end; outlives this.
	/// @param limits What it takes.
	LivePage(std::unique_ptr<AppSession> session, PageFonts& fonts, FileShelf& shelf, Farewells& farewells,
	         const PageLimits& limits = {});
	/// Ends the session, and closes its connection.
	~LivePage();
	LivePage(const LivePage&) = delete;
	LivePage& operator=(const LivePage&) = delete;
	LivePage(LivePage&&) = delete;
	LivePage& operator=(LivePage&&) = delete;

	/// Reads the page in light and in dark colours, for a first answer. The session ends in dark ones, until a page is
	/// joined.
	/// @return It.
	[[nodiscard]] ShownPage show();
	/// What a first page of it holds: its title, fonts and pictures.
	/// @return It.
	[[nodiscard]] FirstPage about();

	/// Its pictures, on the shelf for as long as they are held.
	/// @return They.
	[[nodiscard]] std::vector<std::shared_ptr<const FileShelf::Held>> pictures() const;
	/// The page as it is now, without changing what it is laid out for: the one a joined browser shows.
	/// @return It.
	[[nodiscard]] ShownPage showing() { return {.light = session_->view().page(), .dark = {}}; }

	/// Joins a browser's page to it, in place of the one before: one that comes back after a break (PageHello::got), or
	/// a new one, whose counts start again.
	/// @param channel The connection, after its hello.
	/// @param hello What it said.
	/// @param name The session's name, for it to come back with.
	/// @param shown What it shows; std::nullopt when that isn't known: it gets everything.
	void join(std::unique_ptr<Channel> channel, const PageHello& hello, const std::string& name,
	          const std::optional<ShownPage>& shown);
	/// Ends the connection, after telling the page why.
	/// @param why "moved" (the session is open in another page), "ended" or "busy".
	void leave(std::string_view why);
	/// Whether a page is joined.
	/// @return true if so.
	[[nodiscard]] bool joined() const noexcept { return channel_ != nullptr; }
	/// When a page was last there, or the person last did something in it.
	/// @return The time.
	[[nodiscard]] Clock::time_point lastSeen() const noexcept { return lastSeen_; }

	/// Handles the next thing the person did, if there is one, runs what is due, and sends what changed.
	/// @param now The time.
	/// @return Whether there is more to do at once.
	bool turn(Clock::time_point now);
	/// How long it may wait for its next turn.
	/// @param now The time.
	/// @return The wait; std::nullopt until something comes.
	[[nodiscard]] std::optional<std::chrono::milliseconds> wait(Clock::time_point now) const;

	/// The session.
	/// @return It.
	[[nodiscard]] AppSession& session() noexcept { return *session_; }

private:
	/// Something the person did, waiting for its turn.
	struct Waiting {
		std::uint64_t number = 0; ///< Its number in the page; 0 for what the engine says.
		html::Input input{};      ///< What.
		std::string engine{};     ///< What the engine says, or that it is ready (PageMessage::Kind::Switch).

		/// How many bytes of text it holds.
		/// @return The count.
		[[nodiscard]] std::size_t bytes() const noexcept { return input.text.size() + engine.size(); }
	};
	/// A message the page hasn't said it applied.
	struct Sent {
		std::uint64_t number = 0; ///< Its number.
		std::string text;         ///< It.
	};

	/// Handles a message of the page.
	/// @param text The message.
	void receive(const std::string& text);
	/// Queues an input, or ends the connection when there are too many.
	/// @param message It.
	void take(PageMessage message);
	/// Queues what waits for its turn, or ends the connection when there is too much.
	/// @param next It.
	void queue(Waiting next);
	/// Hands the page over to its engine, or says that it can't be now.
	void handOver();
	/// Whether what changed is the page's to show, and not its engine's.
	/// @return true if so.
	[[nodiscard]] bool showsHere() const noexcept { return changed_ && !taken_; }
	/// Handles the first input waiting.
	/// @param now The time.
	/// @return Whether one was there, and its time had come.
	bool handleNext(Clock::time_point now);
	/// Whether an input made on the page shown before the session's own means the same thing in the session's.
	/// @param input The input.
	/// @return true if so.
	[[nodiscard]] bool stillMeans(const html::Input& input) const;
	/// Whether changes can go now.
	/// @param now The time.
	/// @return true if so.
	[[nodiscard]] bool maySend(Clock::time_point now) const;
	/// Sends what changed, and how far the inputs are.
	/// @param now The time.
	void sendChanges(Clock::time_point now);
	/// Sends the whole page.
	void sendAll();
	/// Goes on with a page that comes back: what it missed is sent again, or everything.
	/// @param got The last message it applied.
	void goOn(std::uint64_t got);
	/// Writes a message, keeps it and sends it.
	/// @param members Its members but its number and `done`, as JSON without the braces; empty for none.
	void send(std::string members);
	/// The members that tell of the fonts and pictures the page wasn't told of yet.
	/// @return They, each ending with a comma.
	std::string news();
	/// Puts the page's pictures on the shelf, and lets go of those it no longer shows.
	void holdPictures();

	std::unique_ptr<AppSession> session_;                        ///< See session().
	PageFonts& fonts_;                                           ///< See the constructor.
	FileShelf& shelf_;                                           ///< See the constructor.
	Farewells& farewells_;                                       ///< See the constructor.
	PageLimits limits_;                                          ///< See the constructor.
	std::unique_ptr<Channel> channel_;                           ///< The connection; null without one.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< The connection's: guards its callbacks.
	std::deque<Waiting> waiting_;                                ///< In order.
	std::size_t waitingBytes_ = 0;                               ///< Bytes of text in them.
	std::uint64_t received_ = 0;                                 ///< The last input queued.
	std::uint64_t done_ = 0;                                     ///< The last input handled.
	std::uint64_t doneTold_ = 0;                                 ///< The last the page knows of.
	std::uint64_t early_ = 0;                                    ///< See PageHello::early.
	html::Page before_;                                          ///< What the page showed as it did those.
	std::deque<Sent> sent_;                                      ///< In order.
	std::size_t sentBytes_ = 0;                                  ///< Their size.
	std::uint64_t number_ = 0;                                   ///< The last message's number.
	std::uint64_t got_ = 0;                                      ///< The last the page applied.
	std::string name_;                                           ///< The session's name, to be told.
	bool changed_ = false;                                       ///< The page may show something else.
	bool answers_ = false;                                       ///< ... because of what the person did.
	Clock::time_point lastSent_{};                               ///< When the last message went.
	Clock::time_point lastSeen_ = Clock::now();                  ///< See lastSeen().
	double tokens_ = 0.0;                                        ///< Inputs that may still be handled now.
	Clock::time_point tokensAt_ = Clock::now();                  ///< When they were last counted.
	std::set<std::string, std::less<>> fontsTold_;               ///< Fonts the page knows of.
	std::map<std::uint64_t, std::shared_ptr<const FileShelf::Held>> pictures_; ///< The page's, by Bitmap::id().
	std::set<std::uint64_t> picturesTold_;                                     ///< Those the page knows of.
	std::string open_;                                                         ///< An address to open, to be told.
	std::unique_ptr<PageEngine> engine_;                                       ///< The page's engine, once it came.
	bool taken_ = false;                                                       ///< The engine shows the app.
};

} // namespace affresco::pages
