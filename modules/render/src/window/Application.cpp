/// @file
/// Application: the windowing system, the windows and the event loop. The windowing system is a
/// platform::Platform (GLFW, or SDL 3) and drawing a detail::Renderer (OpenGL): nothing here calls either directly.

#include "affresco/render/Application.hpp"
#include "affresco/core/Log.hpp"
#include "affresco/core/Portable.hpp"

#include "paint/Renderer.hpp"
#include "gl/OpenGlRenderer.hpp"
#include "platform/Platform.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

namespace {

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the one-Application rule needs a global
bool instanceAlive = false; ///< Only one Application may exist.

/// The windows an Application owns.
using Windows = std::vector<std::unique_ptr<Window>>;

/// Hides the windows asked to close.
/// @param windows The windows.
void hideClosed(const Windows& windows) {
	for(const auto& window : windows)
		if(window->shouldClose()) window->setVisible(false);
}

/// Hides the windows asked to close, and renders every other (if something changed in it). A window's timers run as
/// it renders, so one may close itself or another here: the loop asks anyWindowOpen() afterwards.
/// @param windows The windows.
void renderOpenWindows(const Windows& windows) {
	hideClosed(windows);
	for(const auto& window : windows)
		if(!window->shouldClose()) window->render(); // no-op unless something changed
}

/// Whether any window is open.
/// @param windows The windows.
/// @return Whether one is.
bool anyWindowOpen(const Windows& windows) {
	return std::ranges::any_of(windows, [](const auto& window) { return !window->shouldClose(); });
}

#ifndef __EMSCRIPTEN__ // the browser runs the loop, and takes no screenshots
/// How long until the first timer of any open window is due. A closed window's timers wait until it opens again
/// (renderOpenWindows() runs none of them), so counting them would wake the loop for nothing, over and over.
/// @param windows The windows.
/// @return Seconds, or nothing if no open window has a timer.
std::optional<double> secondsToNextTimer(const Windows& windows) {
	std::optional<double> wait;
	for(const auto& window : windows) {
		if(window->shouldClose()) continue;
		if(const auto next = window->secondsToNextTimer()) wait = wait ? std::min(*wait, *next) : *next;
	}
	return wait;
}

/// How long the loop may sleep: until the first timer of an open window is due (secondsToNextTimer()), and no
/// longer than what is left before a screenshot.
/// @param windows The windows.
/// @param capped Whether a screenshot is due.
/// @param secondsLeft The seconds before it (none if below zero).
/// @return Seconds, or nothing: until there is input.
std::optional<double> loopTimeout(const Windows& windows, bool capped, double secondsLeft) {
	const std::optional<double> timer = secondsToNextTimer(windows);
	if(!capped) return timer;
	return std::min(timer.value_or(1e9), std::max(0.0, secondsLeft));
}

/// Saves a frame of each window: the first to @p path, the others to "<path>.1", "<path>.2" and so on.
/// @param windows The windows.
/// @param path The first file.
/// @return Whether every frame was saved.
bool saveScreenshots(const Windows& windows, const std::string& path) {
	bool saved = true;
	for(std::size_t i = 0; i < windows.size(); ++i) {
		const std::string file = i == 0 ? path : path + "." + std::to_string(i);
		const bool ok = windows[i]->saveScreenshot(file);
		log(LogLevel::Info, "AffrescoUI: screenshot " + std::string(ok ? "saved: " : "FAILED: ") + file);
		saved = saved && ok;
	}
	return saved;
}

#endif

} // namespace

bool hiddenWindowsRequested(const char* value) noexcept {
	return value != nullptr && *value != '\0' && std::string_view(value) != "0";
}

MorphMode morphRequested(const char* value) noexcept {
	if(value == nullptr) return MorphMode::Auto;
	const std::string_view text(value);
	if(text == "0") return MorphMode::Off;
	if(text == "1") return MorphMode::On;
	return MorphMode::Auto;
}

Application::Application() : Application(ApplicationOptions{}) {}

Application::Application(ApplicationOptions options) {
	if(instanceAlive) throw std::logic_error("AffrescoUI: only one affresco::Application can exist at a time");
	// The one place the environment reaches: every program (launcher, tool, runners, server, C API) honours it
	hidden_ =
	    options.hiddenWindows || hiddenWindowsRequested(environmentVariable("AFFRESCOUI_HIDDEN").value_or("").c_str());
	const MorphMode environment = morphRequested(environmentVariable("AFFRESCOUI_MORPH").value_or("").c_str());
	morph_ = environment == MorphMode::Auto ? options.morph : environment;
	platform_ = options.drawn ? platform::createPlatform(hidden_) : platform::createNoDisplayPlatform();
	if(options.clock) clock_ = options.clock;
	followSystemEvents();
	instanceAlive = true;
}

Application::~Application() {
	// Windows (and their GL contexts) go before the windowing system, those that share a context first
	while(!windows_.empty()) windows_.pop_back();
	platform_.reset();
	instanceAlive = false;
}

Window& Application::createWindow(std::string title, int width, int height) {
	std::unique_ptr<platform::NativeWindow> native = platform_->createWindow(title, width, height);
	Window& window = adopt(std::move(native), std::move(title), width, height);
	onWindowOpened.emit(window);
	return window;
}

Window& Application::createWindow(std::string title, int width, int height, const Window& sharing,
                                  WindowOptions options) {
	void* handle = sharing.nativeHandle();
	std::unique_ptr<platform::NativeWindow> native =
	    handle ? platform_->createSharedWindow(title, width, height, handle, options)
		       : platform_->createWindow(title, width, height);
	Window& window = adopt(std::move(native), std::move(title), width, height);
	window.sharing_ = &sharing; // destroyed with it (destroyWindow())
	// Nothing to share: an ordinary window, placed and layered after it opens
	if(!handle) {
		if(options.floating) window.setFloating(true);
		if(options.position) window.setPosition(*options.position);
	}
	if(const auto& font = sharing.defaultFont_) window.setDefaultFont(font);
	onWindowOpened.emit(window);
	return window;
}

void Application::destroyWindow(Window& window) {
	if(doomed(&window) || std::ranges::none_of(windows_, [&](const auto& own) { return own.get() == &window; })) return;
	window.setShouldClose(true);
	window.setVisible(false);
	doomed_.push_back(&window);
	if(!running_) destroyDoomed();
}

bool Application::doomed(const Window* window) const noexcept { return std::ranges::contains(doomed_, window); }

void Application::destroyDoomed() {
	// The windows that share a doomed one's context go with it (they draw with its objects), so they are doomed too
	for(std::size_t i = 0; i < doomed_.size(); ++i)
		for(const auto& window : windows_)
			if(window->sharing_ == doomed_[i] && !doomed(window.get())) doomed_.push_back(window.get());
	// Newest first: a window shares the context of an older one, so it goes before it
	for(std::size_t i = windows_.size(); i-- > 0;)
		if(doomed(windows_[i].get())) windows_.erase(windows_.begin() + static_cast<std::ptrdiff_t>(i));
	doomed_.clear();
}

void Application::announceClosed() {
	std::vector<Window*> closed;
	for(const auto& window : windows_) {
		const bool shut = window->shouldClose();
		if(shut && !window->closeAnnounced_ && !doomed(window.get())) closed.push_back(window.get());
		window->closeAnnounced_ = shut;
	}
	for(Window* window : closed) // a slot may destroy or open windows: each is looked for again
		if(std::ranges::any_of(windows_, [&](const auto& own) { return own.get() == window; }) && !doomed(window))
			onWindowClosed.emit(*window);
	destroyDoomed();
}

void Application::setIconWindow(const Window& window) {
	if(void* handle = window.nativeHandle()) platform_->setIconWindow(handle, window.icon().get());
}

Window& Application::adopt(std::unique_ptr<platform::NativeWindow> native, std::string title, int width, int height) {
	std::unique_ptr<detail::Renderer> renderer;
	if(native) {
		renderer = gl::createRenderer(native->procAddressLoader()); // its context is current
		renderer->setOutputFramebuffer(native->outputFramebuffer());
	}

	// Window's constructor is private: only the Application creates windows
	windows_.push_back(std::unique_ptr<Window>(
	    new Window(std::move(native), std::move(renderer), *clock_, std::move(title), width, height)));
	Window& window = *windows_.back();
	window.routeDisplay({window.contentScale(), platform_->colorScheme(), platform_->reducedMotion(),
	                     platform_->reducedTransparency()});
	// Auto: only a window a person sees animates; pictures of hidden windows stay those of the settled app
	window.morph().setEnabled(morph_ == MorphMode::On || (morph_ == MorphMode::Auto && !hidden_));
	return window;
}

int Application::run() {
#ifdef __EMSCRIPTEN__
	// In a browser the page runs the loop: each of its frames renders, follows the system and runs the posted tasks.
	// run() never returns (the browser keeps main's objects, as it keeps the page), and there are no screenshots
	running_ = true;
	emscripten_set_main_loop_arg(
	    [](void* self) {
		    auto& application = *static_cast<Application*>(self);
		    application.platform_->waitEvents(0.0); // the canvas follows its place on the page
		    if(application.running_) renderOpenWindows(application.windows_);
		    application.announceClosed(); // its slots may open a window, or destroy those closed
		    // A task may open the next window: on a page it waits until the last one has left the only canvas
		    const bool tasksWait = [&application] {
			    const std::scoped_lock lock(application.tasksMutex_);
			    return !application.tasks_.empty();
		    }();
		    if(!tasksWait && !anyWindowOpen(application.windows_)) {
			    hideClosed(application.windows_); // one its own timer closed as it rendered
			    application.running_ = false;
		    }
		    if(!application.running_) {
			    emscripten_cancel_main_loop();
			    return;
		    }
		    application.followSystem();
		    application.runPostedTasks();
		    application.destroyDoomed();
	    },
	    this, 0, true);
	return EXIT_SUCCESS;
#else
	// AFFRESCOUI_SCREENSHOT=<file.ppm>: save a frame of each window and return. AFFRESCOUI_SCREENSHOT_AFTER=<ms>: run
	// normally for that long first (e.g. so peers can connect and change the screen)
	const std::optional<std::string> screenshot = environmentVariable("AFFRESCOUI_SCREENSHOT");
	const std::optional<std::string> after = environmentVariable("AFFRESCOUI_SCREENSHOT_AFTER");
	const double deadline = clock_->seconds() + (after ? std::strtod(after->c_str(), nullptr) / 1000.0 : 0.0);

	running_ = true;
	while(running_ && (!screenshot || clock_->seconds() < deadline)) {
		renderOpenWindows(windows_);
		announceClosed(); // its slots may open a window, or destroy those closed
		// Asked after both: a timer may have closed the last open window as it rendered (with nothing open, the wait
		// below would have no timer and no event to end it), and a slot may have opened one again
		if(!anyWindowOpen(windows_)) {
			hideClosed(windows_);
			break;
		}
		if(!running_) break; // a timer may have quit

		// Sleeps until there is input or a timer is due: no CPU or GPU used while idle
		wait(loopTimeout(windows_, screenshot.has_value(), deadline - clock_->seconds()));
		followContexts();
		followSystem();
		followReopen();
		followLinks();
		runPostedTasks();
		destroyDoomed();
	}
	running_ = false;
	destroyDoomed();

	if(!screenshot) return EXIT_SUCCESS;
	return saveScreenshots(windows_, *screenshot) ? EXIT_SUCCESS : EXIT_FAILURE;
#endif
}

#ifndef __EMSCRIPTEN__
void Application::wait(std::optional<double> timeoutSeconds) {
	const std::uint64_t events = platform_->eventsDelivered();
	platform_->waitEvents(timeoutSeconds);
	std::optional<double> nextTimer = secondsToNextTimer(windows_);
	// A timed wait of the system can end a little before its time: the rest is waited too, not a turn of its own
	for(int again = 0; again < 4 && nextTimer && *nextTimer > 0.0 && *nextTimer < 0.002 && !posted_ &&
	                   platform_->eventsDelivered() == events;
	    ++again) {
		platform_->waitEvents(nextTimer);
		nextTimer = secondsToNextTimer(windows_);
	}
	++turns_;
	if(posted_.exchange(false)) lastWake_ = Wake::Posted;
	else if(platform_->eventsDelivered() != events) lastWake_ = Wake::Input;
	else if(nextTimer && *nextTimer <= 0.0) lastWake_ = Wake::Timer;
	else lastWake_ = Wake::Unknown;
	++turnsBy_.at(static_cast<std::size_t>(lastWake_));
}
#endif

void Application::followSystem() {
	const std::optional<std::uint64_t> changes = platform_->appearanceChanges();
	if(changes && changes == appearanceSeen_) return; // nothing announced since the last time: nothing to ask
	appearanceSeen_ = changes;
	const ColorScheme scheme = platform_->colorScheme();
	const bool reduced = platform_->reducedMotion();
	const bool opaque = platform_->reducedTransparency();
	for(const auto& window : windows_)
		if(!doomed(window.get()) && (window->colorScheme() != scheme || window->reducedMotion() != reduced ||
		                             window->reducedTransparency() != opaque))
			window->routeDisplay({window->contentScale(), scheme, reduced, opaque});
}

void Application::followReopen() {
	const std::uint64_t reopenings = platform_->reopenings();
	if(reopenings == reopeningsSeen_) return;
	reopeningsSeen_ = reopenings;
	onReopen.emit(); // several at once are one
}

void Application::followSystemEvents() {
	platform_->listen({[this] { onBackground.emit(); },
	                   [this] {
		                   for(const auto& window : windows_) window->requestFrame(); // the screen kept no picture
		                   onForeground.emit();
	                   },
	                   [this] { onBack.emit(); }, [this](std::string link) { links_.push_back(std::move(link)); }});
}

void Application::setLinkScheme(std::string scheme) {
	std::ranges::transform(scheme, scheme.begin(),
	                       [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
	platform_->setLinkScheme(std::move(scheme));
}

void Application::followLinks() {
	if(links_.empty() || onOpenLink.empty()) return;
	const std::vector<std::string> links = std::exchange(links_, {}); // a slot may have others come
	for(const std::string& link : links) onOpenLink.emit(link);
}

void Application::followContexts() {
	const std::uint64_t lost = platform_->contextsLost();
	if(lost == contextsSeen_) return;
	contextsSeen_ = lost;
	for(const auto& window : windows_) {
		if(!window->native_ || !window->renderer_) continue;
		window->native_->makeCurrent();
		window->renderer_.reset(); // its objects went with the old context: their names mean nothing in the new one
		window->renderer_ = gl::createRenderer(window->native_->procAddressLoader());
		window->renderer_->setOutputFramebuffer(window->native_->outputFramebuffer());
		window->requestFrame();
	}
}

void Application::post(std::function<void()> task) {
	{
		const std::scoped_lock lock(tasksMutex_);
		tasks_.push_back(std::move(task));
	}
	posted_ = true;
	platform_->wake(); // wake up the event loop's wait
}

void Application::runPostedTasks() {
	std::vector<std::function<void()>> tasks;
	{
		const std::scoped_lock lock(tasksMutex_);
		tasks.swap(tasks_);
	}
	for(const auto& task : tasks) task();
}

void Application::quit() {
	// Called on the main thread, from inside run() (a task, a timer, an event): the loop sees it before it waits again,
	// so waking the wait would leave an empty event behind, and the next run() would turn once for it
	running_ = false;
}

} // namespace affresco
