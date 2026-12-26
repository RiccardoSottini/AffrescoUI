/// @file
/// host::runMirror(): the page's side of MirrorLink in the browser, over `Module.mirrorPage` (web/device.js), and the
/// screen the mirror opens.

#include "Mirror.hpp"

#include "MirrorLink.hpp"

#include <affresco/DeviceSync.hpp>
#include <affresco/affresco.hpp>
#include <affresco/net/DeviceLink.hpp>

#include <emscripten.h>

#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <utility>

// clang-format off

/// The page's address as it was opened, with the code's secret, given once: the page forgets it.
/// @return It, for the caller to free.
EM_JS(char*, affresco_mirror_address, (), {
	const page = Module["mirrorPage"];
	const address = page["address"];
	page["address"] = "";
	return stringToNewUTF8(address);
});

/// The ticket the page kept from an earlier connection, or an empty text.
/// @return It, for the caller to free.
EM_JS(char*, affresco_mirror_ticket, (), { return stringToNewUTF8(Module["mirrorPage"]["ticket"]()); });

/// Keeps the ticket for the page's next visit; an empty one forgets it.
/// @param ticket The ticket.
EM_JS(void, affresco_mirror_keep, (const char* ticket), { Module["mirrorPage"]["keep"](UTF8ToString(ticket)); });

/// Tells the person how the connection is.
/// @param state "connecting", "open", "expired", "lost" or "failed".
/// @param detail What more to say; may be empty.
EM_JS(void, affresco_mirror_show, (const char* state, const char* detail), {
	Module["mirrorPage"]["show"](UTF8ToString(state), UTF8ToString(detail));
});

/// Says something in passing over the app: what became of a change, or what was dropped.
/// @param text The sentence; shown as text, never as markup.
EM_JS(void, affresco_mirror_notice, (const char* text), { Module["mirrorPage"]["notice"](UTF8ToString(text)); });

/// Names the page after the app.
/// @param title The app's name.
EM_JS(void, affresco_mirror_title, (const char* title), { Module["mirrorPage"]["title"](UTF8ToString(title)); });

/// Starts the page again.
EM_JS(void, affresco_mirror_restart, (), { Module["mirrorPage"]["restart"](); });

/// Asks whether the computer still gives out the page; affresco_mirror_probed() gets the answer.
/// @param probe The question's number.
EM_JS(void, affresco_mirror_probe, (int probe), {
	Module["mirrorPage"]["reachable"]().then(reachable => _affresco_mirror_probed(probe, reachable ? 1 : 0));
});

/// The runtime functions the code above calls, which the linker must keep.
EM_JS_DEPS(affresco_mirror, "$UTF8ToString,$stringToNewUTF8");

// clang-format on

namespace host {

namespace {

/// The files every app shares (the fonts), which this program came with: the computer needn't send them again.
constexpr const char* sharedAssets = "/assets/shared/fonts";

/// Runs tasks on the page's thread, one turn of its event loop later: the application's own loop starts only once
/// there is a window to draw.
class PageExecutor final : public affresco::Executor {
public:
	/// Queues a task for the next turn.
	/// @param task The task.
	void post(std::function<void()> task) override { later(0.0, std::move(task)); }

	/// Runs a task later. What it throws is said in the page, which would show a connection that never ends otherwise.
	/// @param milliseconds How much later.
	/// @param task The task.
	static void later(double milliseconds, std::function<void()> task) {
		auto held = std::make_unique<std::function<void()>>(std::move(task));
		emscripten_async_call(
		    [](void* pointer) {
			    const std::unique_ptr<std::function<void()>> run(static_cast<std::function<void()>*>(pointer));
			    try {
				    (*run)();
			    } catch(const std::exception& error) {
				    affresco_mirror_show("failed", error.what());
			    }
		    },
		    held.release(), static_cast<int>(milliseconds));
	}
};

/// A text the page gave, freed.
/// @param text The text, from stringToNewUTF8.
/// @return It.
std::string taken(char* text) {
	const std::unique_ptr<char, decltype(&std::free)> held(text, &std::free);
	return held ? std::string(held.get()) : std::string();
}

/// What web/device.js calls a state.
/// @param state The state.
/// @return Its name.
const char* nameOf(MirrorState state) {
	switch(state) {
	case MirrorState::Connecting:
		return "connecting";
	case MirrorState::Open:
		return "open";
	case MirrorState::Expired:
		return "expired";
	case MirrorState::Lost:
		return "lost";
	}
	return "lost";
}

/// The page's mirror: the application, the link and the app shown. Made once, for as long as the page is open.
class Mirror {
public:
	/// Makes the link; start() connects it.
	Mirror() : link_(page()) {}
	Mirror(const Mirror&) = delete;            ///< The page's callbacks refer to it.
	Mirror& operator=(const Mirror&) = delete; ///< The page's callbacks refer to it.

	/// Connects.
	void start() { link_.connect(); }
	/// Hears that the person looks at the page again.
	void woken() { link_.woken(); }
	/// Hears whether the computer still gives out the page.
	/// @param probe The question asked.
	/// @param reachable The answer.
	void probed(int probe, bool reachable) {
		if(probe != probe_ || !answer_) return;
		std::exchange(answer_, nullptr)(reachable);
	}

private:
	/// What the link works with, in this page.
	/// @return It.
	MirrorPage page() {
		MirrorPage page;
		page.url = taken(affresco_mirror_address());
		page.ticket = taken(affresco_mirror_ticket());
		page.open = [this](const std::string& url, const std::string& ticket,
		                   std::function<void(const std::string&)> onTicket) {
			return affresco::net::openDeviceLink(executor_, url, ticket, std::move(onTicket));
		};
		page.use = [this](std::unique_ptr<affresco::Channel> channel) { use(std::move(channel)); };
		page.keepTicket = [](const std::string& ticket) { affresco_mirror_keep(ticket.c_str()); };
		page.forgetTicket = [] { affresco_mirror_keep(""); };
		page.probe = [this](std::function<void(bool)> answer) {
			answer_ = std::move(answer);
			affresco_mirror_probe(++probe_);
		};
		page.after = [](double milliseconds, std::function<void()> task) {
			PageExecutor::later(milliseconds, std::move(task));
		};
		page.show = [](MirrorState state) { affresco_mirror_show(nameOf(state), ""); };
		return page;
	}

	/// Gives the app a new connection: its first asks for the app, the ones after go on with it.
	/// @param channel The connection.
	void use(std::unique_ptr<affresco::Channel> channel) {
		if(mirror_) return mirror_->reconnect(std::move(channel));
		mirror_ = std::make_unique<affresco::DeviceMirror>(
		    std::move(channel), [this](affresco::Screen& screen) { open(screen); }, sharedAssets);
		// Outside the connection's own callback, which the next one replaces
		mirror_->onClosed.connect([this] { PageExecutor::later(0.0, [this] { link_.closed(); }); });
		mirror_->onFailed.connect([](const std::string& why) { affresco_mirror_show("failed", why.c_str()); });
		mirror_->onNotice.connect([](const std::string& what) { affresco_mirror_notice(what.c_str()); });
	}

	/// Grants a screen that arrived what a mirror may have, which is nothing of its own, and shows it once the mirror
	/// is done making it. The page has one canvas, so a second screen starts the page again, with its ticket.
	/// @param screen The screen, before its window.
	void open(affresco::Screen& screen) {
		if(window_ != nullptr) { // the screen it showed is gone
			restarting_ = true;
			application_.destroyWindow(*std::exchange(window_, nullptr));
			affresco_mirror_restart();
		}
		if(restarting_) return;
		screen.setPlaceholderTypes(true); // what only the computer's program draws shows as a plain panel
		screen.allowFileDialogs(false);
		screen.allowOtherWindows(false);
		screen.allowChannels(false);
		PageExecutor::later(0.0, [this] { show(); });
	}

	/// Opens the window in the page's canvas and starts drawing it.
	void show() {
		affresco::Screen* screen = mirror_->screen();
		if(screen == nullptr || window_ != nullptr || restarting_) return;
		try {
			window_ = &screen->createWindow(application_);
		} catch(const std::exception& error) {
			affresco_mirror_show("failed", error.what());
			return;
		}
		// The Toolbox opens with a keyboard's chord and its tools need one, or a pointer that hovers: a phone has
		// neither, so none is offered
		for(const affresco::Tool tool : {affresco::Tool::Ask, affresco::Tool::Sculpt, affresco::Tool::Lens,
		                                 affresco::Tool::Forms, affresco::Tool::Draw, affresco::Tool::Style})
			window_->setToolOffered(tool, false);
		const std::string name = mirror_->appName();
		affresco_mirror_title((name.empty() ? window_->title() : name).c_str());
		link_.opened();
		// On its own turn, as the loop starts by leaving every function under it
		emscripten_async_call([](void* application) { static_cast<affresco::Application*>(application)->run(); },
		                      &application_, 0);
	}

	affresco::Application application_;              ///< Draws the window; its loop starts with it.
	PageExecutor executor_;                          ///< Delivers the connection's messages.
	MirrorLink link_;                                ///< Keeps the page connected.
	std::unique_ptr<affresco::DeviceMirror> mirror_; ///< The app, once a connection was made.
	affresco::Window* window_ = nullptr;             ///< The page's window, once the app arrived.
	bool restarting_ = false;                        ///< The page starts again: nothing more opens in it.
	int probe_ = 0;                                  ///< The last question of affresco_mirror_probe().
	std::function<void(bool)> answer_;               ///< Waits for its answer.
};

/// The page's mirror, for the functions the page calls.
/// @return It, or nullptr before runMirror().
Mirror*& pageMirror() {
	static Mirror* mirror = nullptr;
	return mirror;
}

} // namespace

int runMirror() {
	pageMirror() = new Mirror; // NOLINT(cppcoreguidelines-owning-memory): it lives as long as the page
	pageMirror()->start();
	emscripten_exit_with_live_runtime();
}

} // namespace host

/// Hears from the page that the person looks at it again, or that the network is back.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_mirror_woken() {
	if(host::pageMirror() != nullptr) host::pageMirror()->woken();
}

/// Hears whether the computer still gives out the page (affresco_mirror_probe()).
/// @param probe The question's number.
/// @param reachable 1 if it does.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_mirror_probed(int probe, int reachable) {
	if(host::pageMirror() != nullptr) host::pageMirror()->probed(probe, reachable != 0);
}
