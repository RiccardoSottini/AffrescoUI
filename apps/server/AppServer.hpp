#pragma once

/// @file
/// server::AppServer: serves an app over the web. A request gets the app's page; its script joins the page to a session
/// here, which is what runs the app. Who may open it, how many may, and what may be kept by a browser is decided here.

#include "EngineFiles.hpp"
#include "LivePage.hpp"
#include "WebListener.hpp"

#include "AddressRate.hpp" // the net module's own

#include <affresco/format/App.hpp>
#include <affresco/net/RemotePeers.hpp>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

/// How many sessions an AppServer keeps, and for how long.
struct AppLimits {
	std::size_t sessions = 256;            ///< Sessions in all; past them, the one left longest ago ends.
	std::size_t sessionsEach = 16;         ///< Those of one address.
	std::size_t waiting = 32;              ///< Of them, those made for a page whose script hasn't come yet.
	double pagesPerSecond = 2.0;           ///< Pages made for one address, once the burst is used.
	double pageBurst = 20.0;               ///< Pages one address may have made at once.
	double signInsPerSecond = 0.5;         ///< Tokens one address may try, once the burst is used.
	double signInBurst = 10.0;             ///< Tokens it may try at once.
	std::size_t asked = 64;                ///< Requests waiting for the main thread; more are told to come later.
	std::chrono::seconds waitingTime{30};  ///< How long a page's script may take to come.
	std::chrono::seconds visitorTime{120}; ///< How long a visitor's session lasts without its page.
	std::chrono::seconds personTime{600};  ///< The same for someone who signed in, whose data is kept anyway.
	std::chrono::seconds idleTime{1800};   ///< How long a page is joined while nothing is done in it.
	std::chrono::seconds cacheTime{60};    ///< How long a page made for everybody is given out, if it can change.
	std::chrono::hours signInTime{12};     ///< How long a sign-in lasts.
};

/// What an AppServer serves, and to whom.
struct AppServerOptions {
	ServedApp app;              ///< The app.
	std::filesystem::path data; ///< Where the data of the people who signed in is.
	WebAddress address{};       ///< Where it listens.
	bool openToAll = false;     ///< Whether the operator opens it to all, whatever the app says.
	/// The folder of the browser build's site, for the engine to take the pages over; empty: they stay live from here.
	std::filesystem::path engine{};
	std::shared_ptr<net::TokenVerifier> people{}; ///< Says whose a token is; null: nobody can sign in.
	AppLimits limits{};                           ///< See AppLimits.
	PageLimits page{};                            ///< See PageLimits.
	WebLimits web{};                              ///< See WebLimits.
};

/// Serves one app. Its sessions run on the thread that calls turn(), the main one; requests are read on their own.
class AppServer {
public:
	using Clock = std::chrono::steady_clock; ///< The clock of its waits.

	/// Loads the app, to see that it can be, and listens.
	/// @param loop Runs tasks on the main thread; outlives this.
	/// @param application Where the sessions' windows are; outlives this.
	/// @param options What it serves.
	/// @throws std::exception If the app can't be loaded, or the address can't be listened on.
	AppServer(Executor& loop, Application& application, AppServerOptions options);
	/// Ends every session, and stops listening.
	~AppServer();
	AppServer(const AppServer&) = delete;
	AppServer& operator=(const AppServer&) = delete;
	AppServer(AppServer&&) = delete;
	AppServer& operator=(AppServer&&) = delete;

	/// Gives each session its turn, and ends those whose time is over.
	void turn();
	/// How long turn() may wait.
	/// @return The wait; 0 when there is more to do at once.
	[[nodiscard]] std::chrono::milliseconds wait() const;

	/// The address to open it at.
	/// @return It.
	[[nodiscard]] std::string url() const { return listener_->url(); }
	/// The port it listens on.
	/// @return It.
	[[nodiscard]] std::uint16_t port() const noexcept { return listener_->port(); }
	/// Whether the engine takes the app's pages over: false too when the app says it doesn't want that, or has
	/// something a browser must not be given (AppSession::keptBy()).
	/// @return true if so.
	[[nodiscard]] bool handsOver() const noexcept { return options_.page.engine; }
	/// How many sessions run.
	/// @return The count.
	[[nodiscard]] std::size_t sessions() const noexcept { return visits_.size(); }
	/// How many files are given out.
	/// @return The count.
	[[nodiscard]] std::size_t files() const { return shelf_.size(); }

private:
	/// Who a request comes from.
	struct Who {
		std::string visitor{}; ///< What their cookie says; empty without one.
		std::string person{};  ///< Their name, if they signed in.
	};
	/// A session, and whose it is.
	struct Visit {
		std::unique_ptr<LivePage> page;   ///< It.
		std::string visitor{};            ///< Whose cookie it goes with; empty until a page joined it.
		std::string person{};             ///< Who signed in to it; empty for a visitor.
		std::string address{};            ///< The address it was made for.
		std::optional<ShownPage> shown{}; ///< What the last first answer of it showed.
	};
	using Visits = std::map<std::string, Visit, std::less<>>;             ///< By their names.
	using Pictures = std::vector<std::shared_ptr<const FileShelf::Held>>; ///< Pictures on the shelf.
	/// A page made for everybody.
	struct Made {
		std::string name;     ///< What the page's script calls it.
		HttpAnswer answer;    ///< It.
		WebFile file;         ///< Its document.
		ShownPage shown;      ///< What it shows.
		Pictures pictures;    ///< Its pictures, which stay on the shelf with it.
		Clock::time_point at; ///< When it was made.
	};
	/// Questions of the threads that read requests to the main one.
	struct Questions {
		std::mutex mutex;              ///< Guards what follows, and the answers.
		std::condition_variable ready; ///< Announces an answer, or the end.
		std::size_t waiting = 0;       ///< Those not answered yet.
		bool closed = false;           ///< Nobody answers any more.
	};
	/// Someone who signed in.
	struct SignedIn {
		std::string person;      ///< Their name.
		Clock::time_point until; ///< When it ends.
	};

	/// Has the engine take the pages over, if the app can be given to a browser.
	/// @param keptBy AppSession::keptBy().
	/// @throws std::runtime_error If the build isn't there, or the app must run in the browser and can't.
	void prepareEngine(std::string_view keptBy);
	/// A file of the page's own: a script, or one of the engine's.
	/// @param path The address asked for.
	/// @return It, or nullptr.
	[[nodiscard]] const WebFile* fileAt(std::string_view path) const;
	/// Answers a request. On its own thread.
	/// @param request The request.
	/// @param body Its body.
	/// @param client Whom it comes from.
	/// @return The answer.
	HttpAnswer answer(const HttpRequest& request, const std::string& body, const WebClient& client);
	/// Lets a page's script join, or not. On its own thread.
	/// @param request The request.
	/// @param client Whom it comes from.
	/// @return Whether.
	WebAdmission admit(const HttpRequest& request, const WebClient& client);
	/// Who a request comes from. On any thread.
	/// @param request The request.
	/// @param client Whom it comes from.
	/// @return They.
	[[nodiscard]] Who whoIs(const HttpRequest& request, const WebClient& client);
	/// Signs somebody in or out. On its own thread.
	/// @param request The request, a POST.
	/// @param body Its body.
	/// @param client Whom it comes from.
	/// @return The answer.
	HttpAnswer sign(const HttpRequest& request, const std::string& body, const WebClient& client);
	/// The page to sign in with. On any thread.
	/// @param request What asked for it.
	/// @param wrong Whether a token was just refused.
	/// @return It.
	[[nodiscard]] HttpAnswer signInPage(const HttpRequest& request, bool wrong) const;
	/// Has the main thread answer something, and waits for it.
	/// @param question What answers.
	/// @return The answer; 503 when it doesn't come.
	HttpAnswer ask(std::function<HttpAnswer()> question);

	/// The app's page for somebody. On the main thread, as all that follows.
	/// @param request The request.
	/// @param who Whom it comes from.
	/// @param client The same.
	/// @return It.
	HttpAnswer page(const HttpRequest& request, const Who& who, const WebClient& client);
	/// The page made for everybody, in a language and for a kind of display.
	/// @param language The language.
	/// @param phone Whether it is for a phone.
	/// @return It.
	const Made& pageForAll(const std::string& language, bool phone);
	/// Writes the first answer of a session.
	/// @param page The session.
	/// @param shown What it shows.
	/// @param name What the page's script calls it.
	/// @param language Its language.
	/// @return It.
	WrittenPage write(LivePage& page, const ShownPage& shown, const std::string& name,
	                  const std::string& language) const;
	/// Opens the app.
	/// @param person Who for; empty for a visitor.
	/// @param display What they see it on.
	/// @param language Their language.
	/// @return It, as a page.
	[[nodiscard]] std::unique_ptr<LivePage> open(const std::string& person, const Display& display,
	                                             const std::string& language);
	/// Makes a session, if there is room for one.
	/// @param who Whose.
	/// @param client Whose address.
	/// @param display What they see it on.
	/// @param language Their language.
	/// @return It, or the end of visits_.
	Visits::iterator visit(const Who& who, const WebClient& client, const Display& display,
	                       const std::string& language);
	/// Ends a session nobody looks at, for another: the one left longest ago.
	/// @param waiting Whether only one whose page's script never came will do.
	/// @return Whether there was one.
	bool makeRoom(bool waiting);
	/// Takes a page's script in: it says first which session it wants.
	/// @param socket The connection.
	/// @param who Whose it is.
	/// @param client The same.
	void arrive(std::unique_ptr<Channel> socket, const Who& who, const WebClient& client);
	/// The session a page may have: the one it names, if it is its own, else the one its person already has. Only its
	/// own browser gets a session back, and only the one who signed in gets theirs.
	/// @param session The name the page gives.
	/// @param who Whose page it is.
	/// @return It, or the end.
	[[nodiscard]] Visits::iterator visitOf(const std::string& session, const Who& who);
	/// Joins a page to its session, or to a new one.
	/// @param socket The connection.
	/// @param hello What it said first.
	/// @param who Whose it is.
	/// @param client The same.
	void join(std::unique_ptr<Channel> socket, const PageHello& hello, const Who& who, const WebClient& client);
	/// Whether nobody needs to sign in.
	[[nodiscard]] bool openToAll() const noexcept { return options_.openToAll || web_.openToAll; }
	/// Ends the sessions and the sign-ins whose time is over.
	/// @param now The time.
	void sweep(Clock::time_point now);

	/// A page's script that hasn't said anything yet.
	struct Arriving {
		std::unique_ptr<Channel> socket; ///< The connection.
		Who who;                         ///< Whose it is.
		WebClient client;                ///< The same.
		Clock::time_point since;         ///< When it came.
		std::shared_ptr<bool> alive;     ///< Guards its callbacks.
	};

	Executor& loop_;                                          ///< See the constructor.
	Application& application_;                                ///< See the constructor.
	AppServerOptions options_;                                ///< See the constructor.
	format::AppWeb web_;                                      ///< What the app's manifest says.
	std::string title_;                                       ///< The app's name.
	std::vector<std::string> languages_;                      ///< The languages it is in, its default first.
	bool personal_ = false;                                   ///< See AppSession::personal().
	std::string scripts_;                                     ///< The address of the scripts, ending with "/".
	std::map<std::string, WebFile, std::less<>> scriptFiles_; ///< They, by address.
	EngineFiles engine_;                                      ///< The engine's; empty without one.
	FileShelf shelf_;                                         ///< Fonts and pictures.
	std::unique_ptr<PageFonts> fonts_;                        ///< The app's fonts.
	Farewells farewells_;                                     ///< Connections that end.
	std::map<std::string, Made, std::less<>> made_;           ///< Pages for everybody, by language and form.
	Visits visits_;                                           ///< The sessions.
	std::map<Channel*, Arriving> arriving_;                   ///< Scripts that haven't said anything yet.
	net::AddressRate pageRate_;                               ///< Pages made, by address.
	net::AddressRate signInRate_;                             ///< Tokens tried, by address.
	std::mutex signedInMutex_;                                ///< Guards signedIn_.
	std::map<std::string, SignedIn, std::less<>> signedIn_;   ///< By the hash of what their cookie says.
	std::shared_ptr<Questions> questions_ = std::make_shared<Questions>(); ///< See ask().
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Guards what still comes to the main thread.
	Clock::time_point swept_ = Clock::now();                     ///< When sweep() last ran.
	bool more_ = false;                                          ///< A session has more to do at once.
	std::unique_ptr<WebListener> listener_;                      ///< Last: its threads use everything above.
};

} // namespace affresco::server
