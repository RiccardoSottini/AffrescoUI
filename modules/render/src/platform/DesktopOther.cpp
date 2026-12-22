/// @file
/// The desktop helpers on Linux, the web and the other systems: no native menu bar (it needs D-Bus menus, which most
/// desktops don't show), and a light colour scheme. Linux and the other systems give full motion (the system's
/// settings need the D-Bus settings portal); in a browser, motion and transparency follow the page's
/// `prefers-reduced-motion` and `prefers-reduced-transparency`. Apps
/// draw a menu bar of their own (Window::setMenuBar() returns false).

#include "platform/Desktop.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

#include <utility>

// clang-format off
/// Whether the browser asks for less motion now. The media query is made once and kept, so a read costs no
/// allocation.
/// @return 1 if `prefers-reduced-motion: reduce` matches, 0 otherwise or where the browser can't tell.
EM_JS(int, affresco_reduced_motion, (), {
	if (globalThis.affrescoReducedMotion === undefined)
		globalThis.affrescoReducedMotion =
		    typeof matchMedia === "function" ? matchMedia("(prefers-reduced-motion: reduce)") : null;
	const query = globalThis.affrescoReducedMotion;
	return query !== null && query.matches ? 1 : 0;
});

/// Whether the browser asks for less transparency now, as affresco_reduced_motion() reads motion.
/// @return 1 if `prefers-reduced-transparency: reduce` matches, 0 otherwise or where the browser can't tell.
EM_JS(int, affresco_reduced_transparency, (), {
	if (globalThis.affrescoReducedTransparency === undefined)
		globalThis.affrescoReducedTransparency =
		    typeof matchMedia === "function" ? matchMedia("(prefers-reduced-transparency: reduce)") : null;
	const query = globalThis.affrescoReducedTransparency;
	return query !== null && query.matches ? 1 : 0;
});

/// Starts announcing changes of `prefers-reduced-motion` and `prefers-reduced-transparency` to
/// affresco_motion_changed(), with a context.
/// @param watch The context handed back: the watch that asked (a WebAppearanceWatch).
EM_JS(void, affresco_motion_watch, (void* watch), {
	if (globalThis.affrescoReducedMotion === undefined)
		globalThis.affrescoReducedMotion =
		    typeof matchMedia === "function" ? matchMedia("(prefers-reduced-motion: reduce)") : null;
	if (globalThis.affrescoReducedTransparency === undefined)
		globalThis.affrescoReducedTransparency =
		    typeof matchMedia === "function" ? matchMedia("(prefers-reduced-transparency: reduce)") : null;
	const queries = [globalThis.affrescoReducedMotion, globalThis.affrescoReducedTransparency];
	if (queries[0] === null && queries[1] === null) return;
	if (globalThis.affrescoMotionListeners === undefined) globalThis.affrescoMotionListeners = new Map();
	const listeners = globalThis.affrescoMotionListeners;
	const listener = () => _affresco_motion_changed(watch);
	listeners.set(watch, listener);
	for (const query of queries) if (query !== null) query.addEventListener("change", listener);
});

/// Stops announcing to a watch; nothing reaches it after this returns.
/// @param watch The watch given to affresco_motion_watch().
EM_JS(void, affresco_motion_unwatch, (void* watch), {
	const listeners = globalThis.affrescoMotionListeners;
	const listener = listeners?.get(watch);
	if (listener === undefined) return;
	listeners.delete(watch);
	for (const query of [globalThis.affrescoReducedMotion, globalThis.affrescoReducedTransparency])
		if (query !== null) query.removeEventListener("change", listener);
});
// clang-format on
#endif

namespace affresco::platform::desktop {

ColorScheme colorScheme() { return ColorScheme::Light; }

#ifdef __EMSCRIPTEN__
bool reducedMotion() { return affresco_reduced_motion() != 0; }

bool reducedTransparency() { return affresco_reduced_transparency() != 0; }

namespace {

/// The browser's `change` listener on `prefers-reduced-motion` and `prefers-reduced-transparency`, removed when
/// destroyed, so no announcement reaches a platform that has gone. The page has one thread, so the listener runs on the
/// main thread, between frames.
class WebAppearanceWatch final : public AppearanceWatch {
public:
	/// Starts listening.
	/// @param changed Called after each change.
	explicit WebAppearanceWatch(std::function<void()> changed) : changed_(std::move(changed)) {
		affresco_motion_watch(this);
	}
	/// Stops listening.
	~WebAppearanceWatch() override { affresco_motion_unwatch(this); }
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
/// Called by the browser's listener when `prefers-reduced-motion` or `prefers-reduced-transparency` changes: tells
/// the watch, which wakes the loop so that its next turn reads reducedMotion() and reducedTransparency() again.
/// @param watch The watch given to affresco_motion_watch(), alive until affresco_motion_unwatch() returns.
extern "C" EMSCRIPTEN_KEEPALIVE void affresco_motion_changed(const void* watch) {
	static_cast<const affresco::platform::desktop::WebAppearanceWatch*>(watch)->announce();
}
#endif
