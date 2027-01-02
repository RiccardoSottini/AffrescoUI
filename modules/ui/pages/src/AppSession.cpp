/// @file
/// pages::AppSession: a screen in a window nobody draws.

#include "affresco/pages/AppSession.hpp"

#include <affresco/core/Log.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace affresco::pages {

namespace {

/// The sides a session lays out, at least and at most, in CSS pixels.
constexpr int leastSide = 200, mostSide = 4096;

/// Under this shorter side, a page used with the fingers is a phone's (affresco::DeviceKind).
constexpr int phoneSide = 600;

/// Opens the app for a visitor, or a person, of the web.
/// @param app The app.
/// @param data Where its data is; empty for in memory.
/// @return Its screen.
Screen open(const ServedApp& app, const std::filesystem::path& data) {
	// A person's own changes of the app would need their review, which a page doesn't offer: its history isn't kept
	Screen screen = Screen::fromApp(app.folder, data, Screen::History::InMemory);
	screen.allowFileDialogs(false);
	screen.allowOtherWindows(false);
	screen.allowChannels(false);
	screen.allowCommandRuns(false);
	screen.allowReview(false);
	for(const std::string& origin : app.network)
		if(const auto refused = screen.network().allow(origin))
			log(LogLevel::Warning, "affrescoui_server: " + origin + ": " + *refused);
	return screen;
}

/// What of an app keeps it from a browser (AppSession::keptBy()).
/// @param document The app's document.
/// @return It.
std::string_view keeperIn(const json& document) {
	const auto has = [](const json& in, const char* name) {
		const auto found = in.find(name);
		return found != in.end() && !found->empty();
	};
	for(const char* section : {"connections", "services", "channels"})
		if(has(document, section)) return section;
	const auto permissions = document.find("permissions");
	return permissions != document.end() && has(*permissions, "data") ? "permissions.data" : "";
}

} // namespace

Display bounded(Display display) noexcept {
	display.width = std::clamp(display.width, leastSide, mostSide);
	display.height = std::clamp(display.height, leastSide, mostSide);
	display.scale = std::isfinite(display.scale) ? std::clamp(display.scale, 0.5f, 4.0f) : 1.0f;
	return display;
}

void AppSession::Tasks::post(std::function<void()> task) {
	loop_.post([ran = ran_, task = std::move(task)] {
		*ran = true;
		task();
	});
}

bool AppSession::Tasks::take() noexcept { return std::exchange(*ran_, false); }

AppSession::AppSession(Application& application, Executor& loop, const ServedApp& app,
                       const std::filesystem::path& data, const Display& display, const std::string& language)
    : tasks_(loop), window_(&application.createWindow("", display.width, display.height), Closer{&application}),
      screen_(open(app, data)) {
	screen_.preferLocale(language);
	screen_.setExecutor(&tasks_);
	screen_.setWebOpener([this](const std::string& address) {
		if(!onOpen) return false;
		onOpen(address);
		return true;
	});
	window_->setInBrowser(true);
	show(display);
	const json document = json::parse(screen_.documentJson(), nullptr, false);
	personal_ = document.contains("models") || (document.contains("connections") && !app.network.empty());
	keptBy_ = keeperIn(document);
	const json settings = document.value("window", json::object());
	const auto title = settings.is_object() ? settings.find("title") : settings.end();
	const format::AppManifest* manifest = screen_.app();
	// A title the app computes replaces this as it is built
	window_->setTitle(title != settings.end() && title->is_string() ? title->get<std::string>()
	                                                                : (manifest ? manifest->name : std::string()));
	screen_.build(*window_);
	screen_.waitForImages();
	view_ = std::make_unique<html::View>(*window_);
	settle();
}

void AppSession::show(const Display& display) {
	display_ = bounded(display);
	const bool phone = std::min(display_.width, display_.height) < phoneSide;
	window_->setDevice(!display_.touch ? DeviceKind::Desktop : phone ? DeviceKind::Phone : DeviceKind::Tablet);
	window_->setPointerDevice(display_.touch ? InputDevice::Touch : InputDevice::Mouse);
	// Still, whatever the person's setting: a movement would be sent as a page for each of its frames
	window_->routeDisplay({.scale = display_.scale,
	                       .colorScheme = display_.dark ? ColorScheme::Dark : ColorScheme::Light,
	                       .reducedMotion = true,
	                       .reducedTransparency = display_.contrast});
	if(window_->width() != display_.width || window_->height() != display_.height)
		window_->setSize(display_.width, display_.height);
	touched_ = true;
}

bool AppSession::input(const html::Input& input) {
	touched_ = true;
	return view_->input(input);
}

bool AppSession::pending() const {
	const std::optional<double> next = due();
	return touched_ || tasks_.ran() || (next && *next <= 0.0);
}

bool AppSession::settle() {
	constexpr int mostTurns = 4; // what a layout defers runs at once; an app that always defers waits for the next turn
	for(int turn = 0; turn < mostTurns; ++turn) {
		touched_ = false;
		static_cast<void>(tasks_.take());
		const std::uint64_t before = window_->frameStatistics().frames;
		window_->render();
		if(window_->frameStatistics().frames == before) break;
	}
	const std::uint64_t seen = std::exchange(frames_, window_->frameStatistics().frames);
	return seen != frames_;
}

} // namespace affresco::pages
