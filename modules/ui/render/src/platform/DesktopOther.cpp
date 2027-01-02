/// @file
/// The desktop helpers on Linux, the web and the other systems: no native menu bar (it needs D-Bus menus, which most
/// desktops don't show). Linux and the other systems give a light colour scheme and full motion (the system's settings
/// need the D-Bus settings portal); in a browser, colours, motion and transparency follow what the person asks pages
/// for (`prefers-color-scheme`, `prefers-reduced-motion`, `prefers-reduced-transparency`). Apps draw a menu bar of
/// their own (Window::setMenuBar() returns false).

#include "platform/Desktop.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

#include <utility>

// clang-format off
/// What the browser says of how the person likes pages to look, asked now. The media queries are made once and kept, so
/// a read costs no allocation.
/// @param which 0 for less motion, 1 for less transparency, 2 for dark colours.
/// @return 1 if that is what they like, 0 otherwise or where the browser can't tell.
EM_JS(int, affresco_page_look, (int which), {
	if (globalThis.affrescoPageLook === undefined)
		globalThis.affrescoPageLook = typeof matchMedia !== "function" ? [] :
			["reduced-motion: reduce", "reduced-transparency: reduce", "color-scheme: dark"]
				.map((look) => matchMedia("(prefers-" + look + ")"));
	return globalThis.affrescoPageLook[which]?.matches ? 1 : 0;
});

/// Starts announcing changes of what affresco_page_look() reads, called before, to affresco_look_changed(), with a
/// context.
/// @param watch The context handed back: the watch that asked (a WebAppearanceWatch).
EM_JS(void, affresco_look_watch, (void* watch), {
	if (globalThis.affrescoLookListeners === undefined) globalThis.affrescoLookListeners = new Map();
	const listener = () => _affresco_look_changed(watch);
	globalThis.affrescoLookListeners.set(watch, listener);
	for (const query of globalThis.affrescoPageLook) query.addEventListener("change", listener);
});

/// Stops announcing to a watch; nothing reaches it after this returns.
/// @param watch The watch given to affresco_look_watch().
EM_JS(void, affresco_look_unwatch, (void* watch), {
	const listener = globalThis.affrescoLookListeners?.get(watch);
	if (listener === undefined) return;
	globalThis.affrescoLookListeners.delete(watch);
	for (const query of globalThis.affrescoPageLook) query.removeEventListener("change", listener);
});
// clang-format on
#endif

namespace affresco::platform::desktop {

#ifdef __EMSCRIPTEN__
ColorScheme colorScheme() { return affresco_page_look(2) != 0 ? ColorScheme::Dark : ColorScheme::Light; }

bool reducedMotion() { return affresco_page_look(0) != 0; }

bool reducedTransparency() { return affresco_page_look(1) != 0; }

namespace {

/// The browser's `change` listener on what affresco_page_look() reads, removed when destroyed, so no announcement
/// reaches a platform that has gone. The page has one thread, so the listener runs on the main thread, between frames.
class WebAppearanceWatch final : public AppearanceWatch {
public:
	/// Starts listening.
	/// @param changed Called after each change.
	explicit WebAppearanceWatch(std::function<void()> changed) : changed_(std::move(changed)) {
		static_cast<void>(affresco_page_look(0)); // makes the queries
		affresco_look_watch(this);
	}
	/// Stops listening.
	~WebAppearanceWatch() override { affresco_look_unwatch(this); }
	WebAppearanceWatch(const WebAppearanceWatch&) = delete;
	WebAppearanceWatch& operator=(const WebAppearanceWatch&) = delete;
	WebAppearanceWatch(WebAppearanceWatch&&) = delete;
	WebAppearanceWatch& operator=(WebAppearanceWatch&&) = delete;

	/// Announces a change.
	void announce() const { changed_(); }

private:
	std::function<void()> changed_; ///< What to call.
};

} // namespace

std::unique_ptr<AppearanceWatch> watchColorScheme(std::function<void()> changed) {
	return std::make_unique<WebAppearanceWatch>(std::move(changed));
}
#else
ColorScheme colorScheme() { return ColorScheme::Light; }

bool reducedMotion() { return false; }

bool reducedTransparency() { return false; } // the D-Bus settings portal has none to read

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS and Windows keep it
std::unique_ptr<AppearanceWatch> watchColorScheme(std::function<void()> changed) {
	static_cast<void>(changed); // colorScheme() and reducedMotion() never change here
	return std::make_unique<AppearanceWatch>();
}
#endif

void keepOutOfSwitcher() {} // a hidden window has no taskbar entry

void showOnEveryDesktop(GLFWwindow* /*window*/, bool /*every*/) {} // the window manager decides

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS keeps it
void watchReopen(std::function<void()> /*reopened*/) {} // no Dock to click

void setApplicationIcon(const Bitmap* /*icon*/) {} // each window has its own (glfwSetWindowIcon), or none (Wayland)

std::vector<std::uint8_t> clipboardImagePng(std::size_t /*most*/) { return {}; } // none here

bool setClipboardImage(const Bitmap& /*image*/) { return false; }

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS and Windows keep it
std::unique_ptr<MenuBar> createMenuBar(GLFWwindow* /*window*/, MenuChosen /*chosen*/) { return nullptr; }

} // namespace affresco::platform::desktop

#ifdef __EMSCRIPTEN__
/// Called by the browser's listener when how the person likes pages to look changes: tells the watch, which wakes the
/// loop so that its next turn reads colorScheme(), reducedMotion() and reducedTransparency() again.
/// @param watch The watch given to affresco_look_watch(), alive until affresco_look_unwatch() returns.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_look_changed(const void* watch) {
	static_cast<const affresco::platform::desktop::WebAppearanceWatch*>(watch)->announce();
}
#endif
