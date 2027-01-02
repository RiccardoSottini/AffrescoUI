/// @file
/// format::UpdateFrame: the window-wide work before and after the walk over the panels.

#include "UpdateFrame.hpp"
#include "ViewEngine.hpp"
#include "Contributions.hpp"
#include "WindowContributions.hpp"
#include "PropertyValues.hpp"

#include "affresco/core/Assets.hpp"

#include <format>
#include <iterator>
#include <optional>
#include <utility>

namespace affresco::format {

namespace {

/// The ring a "window.focusRing" value gives: a colour, { "color", "width", "offset" }, true (the default
/// ring) or false (none).
/// @param engine The runtime, for the colours.
/// @param value The value.
/// @return The ring, or none.
/// @throws DocumentError If it is wrong.
std::optional<FocusRing> focusRingOf(const ViewEngine& engine, const json& value) {
	const std::string at = "window.focusRing";
	if(value.is_boolean() && !value.get<bool>()) return std::nullopt;
	if(!value.is_object()) return FocusRing{.color = engine.document.color(value, at)};
	FocusRing ring;
	for(const auto& [key, item] : value.items()) {
		if(key == "color") ring.color = engine.document.color(item, at + ".color");
		else if(key == "width") ring.width = pixels(item, at + ".width");
		else if(key == "offset") ring.offset = pixels(item, at + ".offset");
		else fail(std::format("{}.{}", at, key), "unknown property");
	}
	return ring;
}

/// Gives the window the ring of "window.focusRing" (a colour, { "color", "width", "offset" }, or false; the
/// default ring when it is left out), if it changed. Errors are reported, and leave the ring as it was.
/// @param engine The runtime, with a window.
void showFocusRing(ViewEngine& engine) {
	if(!engine.window) return;
	const json& document = engine.versions.document();
	std::optional<FocusRing> ring = FocusRing{}; // on unless the document says otherwise
	try {
		if(document.contains("window") && document["window"].is_object() && document["window"].contains("focusRing"))
			ring = focusRingOf(engine, document["window"]["focusRing"]);
	} catch(const DocumentError& error) {
		engine.report(error.what());
		return;
	}
	if(ring != engine.window->focusRing()) engine.window->setFocusRing(ring);
}

/// Gives the window the icon of "window.icon" (none when it is left out), if it changed: a file under the rules
/// of an image node's (decoded on the worker thread; one that can't be read shows none), or an asset.
/// @param engine The runtime, with a window.
/// @throws DocumentError If it isn't text, or names a file outside the allowed folders or an asset that isn't a
/// picture: the icon stays as it was.
void showIcon(ViewEngine& engine) {
	const json& document = engine.versions.document();
	const auto settings = document.find("window");
	json value = settings != document.end() && settings->is_object() ? settings->value("icon", json()) : json();
	if(value == engine.icon) return;
	const std::string at = "window.icon";
	if(value.is_null()) {
		engine.iconFile.cancel();
		engine.window->setIcon(nullptr);
	} else if(assetReference(value)) { // decoded once, by its bytes
		std::shared_ptr<const Bitmap> image = engine.looks.images().named(engine.looks.assetImage(value, at));
		engine.iconFile.cancel();
		engine.window->setIcon(std::move(image));
	} else {
		const std::filesystem::path file = engine.looks.imageFile(value, at);
		engine.iconFile = engine.looks.images().load(file, [&engine](const std::shared_ptr<const Bitmap>& image) {
			if(engine.window) engine.window->setIcon(image);
		});
	}
	engine.icon = std::move(value);
}

/// How strongly a morph's cause wins over another asked for before the same update: a revision over everything, the
/// appearance over the app's own changes, a lens chosen or a part dropped over navigation, navigation over the state.
/// @param cause The cause.
/// @return Its strength: higher wins.
int strength(MorphCause cause) noexcept {
	switch(cause) {
	case MorphCause::Revision:
		return 5;
	case MorphCause::Appearance:
		return 4;
	case MorphCause::Lens:
	case MorphCause::Form:
	case MorphCause::Drop: // a person's own drop, as a lens chosen
		return 3;
	case MorphCause::Navigation:
		return 2;
	case MorphCause::State:
		return 1;
	case MorphCause::Scrub: // the history film asks for its own (Morph::hold())
		break;
	}
	return 0;
}

} // namespace

UpdateFrame::UpdateFrame(ViewEngine& engine) : engine_(engine) {
	for(std::size_t i = 0; i < partCount; ++i) {
		PartReader& reader = parts_.at(i).emplace(*this, static_cast<Part>(i));
		reader.id = engine_.tracker.add(reader); // read nothing yet: the first update, of everything, evaluates it
	}
}

UpdateFrame::~UpdateFrame() {
	for(const std::optional<PartReader>& reader : parts_)
		if(reader) engine_.tracker.remove(reader->id);
}

void UpdateFrame::PartReader::update(const StateChanges& changes) {
	static_cast<void>(changes);
	if(part_ == Part::Theme || part_ == Part::Locale || part_ == Part::Icon) frame_.evaluate(part_);
	else due = true; // after the walk, as the panels are then
}

std::string UpdateFrame::PartReader::name() const {
	static constexpr std::array<const char*, partCount> names = {"theme",        "strings.locale", "window.icon",
	                                                             "window.title", "window.menuBar", "window.focusRing"};
	return names.at(static_cast<std::size_t>(part_));
}

void UpdateFrame::evaluate(Part part) {
	ReadSet reads;
	{
		const DocumentContext::ReadScope scope(engine_.document, &reads);
		switch(part) {
		case Part::Theme:
			if(engine_.document.updateTheme()) captureMorph(MorphCause::Appearance); // the panels follow in the walk
			break;
		case Part::Locale:
			if(engine_.document.updateLocale()) captureMorph(MorphCause::Appearance);
			break;
		case Part::Icon:
			showIcon(engine_);
			break; // a file outside the allowed folders refuses the revision
		case Part::Title:
			showWindowTitle(engine_);
			break;
		case Part::MenuBar:
			showMenuBar(engine_);
			break;
		case Part::FocusRing:
			showFocusRing(engine_);
			break;
		}
	}
	if(part == Part::Locale) reads.addPath(std::string(places::globals) + "/locale"); // the host's (setLocale())
	if(part == Part::FocusRing || part == Part::MenuBar)                              // its colours are the theme's
		reads.addPath(std::string(places::globals) + "/theme");
	if(const std::optional<PartReader>& reader = parts_.at(static_cast<std::size_t>(part)))
		engine_.tracker.setReads(reader->id, std::move(reads));
}

bool UpdateFrame::begin(StateChanges& changes) {
	captureMorph(std::exchange(pendingMorph_, std::nullopt)); // first: the panels still show the last layout
	Window& window = *engine_.window;
	DocumentContext& context = engine_.document;
	if(changes.all) context.globalsChanged(); // a revision, or what no place describes: everything is built again
	context.hostValues().updateStarted();

	// The screen an outlet shows: the first one, unless navigation chose another that still exists
	const std::string screen = context.screen();
	context.keepScreen(engine_.versions.document());
	if(context.screen() != screen) context.markGlobalChanged("screen");
	// What `window` holds, and what computed values that read it read
	std::string windowNow = std::format("{}x{}@{}{}{}{}{}{}", window.width(), window.height(), window.contentScale(),
	                                    window.colorScheme() == ColorScheme::Dark ? 'd' : 'l', window.nativeMenuBar(),
	                                    window.reducedMotion(), window.reducedTransparency(), window.capsLock());
	const SafeArea& safe = window.safeArea();
	std::format_to(std::back_inserter(windowNow), " {}{}{} {} {} {} {}", static_cast<int>(window.pointerDevice()),
	               static_cast<int>(window.device()), window.inBrowser() ? 'b' : '-', safe.top, safe.right, safe.bottom,
	               safe.left);
	bool resized = false;
	if(windowNow != window_) {
		resized = !window_.empty();
		if(resized) context.markGlobalChanged("window");
		window_ = std::move(windowNow);
	}
	const StateChanges marked = context.takeChanges(); // they belong to this update
	if(marked.all) changes.addAll();
	for(const std::string& place : marked.paths) changes.add(place);

	// Revisions can change the fonts: the default one is the window's
	if(const auto font = engine_.looks.findFont("default"); font && window.defaultFont() != font.get())
		window.setDefaultFont(font);
	return resized;
}

void UpdateFrame::checkPanels() {
	const UpdateStatistics& counters = engine_.reconciler.counters();
	const std::size_t records = engine_.reconciler.records().size();
	if(counters.panelsApplied == 0 && counters.panelsCreated == 0 && records == records_) return;
	records_ = records;
	DocumentContext& context = engine_.document;
	bool marked = false;
	if(context.hostValues().built("keybindings") && keysFingerprint(engine_) != keysBuiltFrom_) {
		context.markVariableChanged("keybindings");
		marked = true;
	}
	if(context.hostValues().built("context") && overlayShown(engine_) != overlayBuiltFrom_) {
		context.markVariableChanged("context");
		marked = true;
	}
	if(marked) engine_.reconciler.requestStateUpdate();
}

void UpdateFrame::end(const StateChanges& changes, bool full) {
	if(!engine_.handlersSuspended) engine_.watches.watch(engine_.window->root());
	for(const Part part : {Part::Title, Part::MenuBar, Part::FocusRing})
		if(std::optional<PartReader>& reader = parts_.at(static_cast<std::size_t>(part));
		   reader && std::exchange(reader->due, false))
			evaluate(part);
	checkPanels();
	engine_.lenses.afterUpdate(); // the items' keys, before the layout Morph compares
	followMorphTiming();
	built_ = true;
	lastAll_ = full || changes.all;
	lastChanges_ = changes.paths;
	engine_.owner.onUpdated();
}

void UpdateFrame::requestMorph(MorphCause cause) noexcept {
	if(!engine_.window || engine_.handlersSuspended) return; // a picture's preview flips, verify mode's full pass
	if(!pendingMorph_ || strength(cause) > strength(*pendingMorph_)) pendingMorph_ = cause;
}

void UpdateFrame::countMorphAll(bool before, bool after) noexcept {
	if(before && morphAllPanels_ != 0U) --morphAllPanels_;
	if(after) ++morphAllPanels_;
}

void UpdateFrame::captureMorph(std::optional<MorphCause> cause) {
	Window* window = engine_.window;
	if(!cause || !window || !built_ || engine_.handlersSuspended || !window->morph().enabled()) return;
	UpdateStatistics& counters = engine_.reconciler.counters();
	if(morphCaptured_) {
		// One capture until the change is laid out: a second notification in the same call (a proposal accepted
		// while it is previewed) keeps what the person saw. A theme that the change switched (a revision's, a state
		// step's) is found after its capture, and still cross-fades the window; a form switched by the size, after a
		// state change of a panel saying `morph: "all"`, still flies every part: the controller takes the cause, not
		// a picture.
		const bool ownOnly = *morphCaptured_ == MorphCause::State || *morphCaptured_ == MorphCause::Navigation;
		const bool widens = *cause == MorphCause::Appearance ? *morphCaptured_ != MorphCause::Appearance
		                                                     : ownOnly && strength(*cause) > strength(*morphCaptured_);
		if(!widens) return;
		window->morph().capture(*cause);
		morphCaptured_ = cause;
		counters.morphCause = cause;
		return;
	}
	window->morph().capture(*cause);
	morphCaptured_ = cause;
	engine_.scheduler.defer([this] { morphCaptured_.reset(); }); // the window runs its tasks before it lays out
	++counters.morphCaptures;
	counters.morphCause = cause;
}

void UpdateFrame::followMorphTiming() {
	const std::uint64_t looks = engine_.document.looks(); // the theme or the tokens changed
	// Off, it waits: the first update after Morph is turned on gives the timing, before the layout plans a morph
	if(!engine_.window || !engine_.window->morph().enabled() || looks == morphLooks_) return;
	morphLooks_ = looks;
	engine_.window->morph().setTiming(engine_.looks.morphTiming());
}

std::optional<std::span<const std::string>> UpdateFrame::lastChanges() const noexcept {
	if(lastAll_) return std::nullopt;
	return std::span<const std::string>(lastChanges_);
}

} // namespace affresco::format
