#pragma once

/// @file
/// One person's run of a served app: its screen, in a window nobody draws, and that window as a page. It knows nothing
/// of the network. Main thread only.

#include <affresco/Screen.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/html/View.hpp>
#include <affresco/render/Application.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

/// The app a server serves, and what its operator lets it use.
struct ServedApp {
	std::filesystem::path folder;     ///< Its folder, or its app.json or app.lisp.
	std::vector<std::string> network; ///< The origins its connections may reach ("https://api.example.com").
};

/// What the person sees the app on.
struct Display {
	int width = 1280;      ///< The page's width, in CSS pixels.
	int height = 800;      ///< Its height.
	float scale = 1.0f;    ///< Device pixels for each of them.
	bool dark = false;     ///< The person prefers dark colours.
	bool touch = false;    ///< They point with their fingers.
	bool contrast = false; ///< They asked for less transparency.

	/// Equal when every field is.
	bool operator==(const Display&) const = default;
};

/// A display within what a session lays out: a size of 200 to 4,096, a scale of 0.5 to 4.
/// @param display What a browser said.
/// @return It, bounded.
[[nodiscard]] Display bounded(Display display) noexcept;

/// A run of an app for one person. What a server never lends a visitor is off: the files, folders, programs, windows,
/// sound, channels and assistant of its own machine, and every decision on the app's versions.
class AppSession {
public:
	/// Opens the app.
	/// @param application Where its window is; outlives this.
	/// @param loop Runs what its threads hand back, on the main thread; outlives this.
	/// @param app The app.
	/// @param data Where the person's records and state are kept; empty: in memory, gone with the session.
	/// @param display What they see it on.
	/// @param language Their language ("fr-CA"); empty for the app's own default.
	/// @throws DocumentError If the app can't be loaded.
	AppSession(Application& application, Executor& loop, const ServedApp& app, const std::filesystem::path& data,
	           const Display& display, const std::string& language);
	/// Ends it: its timers, services and connections stop, and its window goes.
	~AppSession() = default;
	AppSession(const AppSession&) = delete;
	AppSession& operator=(const AppSession&) = delete;
	AppSession(AppSession&&) = delete;
	AppSession& operator=(AppSession&&) = delete;

	/// Shows it on another display.
	/// @param display The display.
	void show(const Display& display);
	/// The display it is laid out for.
	/// @return It.
	[[nodiscard]] const Display& display() const noexcept { return display_; }
	/// Gives the app what the person did in its page.
	/// @param input What.
	/// @return Whether it reached something.
	bool input(const html::Input& input);
	/// Says that something else than its page changed the app: it is worked out again.
	void touch() noexcept { touched_ = true; }

	/// Whether there is something to do: a task of the session ran, or one of its timers is due.
	/// @return true if so.
	[[nodiscard]] bool pending() const;
	/// How long until its next timer.
	/// @return Seconds, or std::nullopt if it has none.
	[[nodiscard]] std::optional<double> due() const { return window_->secondsToNextTimer(); }
	/// Runs what is due and lays the app out.
	/// @return Whether the page may show something else than before.
	bool settle();

	/// The app as a page.
	/// @return It.
	[[nodiscard]] html::View& view() noexcept { return *view_; }
	/// The app's screen.
	/// @return It.
	[[nodiscard]] Screen& screen() noexcept { return screen_; }
	/// The page's title.
	/// @return It.
	[[nodiscard]] const std::string& title() const noexcept { return window_->title(); }
	/// Whether the app declares records or connections it was given: a page of it is then one person's.
	/// @return true if so.
	[[nodiscard]] bool personal() const noexcept { return personal_; }
	/// What of the app keeps it on the server: a browser that runs an app has its document or program, its state and
	/// the session's records, and not only what it shows. Read once from the whole document, with what it includes. The
	/// records are the session's own in any case: no two people share one.
	/// @return "connections", "services", "channels" or "permissions.data"; empty if a browser may have it.
	[[nodiscard]] std::string_view keptBy() const noexcept { return keptBy_; }

	/// Called with a web address the person agreed to open, for their browser to open it.
	std::function<void(const std::string& address)> onOpen;

private:
	/// Runs the screen's tasks on the server's loop, and notes that there is something to lay out.
	class Tasks final : public Executor {
	public:
		/// Over the server's loop.
		/// @param loop The loop.
		explicit Tasks(Executor& loop) : loop_(loop) {}
		/// Runs a task on the main thread.
		/// @param task The task.
		void post(std::function<void()> task) override;
		/// Whether a task ran since the last call.
		/// @return true if so.
		[[nodiscard]] bool take() noexcept;
		/// Whether a task ran since the last take().
		/// @return true if so.
		[[nodiscard]] bool ran() const noexcept { return *ran_; }

	private:
		Executor& loop_; ///< The server's.
		std::shared_ptr<bool> ran_ =
		    std::make_shared<bool>(false); ///< Main thread only; tasks may outlive the session.
	};

	/// Has the application destroy its window.
	struct Closer {
		Application* application; ///< Whose window it is.
		/// Destroys it.
		/// @param window The window.
		void operator()(Window* window) const { application->destroyWindow(*window); }
	};

	Tasks tasks_;                            ///< Before the screen, whose threads post to it until they have stopped.
	std::unique_ptr<Window, Closer> window_; ///< Before the screen, which lets go of its panels first.
	Screen screen_;                          ///< The app.
	std::unique_ptr<html::View> view_;       ///< The window as a page.
	Display display_;                        ///< See display().
	bool personal_ = false;                  ///< See personal().
	std::string_view keptBy_{};              ///< See keptBy().
	bool touched_ = true;                    ///< Something was given to the window since the last settle().
	std::uint64_t frames_ = 0;               ///< The frames laid out when the page was last read.
};

} // namespace affresco::server
