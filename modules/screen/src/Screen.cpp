/// @file
/// @brief affresco::Screen, the composition root: puts the format's rules, the repository, the runtime and the peers
/// together with the services, and adds includes, declared channels and the "persist" state file.

#include "ScreenFiles.hpp"
#include "ScreenImpl.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/format/Adapters.hpp"
#include "affresco/format/Migrate.hpp"
#include "affresco/format/Rules.hpp"
#include "affresco/format/Runtime.hpp"
#include "affresco/lisp/Document.hpp"
#include "affresco/notation/Notation.hpp"
#include "affresco/themes/Themes.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace affresco {

namespace {

/// @brief Reads an environment variable that holds a path.
/// @param name The variable's name, in ASCII.
/// @return Its value, or nothing if it is not set or empty.
std::optional<std::filesystem::path> environmentPath(std::string_view name) {
#ifdef _WIN32
	// Read in UTF-16: the ANSI code page can't hold every user name, and profile paths contain it.
	std::wstring wideName;
	for(const char letter : name) wideName.push_back(static_cast<wchar_t>(letter));
	wchar_t* value = nullptr;
	std::size_t length = 0;
	if(_wdupenv_s(&value, &length, wideName.c_str()) != 0 || !value) return std::nullopt;
	const std::unique_ptr<wchar_t, void (*)(void*)> freer(value, [](void* memory) { std::free(memory); });
#else
	const char* value = std::getenv(std::string(name).c_str());
	if(!value) return std::nullopt;
#endif
	if(*value == 0) return std::nullopt;
	return std::filesystem::path(value);
}

/// @brief The folder for application data of this platform, where screens' data is kept by default.
/// @return %APPDATA%\\affrescoui on Windows, ~/.affrescoui elsewhere (in the current folder without a home).
std::filesystem::path platformDataDirectory() {
#ifdef _WIN32
	return environmentPath("APPDATA").value_or(".") / "affrescoui";
#else
	return environmentPath("HOME").value_or(".") / ".affrescoui";
#endif
}

/// @brief The name of the folder a screen file is in; for a "json" or "lisp" folder, one notation of an example, the
/// example's.
/// @param screenFile The screen file, absolute or relative to the current folder.
/// @return The folder's name, or nothing if it has none (the root) or the path can't be made absolute.
std::optional<std::string> folderName(const std::filesystem::path& screenFile) {
	std::error_code error;
	const std::filesystem::path place = std::filesystem::absolute(screenFile, error).parent_path();
	std::string folder = place.filename().string();
	if(format::isNotationFolder(place)) folder = place.parent_path().filename().string();
	if(error || folder.empty()) return std::nullopt;
	return folder;
}

} // namespace

namespace detail {

/// @brief Where a screen file's data on disk is kept: its "persist" state and its history.
/// @param dataDirectory The data folder (Screen::defaultDataDirectory()).
/// @param screenFile The screen file.
/// @param suffix What is kept: ".state.json" or ".history".
/// @return In the data folder, the file's name without ".screen.json", then @p suffix: "habits.screen.json" gives
/// "habits.history". A folder's index screen is named after its folder: "flow/index.screen.json" gives "flow.history".
/// The name is the file's own while no other file has it (boundDataName(), recorded in "habits.location").
std::filesystem::path stateLocation(const std::filesystem::path& dataDirectory, const std::filesystem::path& screenFile,
                                    std::string_view suffix) {
	std::string name = screenFile.filename().string();
	for(const char* extension : {".json", ".lisp", ".screen"}) // either notation: the same name
		if(name.ends_with(extension)) name.resize(name.size() - std::string_view(extension).size());
	if(name == "index") name = folderName(screenFile).value_or(name);
	if(!dataDirectory.empty())
		name = boundDataName([&](const std::string& bound) { return dataDirectory / (bound + ".location"); }, name,
		                     screenFile);
	return dataDirectory / (name + std::string(suffix));
}

/// @brief The name a change set records as its template: the screen file's name, with its folder for an index screen
/// ("flow/index.screen.json"), whose own name says nothing.
/// @param screenFile The screen file.
/// @return The name.
std::string templateName(const std::filesystem::path& screenFile) {
	std::string file = screenFile.filename().string(); // not const: returned, it moves
	if(file != "index.screen.json" && file != "index.screen.lisp") return file;
	const std::optional<std::string> folder = folderName(screenFile);
	return folder ? *folder + "/" + file : file;
}

} // namespace detail

namespace {

/// @brief A screen converted from another format (SCREEN_FORMAT.md, "Other formats"): its warnings logged, and its
/// later updates (A2UI's) applied as revisions.
/// @param converted The conversion.
/// @param baseDirectory Where its files are.
/// @return The screen.
Screen fromConverted(const format::adapters::Converted& converted, std::filesystem::path baseDirectory) {
	for(const std::string& warning : converted.warnings)
		affresco::log(LogLevel::Warning, "AffrescoUI screen: " + warning);
	Screen screen = Screen::fromString(converted.screen.dump(), std::move(baseDirectory));
	for(const json& revision : converted.revisions) {
		std::string error;
		if(!screen.applyRevision(revision.dump(), &error))
			affresco::log(LogLevel::Warning, "AffrescoUI screen: an update left out: " + error);
	}
	return screen;
}

} // namespace

Screen::Screen(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Screen::Screen(Screen&&) noexcept = default;
Screen& Screen::operator=(Screen&&) noexcept = default;
Screen::~Screen() = default;

std::string detail::readAll(std::streambuf& in, std::size_t most) {
	std::size_t room = 4096; // a stream that can't say how long it is grows from here
	const std::streampos at = in.pubseekoff(0, std::ios::cur, std::ios::in);
	if(at != std::streampos(-1)) {
		const std::streampos end = in.pubseekoff(0, std::ios::end, std::ios::in);
		if(in.pubseekpos(at, std::ios::in) == std::streampos(-1)) return {}; // lost its place: nothing read
		if(end != std::streampos(-1) && end - at >= 0)
			room = static_cast<std::size_t>(end - at) + 1; // one more, to see that it ends there
	}
	std::string text(std::min(room, most), '\0');
	std::size_t length = 0;
	for(;;) {
		if(length == text.size()) {
			if(length == most) break;
			text.resize(length > most / 2 ? most : std::max<std::size_t>(length * 2, 4096));
		}
		const std::streamsize got = in.sgetn(text.data() + length, static_cast<std::streamsize>(text.size() - length));
		if(got <= 0) break;
		length += static_cast<std::size_t>(got);
	}
	text.resize(length);
	return text;
}

std::filesystem::path Screen::defaultDataDirectory() {
	return environmentPath("AFFRESCOUI_DATA_DIR").value_or(platformDataDirectory());
}

Screen Screen::fromFile(const std::filesystem::path& path) { return fromFile(path, defaultDataDirectory()); }

Screen Screen::fromFile(const std::filesystem::path& path, const std::filesystem::path& dataDirectory,
                        History history) {
	if(const std::filesystem::path manifest = appOf(path); !manifest.empty())
		return fromApp(manifest, dataDirectory, history); // as the host opens it: its models, seeds and data
	const std::ifstream file(path);
	if(!file) {
		throw ScreenError(
		    "AffrescoUI screen: could not open " + std::filesystem::absolute(path).string() +
		    " (relative paths start from the current folder: " + std::filesystem::current_path().string() + ")");
	}

	const std::string content = detail::readAll(*file.rdbuf());
	Screen screen = fromString(lisp::jsonText(content, path), path.parent_path()); // JSON, Lisp or a program
	screen.impl_->repairs.setTemplateName(detail::templateName(path));
	screen.impl_->entryFile = path.filename().string();
	// The history first: it sets the live state that the "persist" paths are then loaded into
	if(history == History::OnDisk) screen.setHistoryDirectory(detail::stateLocation(dataDirectory, path, ".history"));
	screen.setStateFile(detail::stateLocation(dataDirectory, path, ".state.json"));
	screen.setDataFile(
	    detail::stateLocation(dataDirectory, path, ".data.sqlite")); // after the state: they may import it
	screen.setUsageFile(detail::stateLocation(dataDirectory, path, ".usage.json"));
	return screen;
}

Screen Screen::fromString(std::string_view content, std::filesystem::path baseDirectory) {
	themes::install(); // the kits' components and tokens, before the document is checked against them
	json document;
	try {
		document = parseUntrusted(content); // a ScreenError if it nests too deeply
	} catch(const json::parse_error& error) {
		if(auto foreign = format::adapters::convertForeign(content)) // A2UI as JSON Lines
			return fromConverted(*foreign, std::move(baseDirectory));
		throw ScreenError(std::string("AffrescoUI screen: invalid JSON: ") + error.what());
	}
	if(format::adapters::detect(document) != format::adapters::SourceFormat::Screen)
		if(auto foreign = format::adapters::convertForeign(content))
			return fromConverted(*foreign, std::move(baseDirectory));
	bool migrated = !format::migrate(document).empty();
	detail::SourceMap sources;
	detail::resolveIncludes(document, baseDirectory, migrated, {}, 0, &sources);
	if(migrated) // one notice for the screen and its parts: they work as they are, in memory
		affresco::log(LogLevel::Info,
		              "AffrescoUI screen: written for format version 1, read as version 2 (`affrescoui migrate "
		              "--write <files>` rewrites the files)");
	Screen screen(std::make_unique<Impl>(std::move(document), std::move(baseDirectory)));
	screen.impl_->sources = std::move(sources);
	return screen;
}

/* Runtime */

void Screen::registerType(std::string name, Factory factory, std::vector<std::string> properties,
                          ApplyProperties apply) {
	format::Runtime::ApplyProperties forward;
	if(apply) forward = [apply = std::move(apply)](Panel& panel, const json& own) { apply(panel, own.dump()); };
	impl_->runtime.registerType(std::move(name), std::move(factory), std::move(properties), std::move(forward));
}

void Screen::registerSurface(std::string name, SurfaceFactory factory, SurfaceOptions options) {
	impl_->runtime.registerSurface(std::move(name), std::move(factory), options);
}

void Screen::setPlaceholderTypes(bool enabled) { impl_->runtime.setPlaceholderTypes(enabled); }

void Screen::allowFileDialogs(bool allowed) { impl_->runtime.allowFileDialogs(allowed); }

void Screen::allowOtherWindows(bool allowed) { impl_->runtime.allowOtherWindows(allowed); }

void Screen::setLocale(std::string tag) { impl_->runtime.setLocale(std::move(tag)); }

Window& Screen::createWindow(Application& app) {
	impl_->warnOfFindings();
	Window& window = impl_->runtime.createWindow(app);
	startChannels(app);
	return window;
}

std::filesystem::path Screen::defaultSocketDirectory() {
	if(auto directory = environmentPath("AFFRESCOUI_SOCKET_DIR")) return *std::move(directory);
#ifdef _WIN32
	// Inside the user's profile, which other users can't write to, so nobody else can make the folder first.
	if(auto local = environmentPath("LOCALAPPDATA")) return *std::move(local) / "affrescoui" / "sockets";
	return std::filesystem::temp_directory_path() / "affrescoui" / "sockets"; // per user too: %LOCALAPPDATA%\Temp
#else
	// In /tmp, so that socket paths stay within their limit of about 100 bytes. The uid keeps users apart, and the
	// examples refuse the folder if another user made it first (apps/shared/SocketDir.hpp).
	return std::filesystem::path("/tmp") / ("affrescoui-" + std::to_string(getuid()));
#endif
}

void Screen::setHistoryDirectory(const std::filesystem::path& directory) {
	const vcs::Repository::OpenedHistory opened = impl_->repository.openHistory(directory);
	if(!opened.setAside.empty())
		affresco::log(LogLevel::Warning, "AffrescoUI history: the screen file changed since " + directory.string() +
		                                     " was written: a new history starts there, and the old one is kept in " +
		                                     opened.setAside.string());
	if(!opened.memoryOnly.empty())
		affresco::log(LogLevel::Warning, "AffrescoUI history: " + directory.string() + ": " + opened.memoryOnly +
		                                     "; changes to this screen are kept in memory only");
}

void Screen::setStateFile(std::filesystem::path file) {
	impl_->stateFile = std::move(file);
	impl_->load();
}

void Screen::setUsageFile(std::filesystem::path file) { impl_->runtime.usage.setFile(std::move(file)); }

void Screen::setUsageEnabled(bool on) { impl_->runtime.usage.setEnabled(on); }

bool Screen::usageConsented() const { return impl_->runtime.usage.consented(); }

void Screen::giveUsageConsent() { impl_->runtime.usage.giveConsent(); }

std::string Screen::usageJson() {
	return impl_->runtime.usage.summary(impl_->repository.document(), format::Usage::now()).dump();
}

void Screen::clearUsage() { impl_->runtime.usage.clear(); }

std::string Screen::catalogJson() const { return impl_->runtime.catalog().dump(); }

json Screen::schema() const { return impl_->runtime.schema(); }

std::string Screen::referenceTables(std::string_view markdown) const {
	return impl_->runtime.referenceTables(markdown);
}

void Screen::onCall(std::string name, Call call) {
	impl_->runtime.onCall(std::move(name), [call = std::move(call)](const json& arguments) {
		const std::string result = call(arguments.dump());
		return result.empty() ? json() : json::parse(result);
	});
}

void Screen::onAsyncCall(std::string name, AsyncCall call) {
	impl_->runtime.onAsyncCall(std::move(name),
	                           [call = std::move(call)](const json& arguments, CallProgress& progress) {
		                           const std::string result = call(arguments.dump(), progress);
		                           return result.empty() ? json() : json::parse(result);
	                           });
}

void Screen::setExecutor(Executor* executor) noexcept {
	impl_->runtime.setExecutor(executor);
	impl_->services.setExecutor(executor);
	impl_->relay.set(executor);
}

services::ServiceRegistry& Screen::services() noexcept { return impl_->services; }

format::Features& Screen::features() noexcept { return impl_->features; }

net::Client& Screen::network() {
	Impl& impl = *impl_;
	if(!impl.network) {
		impl.network = std::make_unique<net::Client>(impl.relay);
		impl.runtime.setNetwork(impl.network.get());
		impl.signIn = std::make_unique<net::SignIn>(impl.relay, *impl.network);
		impl.runtime.setIdentity(impl.signIn.get());
	}
	return *impl.network;
}

void Screen::setSignInOptions(net::SignInOptions options) {
	Impl& impl = *impl_;
	static_cast<void>(network());
	impl.runtime.setIdentity(nullptr); // the old one is gone before the new one declares
	impl.signIn = std::make_unique<net::SignIn>(impl.relay, *impl.network, std::move(options));
	impl.runtime.setIdentity(impl.signIn.get());
}

void Screen::setModel(std::string name, std::shared_ptr<DataModel> model) {
	impl_->runtime.setModel(std::move(name), std::move(model));
}

void Screen::build(Window& window) {
	impl_->warnOfFindings();
	impl_->runtime.build(window);
}

Panel& Screen::instantiate(std::string_view name, Panel& parent) { return impl_->runtime.instantiate(name, parent); }

void Screen::onAction(std::string name, Action action) {
	impl_->rules.addNativeAction(name);
	impl_->runtime.onAction(std::move(name), std::move(action));
}

void Screen::onUnhandledAction(UnhandledAction fallback) { impl_->runtime.onUnhandledAction(std::move(fallback)); }

void Screen::runAction(std::string_view name, Panel& sender, std::string_view eventJson) {
	json event;
	try {
		event = json::parse(eventJson);
	} catch(const json::parse_error& error) {
		throw ScreenError(std::string("AffrescoUI screen: runAction: invalid event JSON: ") + error.what());
	}
	impl_->runtime.runHostAction(name, sender, event);
}

Panel* Screen::find(std::string_view id) noexcept { return impl_->runtime.find(id); }

Color Screen::color(std::string_view name) const { return impl_->runtime.color(name); }

Color Screen::resolveColor(std::string_view value) const {
	return impl_->runtime.resolveColor(json(std::string(value)));
}

std::shared_ptr<const Font> Screen::font(std::string_view name) const { return impl_->runtime.font(name); }

void Screen::setImage(const std::string& name, const std::shared_ptr<const Bitmap>& bitmap) {
	impl_->runtime.setImage(name, bitmap);
}

void Screen::setImage(const std::string& name, int width, int height, std::span<const std::uint8_t> rgba) {
	setImage(name, Bitmap::fromPixels(width, height, rgba, Bitmap::Limits{}));
}

void Screen::allowImageDirectory(const std::filesystem::path& directory) {
	impl_->runtime.allowImageDirectory(directory);
}

void Screen::waitForImages() { impl_->runtime.waitForImages(); }

Connection Screen::onEvent(std::function<void(const std::string&)> listener) {
	return impl_->events.connect(std::move(listener));
}

Connection Screen::onError(std::function<void(const std::string&)> listener) {
	return impl_->runtime.onError.connect(std::move(listener));
}

} // namespace affresco
