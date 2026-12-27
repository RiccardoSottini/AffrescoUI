/// @file
/// html::PageView: the browser build's side of a page of elements (PageView.js is the page's).

#include "affresco/html/PageView.hpp"

#include "affresco/html/View.hpp"
#include "affresco/render/Bitmap.hpp"
#include "affresco/render/FrameStatistics.hpp"
#include "affresco/render/Window.hpp"

#include <emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../Assets.hpp"

// PageView.js
extern "C" {
/// Whether the page asked for elements.
/// @return 1 if so.
int affresco_elements_wanted(void);
/// Makes the page's view.
/// @param self What the page's calls give back.
void affresco_elements_open(void* self);
/// Takes the page's elements away.
void affresco_elements_close(void);
/// Gives the page a font.
/// @param name The name its styles give it.
/// @param bytes The font's file.
/// @param size How many bytes.
void affresco_elements_font(const char* name, const unsigned char* bytes, std::size_t size);
/// Shows a tree, or changes the one that is shown.
/// @param text JSON: html::encode()'s.
/// @param whole 1 for a tree.
void affresco_elements_show(const char* text, int whole);
/// Puts a text on the system's clipboard.
/// @param text The text, UTF-8.
void affresco_elements_copy(const char* text);
}

namespace affresco::html {

/// A window shown as the page's elements.
struct ShownPage {
	Window* window = nullptr;         ///< The window shown; nullptr before the first opens, and once it is closed.
	std::unique_ptr<View> view;       ///< Its page.
	std::uint64_t frames = 0;         ///< How many frames of the window the page has seen.
	bool touched = false;             ///< Something was done in the page since the last frame.
	std::size_t fonts = 0;            ///< How many of the page's fonts the browser has.
	std::string copied;               ///< The clipboard the page has seen.
	std::vector<std::uint8_t> pixels; ///< The picture the page asked for last.
	std::array<std::uint32_t, 3> picture{}; ///< Where they are, and its width and height.
	int next = 0;                           ///< The browser's number for the next call of frame().

	/// Nothing is shown yet.
	ShownPage() = default;
	/// Stops following the window.
	~ShownPage() {
		if(next != 0) emscripten_cancel_animation_frame(next);
	}
	ShownPage(const ShownPage&) = delete;            ///< The page knows its address.
	ShownPage& operator=(const ShownPage&) = delete; ///< The page knows its address.

	/// Shows a window, the first one opened: a browser's page is one.
	/// @param opened The window.
	void open(Window& opened);
	/// Asks the browser for a call of frame() before it draws again.
	void waitForFrame();
	/// Shows what changed since the last frame of the page.
	void frame();
	/// Gives the browser the fonts it hasn't yet.
	void giveFonts();
};

void ShownPage::giveFonts() {
	for(const std::vector<FontFace>& all = view->page().fonts; fonts < all.size(); ++fonts)
		affresco_elements_font(all[fonts].name.c_str(), all[fonts].bytes.data(), all[fonts].bytes.size());
}

void ShownPage::open(Window& opened) {
	if(window) return;
	window = &opened;
	view = std::make_unique<View>(opened);
	copied = opened.clipboardText();
	affresco_elements_open(this);
	static_cast<void>(view->changes());
	giveFonts();
	affresco_elements_show(encode(view->page().root).c_str(), 1);
	frames = opened.frameStatistics().frames;
	waitForFrame();
}

void ShownPage::waitForFrame() {
	next = emscripten_request_animation_frame(
	    [](double /*time*/, void* self) -> bool {
		    auto& page = *static_cast<ShownPage*>(self);
		    page.next = 0;
		    if(!page.window) return false;
		    page.waitForFrame();
		    page.frame();
		    return false;
	    },
	    this);
}

void ShownPage::frame() {
	if(!touched && window->frameStatistics().frames == frames) return;
	touched = false;
	const std::vector<Patch> patches = view->changes();
	frames = window->frameStatistics().frames;
	if(patches.empty()) return;
	giveFonts();
	affresco_elements_show(encode(patches).c_str(), 0);
}

ApplicationOptions applicationOptions() {
	ApplicationOptions options;
	options.drawn = affresco_elements_wanted() == 0;
	return options;
}

PageView::PageView(Application& application) {
	if(affresco_elements_wanted() == 0) return;
	shown_ = std::make_unique<ShownPage>();
	application.onWindowOpened.connect([shown = shown_.get()](Window& window) { shown->open(window); });
	application.onWindowClosed.connect([shown = shown_.get()](Window& window) {
		if(shown->window != &window) return;
		shown->window = nullptr; // the page stays as it was, and nothing in it does anything
		shown->view.reset();
	});
}

PageView::~PageView() {
	if(shown_) affresco_elements_close();
}

} // namespace affresco::html

extern "C" {

/// Called by the page: what the person did in it.
/// @param self What is shown.
/// @param text JSON: html::decodeInput()'s.
/// @return 1 when it reached something.
EMSCRIPTEN_KEEPALIVE int affresco_elements_input(affresco::html::ShownPage* self, const char* text) {
	if(!self->window) return 0;
	const std::optional<affresco::html::Input> input = affresco::html::decodeInput(text);
	if(!input) return 0;
	const bool reached = self->view->input(*input);
	self->touched = true;
	if(std::string now = self->window->clipboardText(); now != self->copied) {
		self->copied = std::move(now);
		affresco_elements_copy(self->copied.c_str()); // while the browser still sees the person's own press
	}
	return reached ? 1 : 0;
}

/// Called by the page: a picture it shows.
/// @param self What is shown.
/// @param id Bitmap::id().
/// @return Where its pixels are, its width and its height; nullptr when the page has none with the id.
EMSCRIPTEN_KEEPALIVE const std::uint32_t* affresco_elements_picture(affresco::html::ShownPage* self, double id) {
	if(!self->view) return nullptr;
	const auto& images = self->view->page().images;
	const auto found =
	    std::ranges::find_if(images, [id](const auto& image) { return static_cast<double>(image->id()) == id; });
	if(found == images.end()) return nullptr;
	const affresco::Bitmap& image = **found;
	self->pixels = affresco::html::straightPixels(image);
	self->picture = {static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(self->pixels.data())),
	                 static_cast<std::uint32_t>(image.width()), static_cast<std::uint32_t>(image.height())};
	return self->picture.data();
}
}
