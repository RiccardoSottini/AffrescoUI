/// @file
/// What affrescoui_launcher opens (Opened.hpp): an app, a bare screen, or the Launcher.

#include "Opened.hpp"
#include "Assets.hpp"

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <exception>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace host {

namespace {

/// Whether a screen file is the entry of the app in its folder (an app.json there that names it), so opening
/// the file opens the app. A damaged app.json counts, so that opening it says what is wrong.
/// @param file The file.
/// @return Whether it is.
bool isAppEntry(const std::filesystem::path& file) {
	const std::filesystem::path manifest = affresco::notation::namedDocument(file.parent_path(), "app");
	std::error_code error;
	if(!std::filesystem::is_regular_file(manifest, error)) return false;
	try {
		if(std::filesystem::file_size(manifest) > affresco::format::maxAppManifestBytes) return true;
		std::ifstream stream(manifest, std::ios::binary);
		const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
		const affresco::format::AppManifest app =
		    affresco::format::parseApp(affresco::notation::readDocument(text, manifest));
		return std::filesystem::equivalent(file.parent_path() / app.entry, file, error);
	} catch(const std::exception&) {
		return true;
	}
}

/// The name a bare screen file is known by: its name without ".screen.json", or its folder's for an index.
/// @param file The file.
/// @return The name.
std::string screenName(const std::filesystem::path& file) {
	std::string name = file.filename().string();
	if(name.ends_with(".screen.json") || name.ends_with(".screen.lisp"))
		name.resize(name.size() - std::string_view(".screen.json").size());
	else if(name.ends_with(".json") || name.ends_with(".lisp"))
		name.resize(name.size() - std::string_view(".json").size());
	return name == "index" ? std::filesystem::absolute(file).parent_path().filename().string() : name;
}

/// The name a person knows a bare screen by: its window's title, when it is plain text (no expression), else the
/// name of its file (screenName()). Its id stays the file's, so its data and decisions don't follow a new title.
/// @param document The screen.
/// @param file Its file.
/// @return The name.
std::string bareName(const affresco::json& document, const std::filesystem::path& file) {
	const affresco::json* title = nullptr;
	if(const auto window = document.find("window"); window != document.end() && window->is_object())
		if(const auto found = window->find("title"); found != window->end() && found->is_string()) title = &*found;
	if(title == nullptr) return screenName(file);
	const std::string& text = title->get_ref<const std::string&>();
	return text.empty() || text.contains("{{") ? screenName(file) : text;
}

/// Reads a bare screen file as fromString() does, keeping nothing on disk.
/// @param file The file.
/// @return The screen.
/// @throws affresco::ScreenError If it can't be read, or isn't a screen.
affresco::Screen bareScreen(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	if(!in)
		throw affresco::ScreenError("AffrescoUI screen: could not open " + std::filesystem::absolute(file).string());
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	return affresco::Screen::fromString(affresco::lisp::jsonText(text, file), file.parent_path());
}

/// The app the host opens when it is given none: the Launcher, its program, or its JSON version where that is all there
/// is.
/// @return Its folder.
std::filesystem::path launcherFolder() {
	const std::filesystem::path launcher = assetsDirectory() / "launcher";
	std::error_code error;
	return std::filesystem::is_directory(launcher / "lisp", error) ? launcher / "lisp" : launcher / "json";
}

} // namespace

Opened locate(const std::string& given, const std::string& client) {
	namespace fs = std::filesystem;
	fs::path path = given.empty() ? launcherFolder() : fs::path(given);
	if(affresco::notation::isNamedDocument(path, "app")) path = path.parent_path();
	Opened opened;
	std::error_code error;
	if(fs::is_directory(path, error)) path = affresco::Screen::clientOf(path, client);
	opened.app = fs::is_directory(path, error) || isAppEntry(path);
	opened.location = opened.app && !fs::is_directory(path, error) ? path.parent_path() : path;
	affresco::setLogSink([](affresco::LogLevel, std::string_view) {}); // the screen's findings show when it opens
	try {
		const affresco::Screen check =
		    opened.app ? affresco::Screen::fromApp(opened.location, {}) : bareScreen(path); // nothing kept on disk
		affresco::setLogSink({});
		const affresco::json document = affresco::json::parse(check.documentJson());
		opened.manifest =
		    opened.app ? *check.app()
			           : affresco::format::manifestOf(affresco::format::appId(screenName(path)),
			                                          bareName(document, path), path.filename().string(), document);
		opened.undeclared = affresco::format::undeclaredCapabilities(opened.manifest, document);
	} catch(...) {
		affresco::setLogSink({});
		throw;
	}
	opened.entry = opened.app ? opened.location / opened.manifest.entry : path;
	return opened;
}

} // namespace host
