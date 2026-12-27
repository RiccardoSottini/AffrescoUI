#pragma once

/// @file
/// platform::sdl::SdlWindow: a window of SDL's with its OpenGL context, and its events as the Window's typed ones.

#include "platform/Platform.hpp"
#include "platform/sdl/SdlPlatform.hpp"
#include "platform/sdl/SdlText.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::platform::sdl {

class SdlWindow;

/// What the platform's windows tell its event loop, and what it tells them. Main thread only.
struct LoopState {
	SdlOptions options;              ///< How the platform started.
	bool waiting = false;            ///< Inside waitEvents(): only then must a window's wake() end the wait.
	std::uint64_t events = 0;        ///< The events the windows were delivered (Platform::eventsDelivered()).
	std::vector<SdlWindow*> windows; ///< The open windows, the latest last.
	std::function<void()> wake;      ///< Platform::wake().
};

/// A window and its context.
class SdlWindow final : public NativeWindow {
public:
	/// Opens the window, makes its context current and turns vsync on.
	/// @param title The title.
	/// @param width In window units; on a phone the window fills the display.
	/// @param height In window units.
	/// @param sharing A window whose context shares its objects with this one's, or nullptr.
	/// @param window Its border, layer, place and focus.
	/// @param loop The platform's loop state, which outlives the window.
	/// @throws std::runtime_error If the window or its context can't be created.
	SdlWindow(const std::string& title, int width, int height, SDL_Window* sharing, const WindowOptions& window,
	          LoopState& loop);
	~SdlWindow() override;

	SdlWindow(const SdlWindow&) = delete;
	SdlWindow& operator=(const SdlWindow&) = delete;
	SdlWindow(SdlWindow&&) = delete;
	SdlWindow& operator=(SdlWindow&&) = delete;

	/// Delivers one of SDL's events to the Window, if it is about it.
	/// @param event An event of this window.
	void deliver(const SDL_Event& event);
	/// The events that came are delivered: what waited for the next one goes now.
	void settle();
	/// Delivers a drop.
	/// @param paths The files and folders.
	void dropFiles(std::vector<std::string> paths);
	/// Shows what an input method is composing in the field with the focus, if one takes text.
	/// @param utf8 All of it; empty when it ended.
	void compose(const std::string& utf8);
	/// Asks the Window to close.
	/// @param always Whether its listeners can't keep it open: the system is ending the program.
	void requestClose(bool always);
	/// Tells the Window what the device covers of it now, if that changed.
	/// @return Whether it did.
	bool updateSafeArea();
	/// Tells the Window its size, if it is another one than it was told.
	/// @return Whether it was.
	bool updateSize();
	/// Draws again at once, while a live resize blocks the event loop.
	void redrawNow();
	/// The program is back from the background, where Android took what the window showed on away.
	void returned();
	/// Takes the context SDL made in place of the lost one, which it made current.
	void adoptContext() { context_ = SDL_GL_GetCurrentContext(); }

	void connect(Window& window) override;
	void setTitle(const std::string& title) override { SDL_SetWindowTitle(handle_, title.c_str()); }
	void setIcon(const Bitmap* icon) override { static_cast<void>(icon); } // a phone's is in its package
	void setSize(int width, int height) override;
	void setMinSize(int width, int height) override;
	[[nodiscard]] bool isVisible() const override { return (SDL_GetWindowFlags(handle_) & SDL_WINDOW_HIDDEN) == 0; }
	void setVisible(bool visible) override;
	[[nodiscard]] bool shouldClose() const override { return shouldClose_; }
	void setShouldClose(bool close) override { shouldClose_ = close; }
	void focus() override;
	[[nodiscard]] bool isFullscreen() const override {
		return (SDL_GetWindowFlags(handle_) & SDL_WINDOW_FULLSCREEN) != 0;
	}
	void setFullscreen(bool fullscreen) override { SDL_SetWindowFullscreen(handle_, fullscreen); }
	[[nodiscard]] std::string clipboardText() const override;
	void setClipboardText(const std::string& utf8) override { SDL_SetClipboardText(utf8.c_str()); }
	void setCursor(Cursor cursor) override;
	void showKeyboard(TextEntry entry) override;
	void hideKeyboard() override;
	[[nodiscard]] PixelSize framebufferSize() const override;
	[[nodiscard]] unsigned outputFramebuffer() const override;
	void makeCurrent() override;
	void present() override;
	[[nodiscard]] ProcAddressLoader procAddressLoader() const override;
	void wake() override;
	[[nodiscard]] void* handle() const noexcept override { return handle_; }
	[[nodiscard]] float contentScale() const override;
	bool setMenuBar(const std::vector<MenuItem>& menus) override;
	[[nodiscard]] bool fileDialogs() const override { return false; }
	[[nodiscard]] std::vector<std::string> chooseFiles(const FileDialog& dialog) override;

private:
	/// The Window it was connected to, counting the event it is given.
	/// @return It.
	Window& delivered();
	/// A place in SDL's window coordinates, in window units.
	/// @param x From the left.
	/// @param y From the top.
	/// @return It.
	[[nodiscard]] Vec2 toUnits(float x, float y) const noexcept { return {x / unit_, y / unit_}; }
	/// The window's size.
	/// @return It, in whole window units.
	[[nodiscard]] std::array<int, 2> sizeInUnits() const;
	/// Works out again how many of SDL's coordinates a window unit is (unit_).
	void updateUnit();
	/// The window went to a display of another scale, or its display changed.
	void rescale();
	/// Delivers what happened to the window itself.
	/// @param event The event.
	/// @return Whether it was that kind of event.
	bool deliverWindow(const SDL_Event& event);
	/// Delivers what the mouse did.
	/// @param event The event.
	/// @return Whether it was that kind of event.
	bool deliverMouse(const SDL_Event& event);
	/// Delivers what a finger did.
	/// @param event The event.
	void deliverFinger(const SDL_TouchFingerEvent& event);
	/// Delivers a key.
	/// @param event The event.
	void deliverKey(const SDL_KeyboardEvent& event);
	/// Delivers a key an on-screen keyboard pressed, which SDL makes up from the text it typed.
	/// @param event The event.
	void deliverSoftKey(const SDL_KeyboardEvent& event);
	/// Delivers a text typed for good.
	/// @param utf8 The text.
	void deliverText(const std::string& utf8);
	/// The on-screen keyboard showed or hid.
	void keyboardChanged();
	/// Forgets the composition when the focus isn't where it began.
	void followFocus();
	/// Changes the text before the caret by typing.
	/// @param edit How.
	void type(const TextEdit& edit);
	/// Presses a key and lets it go.
	/// @param key The key.
	/// @param mods The modifiers held.
	void press(Key key, Mods mods = {});
	/// Presses the Enters that waited to be told from the lines of a pasted text (deliverSoftKey()).
	void pressEnters();

	LoopState& loop_;                      ///< The platform's; outlives the window.
	SDL_Window* handle_ = nullptr;         ///< Destroyed with this object.
	SDL_GLContext context_ = nullptr;      ///< Its context, or nullptr (SdlOptions::contexts).
	Window* window_ = nullptr;             ///< The Window it was connected to.
	float unit_ = 1.0f;                    ///< SDL's window coordinates per window unit.
	bool shouldClose_ = false;             ///< See shouldClose().
	TextEntry entry_ = TextEntry::None;    ///< What the on-screen keyboard was last asked to type.
	int enters_ = 0;                       ///< Enters of the on-screen keyboard not pressed yet.
	bool newSurface_ = true;               ///< No frame was shown yet on what it shows on now.
	bool frameWanted_ = false;             ///< Asks for another frame once the events are delivered (present()).
	bool physicalBackspace_ = false;       ///< A real keyboard holds Backspace down.
	bool physicalEnter_ = false;           ///< A real keyboard holds Enter down.
	TextComposer composer_;                ///< What an input method is composing.
	const Panel* composingIn_ = nullptr;   ///< The panel it is composed in; only compared.
	std::array<SDL_Cursor*, 6> cursors_{}; ///< Made on first use, by Cursor.
};

} // namespace affresco::platform::sdl
