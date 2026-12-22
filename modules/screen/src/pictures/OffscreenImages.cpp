/// @file
/// detail::OffscreenImages: pictures of a screen, drawn offscreen by its window.

#include "pictures/OffscreenImages.hpp"
#include "Png.hpp"
#include "ScratchFolder.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace affresco::detail {

namespace {

/// Lays a window out at another width while a picture is drawn, then at its own size again, whatever happens.
class LayoutWidth {
public:
	/// Lays the window out at the width.
	/// @param window The window.
	/// @param width In window units; 0 keeps the window's.
	LayoutWidth(Window& window, int width) : window_(window), width_(window.width()), height_(window.height()) {
		if(width > 0) window_.setLayoutSize(width, height_);
	}
	LayoutWidth(const LayoutWidth&) = delete;
	LayoutWidth& operator=(const LayoutWidth&) = delete;
	LayoutWidth(LayoutWidth&&) = delete;
	LayoutWidth& operator=(LayoutWidth&&) = delete;
	/// Lays the window out at its own size again.
	~LayoutWidth() { window_.setLayoutSize(width_, height_); }

private:
	Window& window_; ///< The window.
	int width_;      ///< Its own width.
	int height_;     ///< Its own height.
};

/// Shows the form a picture asks for while it is drawn, the person's pin aside, then theirs again, whatever happens.
class FormPicture {
public:
	/// Starts the picture's form (format::Runtime::beginFormPicture()).
	/// @param runtime The runtime.
	/// @param form "auto" or empty for the one the size picks, "full" for the root, or a form's name.
	FormPicture(format::Runtime& runtime, const std::string& form)
	    : runtime_(runtime), started_(runtime.beginFormPicture(form)) {}
	FormPicture(const FormPicture&) = delete;
	FormPicture& operator=(const FormPicture&) = delete;
	FormPicture(FormPicture&&) = delete;
	FormPicture& operator=(FormPicture&&) = delete;
	/// Lets the person's form be shown again.
	~FormPicture() {
		if(started_) runtime_.endFormPicture();
	}
	/// Whether the form exists (else nothing changed).
	/// @return true if started.
	[[nodiscard]] bool started() const { return started_; }

private:
	format::Runtime& runtime_; ///< The runtime.
	bool started_;             ///< See started().
};

/// Shows only the ink a picture asks for while it is drawn (Window::showInk()): none, or a drawing's. The ink the
/// window showed before (a preview's, Window::shownInk()) is the person's view, never a peer's, so it is hidden for the
/// picture and shown again after, whatever happens.
class InkPicture {
public:
	/// Shows the ink, if there is any, in place of the ink shown before.
	/// @param window The window.
	/// @param ink The ink, as SVG path data in window units; empty for none.
	InkPicture(Window& window, const std::string& ink)
	    : window_(window), before_(window.shownInk()), beforeColor_(window.shownInkColor()) {
		if(!ink.empty()) window_.showInk(ink, SketchOptions{}.color);
		else window_.hideInk();
	}
	InkPicture(const InkPicture&) = delete;
	InkPicture& operator=(const InkPicture&) = delete;
	InkPicture(InkPicture&&) = delete;
	InkPicture& operator=(InkPicture&&) = delete;
	/// Shows again the ink shown before, or none.
	// NOLINTNEXTLINE(bugprone-exception-escape): showInk() throws only if memory runs out
	~InkPicture() {
		if(before_.empty()) window_.hideInk();
		else if(before_ != window_.shownInk()) window_.showInk(before_, beforeColor_);
	}

private:
	Window& window_;     ///< The window.
	std::string before_; ///< The ink shown before, or empty.
	Color beforeColor_;  ///< Its colour.
};

/// A drawing the engine keeps, by its pick id: among the person's picks (format::Runtime::picks()), else among the
/// drawings the open proposals answer (format::Runtime::sketchFor()).
/// @param runtime The runtime.
/// @param versions The document, for its open proposals.
/// @param id The drawing's pick id.
/// @return Its ink (SVG path data); std::nullopt if no drawing kept has that id, or it has no ink.
std::optional<std::string> keptInk(const format::Runtime& runtime, const VersionControl& versions,
                                   const std::string& id) {
	const auto inkOf = [&id](const json& record) -> std::optional<std::string> {
		if(!record.is_object() || record.value("kind", json()) != "sketch" || record.value("id", json()) != id)
			return std::nullopt;
		const auto ink = record.find("ink");
		if(ink == record.end() || !ink->is_string() || ink->get_ref<const std::string&>().empty()) return std::nullopt;
		return ink->get<std::string>();
	};
	const json picks = runtime.picks();
	for(const json& record : picks)
		if(std::optional<std::string> ink = inkOf(record)) return ink;
	for(const ProposalInfo& proposal : versions.proposals())
		if(const std::optional<json> record = runtime.sketchFor(proposal.id))
			if(std::optional<std::string> ink = inkOf(*record)) return ink;
	return std::nullopt;
}

} // namespace

/// Shows what was shown before a picture, draws the person's view of the layers and lenses again, then lets the
/// runtime run handlers again: when the picture is drawn, or when drawing it fails or throws.
class OffscreenImages::PutBack {
public:
	/// Remembers what the person sees.
	/// @param owner Whose state to put back.
	/// @param previewed The proposal previewed now, if any.
	/// @param past The past commit of main shown now (VersionControl::previewCommit()), if any.
	PutBack(OffscreenImages& owner, std::optional<int> previewed, std::optional<std::string> past)
	    : images(owner), shown(previewed), commit(std::move(past)) {}
	PutBack(const PutBack&) = delete;
	PutBack& operator=(const PutBack&) = delete;
	PutBack(PutBack&&) = delete;
	PutBack& operator=(PutBack&&) = delete;
	/// Shows what was shown before, the person's view of the layers and lenses, then lets the runtime run handlers
	/// again. Never throws:
	/// an exception leaving a destructor ends the program.
	~PutBack() {
		try {
			showAgain();
		} catch(...) { // no memory even for the message
			log(LogLevel::Error, "AffrescoUI screen: render: could not put the screen back");
		}
		try {
			if(unlensed) images.runtime_.setLayersDrawn(true); // under the lenses: they are put on what it builds
		} catch(...) { // e.g. the view failing to build again: the person's view is kept all the same
			log(LogLevel::Error, "AffrescoUI screen: render: could not draw the view of the layers again");
		}
		try {
			if(unlensed) images.runtime_.setLensesDrawn(true);
		} catch(...) { // e.g. a lens failing to build again: the person's choices are kept all the same
			log(LogLevel::Error, "AffrescoUI screen: render: could not draw the lenses again");
		}
		images.runtime_.setHandlersSuspended(false);
		images.rendering_ = false;
	}

	OffscreenImages& images;           ///< Whose state to put back.
	std::optional<int> shown;          ///< The proposal previewed before, if any.
	std::optional<std::string> commit; ///< The past commit shown before, if any: a picture shows main instead.
	bool switched = false;             ///< Whether something else was shown.
	bool unlensed = false;             ///< Whether the lenses and the view of the layers were left out (unlens()).

	/// Suspends the handlers and leaves the person's lenses and view of the layers out: agents see the app as
	/// written, and FormPicture shows the form the size picks, never a person's own view of it (SCREEN_FORMAT.md,
	/// "Lenses" and "Forms"). Before a proposal is shown, so it drops no lens the person chose.
	void unlens() {
		images.rendering_ = true;
		images.runtime_.setHandlersSuspended(true); // until the screen is put back
		unlensed = true;                            // before: put back even if leaving them out throws
		images.runtime_.setLensesDrawn(false);      // the form: FormPicture, around the drawing
		images.runtime_.setLayersDrawn(false);      // main's head, as agents read it
	}

private:
	/// Shows the proposal or the past commit that was shown before, or main, and logs what fails.
	void showAgain() const {
		if(!switched) return;
		try {
			if(commit) {
				if(!images.versions_.previewCommit(*commit))
					log(LogLevel::Warning, "AffrescoUI screen: render: could not show the past version again");
			} else if(const std::optional<std::string> error = images.show(shown))
				log(LogLevel::Warning, "AffrescoUI screen: render: could not show the preview again: " + *error);
		} catch(const std::exception& failure) { // e.g. main's screen failing to rebuild
			log(LogLevel::Error,
			    std::string("AffrescoUI screen: render: could not put the screen back: ") + failure.what());
		}
	}
};

std::optional<std::string> OffscreenImages::render(const ImageRequest& request, Image& image) {
	if(!runtime_.window()) return "AffrescoUI screen: render: the screen has no window yet";
	if(rendering_) return "AffrescoUI screen: render: already drawing a picture";
	// Checked before switching: putting the person's preview back would reset what they changed in it
	if(request.proposal && std::ranges::none_of(versions_.proposals(), [&](const ProposalInfo& proposal) {
		   return proposal.id == *request.proposal;
	   }))
		return "AffrescoUI screen: no proposal " + std::to_string(*request.proposal);
	// The drawing too, and its ink is copied: the picture changes what the person sees, and the table with it
	std::string ink;
	if(!request.sketch.empty()) {
		std::optional<std::string> kept = keptInk(runtime_, versions_, request.sketch);
		if(!kept) return "AffrescoUI screen: render: no drawing kept with that pick id";
		ink = std::move(*kept);
	}

	// What main deferred runs now, on main: once the proposal is shown, it would run there and be lost with it
	runtime_.window()->runDeferredTasks();

	// Show what was asked for, then put back what the person sees, whatever happens in between
	PutBack putBack{*this, versions_.previewing(), versions_.previewedCommit()};

	putBack.unlens();
	if(request.proposal != putBack.shown || putBack.commit) { // a past version the person shows is theirs alone
		putBack.switched = true;
		if(const std::optional<std::string> error = show(request.proposal)) return error;
	}
	// Both after putBack, so put back before it: the size first, then the person's form
	const FormPicture form{runtime_, request.form};
	if(!form.started()) return "AffrescoUI screen: render: no form '" + request.form + "'";
	const LayoutWidth layout{*runtime_.window(), request.width};
	const InkPicture drawing{*runtime_.window(), ink}; // over the app, as the person drew it
	return draw(request.scale, image);
}

std::optional<std::string> OffscreenImages::drawShown(int scale, RgbImage& pixels) {
	if(!runtime_.window()) return "AffrescoUI screen: render: the screen has no window yet";
	if(rendering_) return "AffrescoUI screen: render: already drawing a picture";
	PutBack putBack{*this, std::nullopt, std::nullopt}; // nothing else is shown: the lenses are put back
	putBack.unlens();                                   // the picture changes nothing a peer hears of
	return drawPixels(scale, pixels);
}

std::optional<std::string> OffscreenImages::show(std::optional<int> proposal) {
	if(proposal) return versions_.preview(*proposal);
	versions_.endPreview();
	return std::nullopt;
}

std::optional<std::string> OffscreenImages::draw(int scale, Image& image) const {
	RgbImage pixels;
	if(std::optional<std::string> error = drawPixels(scale, pixels)) return error;
	image.png = encodePng(pixels.width, pixels.height, pixels.rgb);
	image.width = pixels.width;
	image.height = pixels.height;
	return std::nullopt;
}

std::optional<std::string> OffscreenImages::drawPixels(int scale, RgbImage& pixels) const {
	// saveScreenshot writes a file: the same path the rendering check takes, in a folder of our own
	const ScratchFolder folder;
	if(folder.path().empty()) return "AffrescoUI screen: render: could not create a temporary folder";
	const std::filesystem::path file = folder.path() / "screen.ppm";
	runtime_.waitForImages();                      // a picture shows every image, not those decoded so far
	inspector_.setVisible(false);                  // a picture shows the screen, not the overlay
	runtime_.window()->setPickLayerVisible(false); // nor a pick in progress
	// The settled app, even while a morph runs: the person's screen keeps animating, the picture shows the result
	const bool drawn = runtime_.window()->saveScreenshot(file, static_cast<float>(scale), false);
	runtime_.window()->setPickLayerVisible(true);
	inspector_.setVisible(true);
	if(!drawn) return "AffrescoUI screen: render: could not draw the screen";

	std::optional<RgbImage> read = readPpm(file);
	if(!read) return "AffrescoUI screen: render: could not read the drawn screen back";
	pixels = std::move(*read);
	return std::nullopt;
}

std::optional<std::string> OffscreenImages::drawBoth(int proposal, int scale, Comparison& drawn) {
	if(!runtime_.window()) return "AffrescoUI screen: evidence: the screen has no window yet";
	if(rendering_) return "AffrescoUI screen: evidence: already drawing a picture";
	runtime_.window()->runDeferredTasks(); // as render(): main's tasks run on main
	PutBack putBack{*this, versions_.previewing(), versions_.previewedCommit()};
	putBack.unlens();
	putBack.switched = true;
	if(std::optional<std::string> error = show(std::nullopt)) return error;
	if(std::optional<std::string> error = drawPixels(scale, drawn.before)) return error;
	drawn.main = versions_.document();
	if(std::optional<std::string> error = show(proposal)) return error;
	drawn.document = versions_.document().dump(); // while previewed, the document is the proposal's
	return drawPixels(scale, drawn.after);
}

} // namespace affresco::detail
