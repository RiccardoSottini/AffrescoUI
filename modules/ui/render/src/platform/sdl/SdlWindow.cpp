/// @file
/// platform::sdl::SdlWindow: a window of SDL's, and its events as the typed ones of affresco/render/Events.hpp.

#include "platform/sdl/SdlWindow.hpp"

#include "affresco/render/Window.hpp"
#include "platform/UnitScale.hpp"
#include "platform/sdl/SdlKeys.hpp"
#include "platform/sdl/SdlSystem.hpp"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#include <glad/glad.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>

namespace affresco::platform::sdl {

namespace {

/// Looks an OpenGL function up in the current context.
/// @param name The function's name.
/// @return Its address, or nullptr.
void* glFunction(const char* name) {
	return reinterpret_cast<void*>(SDL_GL_GetProcAddress(name)); // NOLINT(*-reinterpret-cast): SDL's own type
}

/// No OpenGL function: the loader of a window without a context.
/// @param name The function's name.
/// @return nullptr.
void* noFunction(const char* name) {
	static_cast<void>(name);
	return nullptr;
}

/// The error SDL reports, as an exception's text.
/// @param what What couldn't be done.
/// @return The text.
std::string because(const char* what) { return std::string("AffrescoUI: ") + what + ": " + SDL_GetError(); }

/// Asks for the context of the build's backend for the windows opened next.
/// @param sharing Whether it shares its objects with the current one.
void askForContext(bool sharing) {
#ifdef AFFRESCOUI_GLES3
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
	for(const SDL_GLAttr channel : {SDL_GL_RED_SIZE, SDL_GL_GREEN_SIZE, SDL_GL_BLUE_SIZE, SDL_GL_ALPHA_SIZE})
		SDL_GL_SetAttribute(channel, 8);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, sharing ? 1 : 0);
}

/// Destroys a window, once the system's side of it knows.
/// @param window The window.
void destroy(SDL_Window* window) {
	system::leave(window);
	SDL_DestroyWindow(window);
}

/// The properties of an on-screen keyboard for what a field takes.
/// @param entry What it takes.
/// @return Them; the caller destroys them.
SDL_PropertiesID keyboardFor(TextEntry entry) {
	const SDL_PropertiesID keyboard = SDL_CreateProperties();
	const bool words = entry == TextEntry::Line || entry == TextEntry::Lines;
	const bool several = entry == TextEntry::Lines || entry == TextEntry::Code;
	SDL_TextInputType type = SDL_TEXTINPUT_TYPE_TEXT;
	if(entry == TextEntry::Number) type = SDL_TEXTINPUT_TYPE_NUMBER;
	if(entry == TextEntry::Password) type = SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN;
	SDL_SetNumberProperty(keyboard, SDL_PROP_TEXTINPUT_TYPE_NUMBER, type);
	SDL_SetNumberProperty(keyboard, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER,
	                      entry == TextEntry::Lines ? SDL_CAPITALIZE_SENTENCES : SDL_CAPITALIZE_NONE);
	SDL_SetBooleanProperty(keyboard, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, words);
	SDL_SetBooleanProperty(keyboard, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, several);
	return keyboard;
}

/// Whether a key types a character, or changes the one another types: what an on-screen keyboard's text says already.
/// @param key The key.
/// @return Whether it does.
bool typesText(Key key) noexcept {
	return (key >= Key::Space && key <= Key::World2) || (key >= Key::Keypad0 && key <= Key::KeypadEqual) ||
	       key == Key::LeftShift || key == Key::RightShift;
}

/// The phase of a finger's event.
/// @param type SDL's kind of event.
/// @return It.
TouchPhase phaseOf(SDL_EventType type) noexcept {
	switch(type) {
	case SDL_EVENT_FINGER_DOWN:
		return TouchPhase::Began;
	case SDL_EVENT_FINGER_UP:
		return TouchPhase::Ended;
	case SDL_EVENT_FINGER_CANCELED:
		return TouchPhase::Cancelled;
	default:
		return TouchPhase::Moved;
	}
}

} // namespace

SdlWindow::SdlWindow(const std::string& title, int width, int height, SDL_Window* sharing, const WindowOptions& window,
                     LoopState& loop)
    : loop_(loop) {
	const SdlOptions& options = loop_.options;
	SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	if(options.contexts) flags |= SDL_WINDOW_OPENGL;
	if(options.hiddenWindows) flags |= SDL_WINDOW_HIDDEN | SDL_WINDOW_NOT_FOCUSABLE;
	// On a phone a borderless window would only lose the system's status bar
	if(!window.decorated && !options.phone) flags |= SDL_WINDOW_BORDERLESS;
	if(window.floating) flags |= SDL_WINDOW_ALWAYS_ON_TOP;

	SDL_GLContextState* const shared = sharing && options.contexts ? SDL_GL_GetCurrentContext() : nullptr;
	if(options.contexts) askForContext(shared != nullptr);
	handle_ = SDL_CreateWindow(title.c_str(), width, height, flags);
	if(!handle_) throw std::runtime_error(because("could not create a window"));
	if(options.contexts) {
		context_ = SDL_GL_CreateContext(handle_);
		if(!context_) {
			const std::string why = because("could not create a window's OpenGL context");
			destroy(handle_);
			throw std::runtime_error(why);
		}
		SDL_GL_SetSwapInterval(1); // vsync: never render faster than the display
	}
	updateUnit();
	if(unit_ != 1.0f) setSize(width, height); // SDL's coordinates are pixels there
	loop_.windows.push_back(this);
}

SdlWindow::~SdlWindow() {
	std::erase(loop_.windows, this);
	for(SDL_Cursor* cursor : cursors_)
		if(cursor) SDL_DestroyCursor(cursor);
	if(context_) SDL_GL_DestroyContext(context_);
	destroy(handle_);
}

void SdlWindow::connect(Window& window) {
	window_ = &window;
	if(loop_.options.phone) {
		const SDL_DisplayID display = SDL_GetDisplayForWindow(handle_);
		SDL_Rect bounds{};
		SDL_GetDisplayBounds(display, &bounds);
		// The width from which the systems themselves lay out for a tablet
		const bool tablet = static_cast<float>(std::min(bounds.w, bounds.h)) / unit_ >= 600.0f;
		window.setDevice(tablet ? DeviceKind::Tablet : DeviceKind::Phone);
		window.setPointerDevice(InputDevice::Touch);
	} else SDL_StartTextInput(handle_); // a desktop's keys always type; a phone's keyboard shows when asked
	updateSize();
	updateSafeArea();
	// It may have had the focus since SDL made it, before anyone listened
	if((SDL_GetWindowFlags(handle_) & SDL_WINDOW_INPUT_FOCUS) != 0) focusChanged(window, true);
}

/* What SDL's events mean */

void SdlWindow::deliver(const SDL_Event& event) {
	if(!window_ || deliverWindow(event) || deliverMouse(event)) return;
	switch(event.type) {
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		deliverKey(event.key);
		break;
	case SDL_EVENT_TEXT_INPUT:
		deliverText(event.text.text);
		break;
	case SDL_EVENT_TEXT_EDITING:
		compose(event.edit.text);
		break;
	case SDL_EVENT_FINGER_DOWN:
	case SDL_EVENT_FINGER_UP:
	case SDL_EVENT_FINGER_MOTION:
	case SDL_EVENT_FINGER_CANCELED:
		deliverFinger(event.tfinger);
		break;
	default:
		break;
	}
}

void SdlWindow::settle() {
	if(!window_) return;
	pressEnters();
	if(std::exchange(frameWanted_, false)) framebufferResized(*window_);
}

bool SdlWindow::deliverWindow(const SDL_Event& event) {
	switch(event.type) {
	case SDL_EVENT_WINDOW_RESIZED:
		if(updateSize()) ++loop_.events;
		updateSafeArea(); // a phone was turned
		return true;
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		framebufferResized(delivered());
		return true;
	case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
	case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
		rescale();
		return true;
	case SDL_EVENT_WINDOW_EXPOSED:
		framebufferResized(delivered()); // the system lost the picture: the next frame draws it all
		return true;
	case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
		updateSafeArea();
		return true;
	case SDL_EVENT_WINDOW_FOCUS_GAINED:
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		composer_.reset(); // the input method gave up what it composed, or typed it
		physicalBackspace_ = physicalEnter_ = false;
		focusChanged(*window_, event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
		return true;
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		requestClose(false);
		return true;
	case SDL_EVENT_SCREEN_KEYBOARD_SHOWN:
	case SDL_EVENT_SCREEN_KEYBOARD_HIDDEN:
		keyboardChanged();
		return true;
	default:
		return false;
	}
}

bool SdlWindow::deliverMouse(const SDL_Event& event) {
	switch(event.type) {
	case SDL_EVENT_MOUSE_MOTION:
		delivered().routeMouseMove(toUnits(event.motion.x, event.motion.y));
		return true;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	case SDL_EVENT_MOUSE_BUTTON_UP:
		if(const std::optional<MouseButton> button = buttonOf(event.button.button))
			delivered().routeMouseButton({*button, event.button.down ? Action::Press : Action::Release,
			                              modsOf(SDL_GetModState()), toUnits(event.button.x, event.button.y)});
		return true;
	case SDL_EVENT_MOUSE_WHEEL: // to the right is positive for SDL, negative for the typed events
		delivered().routeScroll({{-event.wheel.x, event.wheel.y}, toUnits(event.wheel.mouse_x, event.wheel.mouse_y)});
		return true;
	case SDL_EVENT_WINDOW_MOUSE_ENTER:
	case SDL_EVENT_WINDOW_MOUSE_LEAVE:
		delivered().routeCursorEnter(event.type == SDL_EVENT_WINDOW_MOUSE_ENTER);
		return true;
	default:
		return false;
	}
}

void SdlWindow::deliverFinger(const SDL_TouchFingerEvent& event) {
	const SDL_TouchDeviceType device = SDL_GetTouchDeviceType(event.touchID);
	if(device == SDL_TOUCH_DEVICE_INDIRECT_ABSOLUTE || device == SDL_TOUCH_DEVICE_INDIRECT_RELATIVE)
		return; // a trackpad's fingers aren't on the window
	const std::array<int, 2> size = sizeInUnits();
	delivered().routeTouch({static_cast<std::int64_t>(event.fingerID),
	                        phaseOf(event.type),
	                        {event.x * static_cast<float>(size[0]), event.y * static_cast<float>(size[1])},
	                        static_cast<double>(event.timestamp) / static_cast<double>(SDL_NS_PER_SECOND)});
}

void SdlWindow::deliverKey(const SDL_KeyboardEvent& event) {
	followFocus();
	if(loop_.options.phone && event.which == 0 && SDL_TextInputActive(handle_)) {
		deliverSoftKey(event);
		return;
	}
	pressEnters();
	const Key key = keyOf(event.scancode);
	if(key == Key::Backspace) physicalBackspace_ = event.down;
	if(key == Key::Enter) physicalEnter_ = event.down;
	const Mods mods = modsOf(event.mod);
	// While it composes, an input method has the keys: what they change comes as text
	if(composer_.composing() && event.down && !mods.control() && !mods.super()) return;
	const Action pressed = event.repeat ? Action::Repeat : Action::Press;
	delivered().routeKey({key, static_cast<int>(event.raw), event.down ? pressed : Action::Release, mods});
}

// An on-screen keyboard types text. SDL makes key presses of its ASCII characters too, before the text: those that type
// say nothing new. Enter only comes as a key, but one for each line of a pasted text comes before that text, whole: so
// Enters wait for what follows them. A real keyboard's Backspace and Enter come twice, as themselves and made of what
// they changed in the system's own text field.
void SdlWindow::deliverSoftKey(const SDL_KeyboardEvent& event) {
	if(!event.down) return; // pressed and let go at once
	const Key key = keyOf(event.scancode);
	const Mods mods = modsOf(event.mod);
	const bool shortcut = mods.control() || mods.alt() || mods.super();
	if(typesText(key) && !shortcut) return;
	if(key == Key::Enter) {
		if(!physicalEnter_) ++enters_;
		return;
	}
	pressEnters();
	if(key == Key::Backspace && physicalBackspace_) return;
	press(key, mods);
	updateSafeArea();
}

void SdlWindow::deliverText(const std::string& utf8) {
	followFocus();
	if(utf8.contains('\n')) { // several lines at once: pasted, and its Enters with it
		enters_ = 0;
		type(composer_.commit({}));
		delivered().routePaste(utf8);
		return;
	}
	pressEnters();
	type(composer_.commit(utf8));
	updateSafeArea();
}

void SdlWindow::compose(const std::string& utf8) {
	if(!window_) return;
	followFocus();
	const Panel* focused = window_->focusedPanel();
	if(!focused || focused->textEntry() == TextEntry::None || focused->textEntry() == TextEntry::Password) return;
	type(composer_.compose(utf8));
}

void SdlWindow::followFocus() {
	const Panel* focused = window_->focusedPanel();
	if(std::exchange(composingIn_, focused) != focused) composer_.reset();
}

void SdlWindow::type(const TextEdit& edit) {
	for(std::size_t i = 0; i < edit.deleted; ++i) press(Key::Backspace);
	for(const char32_t codepoint : edit.typed) delivered().routeChar({codepoint});
}

void SdlWindow::press(Key key, Mods mods) {
	delivered().routeKey({key, 0, Action::Press, mods});
	delivered().routeKey({key, 0, Action::Release, mods});
}

void SdlWindow::pressEnters() {
	for(int enters = std::exchange(enters_, 0); enters > 0; --enters) press(Key::Enter);
}

void SdlWindow::dropFiles(std::vector<std::string> paths) {
	if(!window_ || paths.empty()) return;
	float x = 0.0f, y = 0.0f;
	SDL_GetMouseState(&x, &y);
	dropped(delivered(), DropEvent{std::move(paths), toUnits(x, y)});
}

void SdlWindow::requestClose(bool always) {
	if(!window_) return;
	if(closeRequested(*window_) || always) shouldClose_ = true;
}

/* The size, the scale and what the device covers */

std::array<int, 2> SdlWindow::sizeInUnits() const {
	int width = 0, height = 0;
	SDL_GetWindowSize(handle_, &width, &height);
	return {pixelsToUnits(width, unit_), pixelsToUnits(height, unit_)};
}

bool SdlWindow::updateSize() {
	const std::array<int, 2> size = sizeInUnits();
	if(!window_ || size[0] <= 0 || size[1] <= 0) return false;
	if(size[0] == window_->width() && size[1] == window_->height()) return false;
	resized(*window_, size[0], size[1]);
	return true;
}

// SDL's coordinates are units on Cocoa, iOS and Wayland, where the display's scale is all in the pixel density, and
// pixels on Win32, X11 and Android, where none of it is
void SdlWindow::updateUnit() {
	const float scale = SDL_GetWindowDisplayScale(handle_), density = SDL_GetWindowPixelDensity(handle_);
	if(scale <= 0.0f || density <= 0.0f) return; // no display: as before
	const float coordinates = scale / density;
	unit_ = std::abs(coordinates - 1.0f) < 0.01f ? 1.0f : unitScale(coordinates);
}

void SdlWindow::rescale() {
	const float before = contentScale();
	updateUnit();
	updateSize();
	updateSafeArea();
	if(contentScale() != before) displayChanged(delivered(), contentScale());
}

float SdlWindow::contentScale() const {
	const float density = SDL_GetWindowPixelDensity(handle_);
	return unit_ * (density > 0.0f ? density : 1.0f);
}

bool SdlWindow::updateSafeArea() {
	if(!window_ || !loop_.options.phone) return false;
	const auto& covered = loop_.options.covered;
	std::optional<SafeArea> area = covered ? covered(handle_) : system::covered(handle_);
	SDL_Rect clear{};
	int width = 0, height = 0;
	if(!area && SDL_GetWindowSafeArea(handle_, &clear) && SDL_GetWindowSize(handle_, &width, &height))
		area = SafeArea{static_cast<float>(clear.y), static_cast<float>(width - clear.x - clear.w),
		                static_cast<float>(height - clear.y - clear.h), static_cast<float>(clear.x)};
	if(!area) return false;
	const SafeArea units{area->top / unit_, area->right / unit_, area->bottom / unit_, area->left / unit_};
	if(units == window_->safeArea()) return false;
	window_->setSafeArea(units);
	return true;
}

void SdlWindow::redrawNow() {
	if(!window_) return;
	updateSize();
	refresh(*window_);
}

void SdlWindow::returned() {
	newSurface_ = true;
	updateSafeArea();
}

PixelSize SdlWindow::framebufferSize() const {
	PixelSize size;
	SDL_GetWindowSizeInPixels(handle_, &size.width, &size.height);
	return size;
}

/* The on-screen keyboard */

void SdlWindow::showKeyboard(TextEntry entry) {
	composer_.reset();
	if(!loop_.options.phone) return;
	pressEnters();
	const bool shown = SDL_TextInputActive(handle_) && SDL_ScreenKeyboardShown(handle_);
	if(shown && std::exchange(entry_, entry) == entry && system::forgetText()) return;
	// Started again even while it shows: for another kind of field, and one the person hid shows only then
	entry_ = entry;
	if(SDL_TextInputActive(handle_)) SDL_StopTextInput(handle_);
	const SDL_PropertiesID keyboard = keyboardFor(entry);
	SDL_StartTextInputWithProperties(handle_, keyboard);
	SDL_DestroyProperties(keyboard);
	updateSafeArea();
}

void SdlWindow::hideKeyboard() {
	composer_.reset();
	if(!loop_.options.phone) return;
	SDL_StopTextInput(handle_);
	updateSafeArea();
}

// SDL also says "hidden" of a keyboard it is about to show again, and of one that never covered anything because the
// device has a real one
void SdlWindow::keyboardChanged() {
	updateSafeArea();
	if(!loop_.options.phone || SDL_ScreenKeyboardShown(handle_) || !SDL_TextInputActive(handle_)) return;
	SDL_StopTextInput(handle_);
	composer_.reset();
	window_->onScreenKeyboardHidden();
}

/* What the Window asks */

Window& SdlWindow::delivered() {
	++loop_.events;
	return *window_;
}

void SdlWindow::setSize(int width, int height) {
	if(!loop_.options.phone) SDL_SetWindowSize(handle_, unitsToPixels(width, unit_), unitsToPixels(height, unit_));
}

void SdlWindow::setMinSize(int width, int height) {
	if(!loop_.options.phone)
		SDL_SetWindowMinimumSize(handle_, unitsToPixels(width, unit_), unitsToPixels(height, unit_));
}

void SdlWindow::setVisible(bool visible) {
	if(visible && !loop_.options.hiddenWindows) SDL_ShowWindow(handle_); // hidden windows never come on screen
	else if(!visible) SDL_HideWindow(handle_);
}

void SdlWindow::focus() {
	if(!loop_.options.hiddenWindows) SDL_RaiseWindow(handle_);
}

std::string SdlWindow::clipboardText() const {
	char* text = SDL_GetClipboardText();
	std::string copy = text ? text : "";
	SDL_free(text);
	return copy;
}

void SdlWindow::setCursor(Cursor cursor) {
	static constexpr std::array<SDL_SystemCursor, 6> shapes = {
	    SDL_SYSTEM_CURSOR_DEFAULT,   SDL_SYSTEM_CURSOR_TEXT,      SDL_SYSTEM_CURSOR_POINTER,
	    SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NS_RESIZE, SDL_SYSTEM_CURSOR_CROSSHAIR};
	const auto index = static_cast<std::size_t>(cursor);
	if(!cursors_.at(index)) cursors_.at(index) = SDL_CreateSystemCursor(shapes.at(index));
	if(cursors_.at(index)) SDL_SetCursor(cursors_.at(index));
}

unsigned SdlWindow::outputFramebuffer() const {
	return static_cast<unsigned>(
	    SDL_GetNumberProperty(SDL_GetWindowProperties(handle_), SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER, 0));
}

void SdlWindow::makeCurrent() {
	if(context_ && (SDL_GL_GetCurrentContext() != context_ || SDL_GL_GetCurrentWindow() != handle_))
		SDL_GL_MakeCurrent(handle_, context_);
}

void SdlWindow::present() {
	if(!context_) return;
	// iOS presents the renderbuffer that is bound, and the renderer binds its own while it draws
	const auto shown = static_cast<GLuint>(
	    SDL_GetNumberProperty(SDL_GetWindowProperties(handle_), SDL_PROP_WINDOW_UIKIT_OPENGL_RENDERBUFFER_NUMBER, 0));
	if(shown != 0) glBindRenderbuffer(GL_RENDERBUFFER, shown);
	SDL_GL_SwapWindow(handle_);
	// Android can show the first frame copied to a new surface as black, so there is a second one
	if(loop_.options.phone && std::exchange(newSurface_, false)) {
		frameWanted_ = true;
		loop_.wake();
	}
}

ProcAddressLoader SdlWindow::procAddressLoader() const { return context_ ? glFunction : noFunction; }

// Outside the wait, the loop works out how long it may sleep before it sleeps
void SdlWindow::wake() {
	if(loop_.waiting) loop_.wake();
}

bool SdlWindow::setMenuBar(const std::vector<MenuItem>& menus) {
	static_cast<void>(menus);
	return false;
}

std::vector<std::string> SdlWindow::chooseFiles(const FileDialog& dialog) {
	static_cast<void>(dialog);
	return {};
}

} // namespace affresco::platform::sdl
