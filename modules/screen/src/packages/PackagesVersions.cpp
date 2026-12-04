/// @file
/// @brief The work of the `packages` service's methods (PackagesService.hpp): an app's version exported as a package,
/// a package inspected or installed as a new app, an app's data set aside. Each runs on the service's worker thread.

#include "ScratchFolder.hpp"
#include "affresco/Screen.hpp"
#include "affresco/data/Store.hpp"
#include "affresco/format/App.hpp"
#include "affresco/format/Package.hpp"
#include "affresco/format/PackageFiles.hpp"
#include "affresco/format/PackageInstall.hpp"
#include "affresco/lisp/Document.hpp"
#include "affresco/notation/Notation.hpp"
#include "packages/PackagesService.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#ifndef AFFRESCOUI_VERSION
/// @brief The library's version, empty unless the build sets it (modules/screen/CMakeLists.txt).
#define AFFRESCOUI_VERSION ""
#endif

namespace affresco::detail {

namespace {

namespace fs = std::filesystem;

/// @brief Whether a text is an app's id, and so a folder name with no path in it: [a-z0-9-], 1 to 64, no '-' at
/// either end.
/// @param text The text.
/// @return Whether it is.
bool isAppId(std::string_view text) {
	if(text.empty() || text.size() > maxShortText || text.front() == '-' || text.back() == '-') return false;
	return std::ranges::all_of(text,
	                           [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

/// @brief Reads a whole file, at most some bytes.
/// @param file The file.
/// @param most The most it may hold.
/// @return Its bytes, or std::nullopt if it can't be read or is larger.
std::optional<std::string> readSmall(const fs::path& file, std::size_t most) {
	std::error_code error;
	const std::uintmax_t size = fs::file_size(file, error);
	if(error || size > most) return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	std::string text(static_cast<std::size_t>(size), '\0');
	if(!in.read(text.data(), static_cast<std::streamsize>(text.size()))) return std::nullopt;
	return text;
}

/// @brief Writes a whole file.
/// @param file The file.
/// @param text What it holds.
/// @throws PackagesFailure If it can't be written.
void writeWhole(const fs::path& file, const std::string& text) {
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	if(!(out << text) || !out.flush()) throw PackagesFailure("failed", "a file of the new app can't be written");
}

/// @brief An app in a root: the folder of its manifest.
struct FoundApp {
	std::string root = {};  ///< The root's name.
	fs::path top = {};      ///< `<root>/<folder>`.
	std::string sub = {};   ///< Where its manifest is in it: "", "json" or "lisp".
	fs::path manifest = {}; ///< Its app.json or app.lisp.
	std::string id = {};    ///< The id its manifest gives.
};

/// @brief The app a folder of a root holds: its own app.json or app.lisp, else a json or a lisp folder's (an example
/// written in both notations, or a copy of one).
/// @param root The root's name.
/// @param top The folder.
/// @return It, or std::nullopt if the folder holds none whose manifest reads.
std::optional<FoundApp> appIn(const std::string& root, const fs::path& top) {
	static const std::array<std::pair<std::string_view, std::string_view>, 4> places = {
	    {{"", "app.json"}, {"", "app.lisp"}, {"json", "app.json"}, {"lisp", "app.lisp"}}};
	for(const auto& [sub, name] : places) {
		const fs::path manifest = (sub.empty() ? top : top / sub) / name;
		std::error_code error;
		if(!fs::is_regular_file(fs::symlink_status(manifest, error))) continue;
		const std::optional<std::string> text = readSmall(manifest, format::maxAppManifestBytes);
		if(!text) continue;
		try {
			const format::AppManifest app = format::parseApp(notation::readDocument(*text, manifest));
			return FoundApp{root, top, std::string(sub), manifest, app.id};
		} catch(const std::exception&) {
			continue; // not an app: another place may be
		}
	}
	return std::nullopt;
}

/// @brief The apps of every granted root whose manifest gives an id, in the roots' order.
/// @param grant The grant.
/// @param id The id.
/// @return Them.
std::vector<FoundApp> appsWithId(const PackagesGrant& grant, std::string_view id) {
	std::vector<FoundApp> found;
	for(const auto& [name, root] : grant.roots) {
		std::error_code error;
		for(fs::directory_iterator entry(root, error), end; !error && entry != end; entry.increment(error)) {
			const std::string folder = entry->path().filename().string();
			if(folder.starts_with('.') || !entry->is_directory(error) || entry->is_symlink(error)) continue;
			if(std::optional<FoundApp> app = appIn(name, entry->path()); app && app->id == id)
				found.push_back(*std::move(app));
		}
	}
	return found;
}

/// @brief The tree of an app's document as it is now, as a package of its changes names its base: the app opened
/// with nothing kept.
/// @param app The app.
/// @return Its tree, or "" if it doesn't open.
std::string treeOf(const FoundApp& app) {
	try {
		const Screen screen = Screen::fromApp(app.manifest, {}, Screen::History::InMemory);
		format::PackageOptions options;
		options.engine = AFFRESCOUI_VERSION;
		return screen.exportPackage(options).base.tree;
	} catch(const std::exception&) {
		return {};
	}
}

/// @brief The copy of a package's base app the granted roots hold: the one whose document is exactly its base, else
/// one in the package's notation, else the first.
/// @param grant The grant.
/// @param package The package.
/// @return It, or std::nullopt if no root holds the app.
std::optional<FoundApp> baseCopy(const PackagesGrant& grant, const format::Package& package) {
	const std::vector<FoundApp> found = appsWithId(grant, package.base.app);
	for(const FoundApp& app : found)
		if(treeOf(app) == package.base.tree) return app;
	const std::string extension = package.base.notation == "lisp" ? ".lisp" : ".json";
	for(const FoundApp& app : found)
		if(app.manifest.extension() == extension) return app;
	if(found.empty()) return std::nullopt;
	return found.front();
}

/// @brief A granted root's folder.
/// @param grant The grant.
/// @param name The root's name.
/// @return It.
/// @throws PackagesFailure If no root has that name.
const fs::path& rootNamed(const PackagesGrant& grant, const std::string& name) {
	const auto found = grant.roots.find(name);
	if(found == grant.roots.end()) throw PackagesFailure("invalid", "root: no root is named \"" + name + "\"");
	return found->second;
}

/// @brief The trusted publishers the person keeps in the data folder (none without one).
/// @param grant The grant.
/// @return readTrustedPublishers().
json trustedPublishers(const PackagesGrant& grant) {
	if(grant.dataDirectory.empty()) return json::object();
	try {
		return format::readTrustedPublishers(grant.dataDirectory / "publishers.json");
	} catch(const std::exception&) {
		return json::object(); // a damaged file trusts nobody
	}
}

/// @brief The text of the package a call names: the one it gives, or a catalogue's entry (PackagesCatalogue.cpp).
/// @param grant What the service may touch.
/// @param with The arguments: `package`, or `catalogue` and `release`.
/// @return Its text.
/// @throws PackagesFailure If it names neither, or the entry is refused or is a feature.
std::string packageText(const PackagesGrant& grant, const json& with) {
	if(with.contains("package") == with.contains("catalogue"))
		throw PackagesFailure("invalid", "package: expected a package or a catalogue's entry, one of the two");
	if(with.contains("package")) return with.at("package").dump();
	CatalogueEntry entry = catalogueEntry(grant, with);
	if(entry.feature)
		throw PackagesFailure("refused", "catalogue: a feature is added from inside an app, which binds what it needs");
	return std::move(entry.text);
}

/// @brief A package from a call's arguments, its own limits applied before it is read.
/// @param grant What the service may touch.
/// @param with The arguments: `package`, or `catalogue` and `release`.
/// @param text Receives its text.
/// @return It.
/// @throws PackagesFailure If it is too large or isn't a package.
format::Package packageOf(const PackagesGrant& grant, const json& with, std::string& text) {
	text = packageText(grant, with);
	if(text.size() > format::maxPackageBytes)
		throw PackagesFailure("tooLarge",
		                      "package: larger than " + std::to_string(format::maxPackageBytes >> 20U) + " MiB");
	try {
		return format::readPackage(text);
	} catch(const std::exception& error) {
		throw PackagesFailure("invalid", std::string("package: not one AffrescoUI can install: ") + error.what());
	}
}

/// @brief Gives a new app's manifest its name, and a JSON entry's window its title, as the Launcher's copies have:
/// every other byte of a program's app.lisp as it was. Its id stays the package's app's, so the package applies.
/// @param manifest Its app.json or app.lisp.
/// @param name The name.
/// @throws PackagesFailure If it can't be read or written.
void giveName(const fs::path& manifest, const std::string& name) {
	const std::optional<std::string> text = readSmall(manifest, format::maxAppManifestBytes);
	if(!text) throw PackagesFailure("failed", "the new app's manifest can't be read");
	format::AppManifest app;
	try {
		app = format::parseApp(notation::readDocument(*text, manifest));
		if(manifest.extension() == ".lisp") {
			const std::array<std::string, 1> keyword = {"name"};
			writeWhole(manifest, lisp::withKeyword(*text, keyword, lisp::keywordValueText(name)).value_or(*text));
		} else {
			json value = json::parse(*text);
			value["name"] = name;
			writeWhole(manifest, value.dump(1, '\t') + "\n");
		}
	} catch(const PackagesFailure&) {
		throw;
	} catch(const std::exception& error) {
		throw PackagesFailure("failed", std::string("the new app's manifest: ") + error.what());
	}
	const fs::path entry = manifest.parent_path() / app.entry;
	if(entry.extension() != ".json" || !format::insideApp(app.entry)) return;
	const std::optional<std::string> screen = readSmall(entry, format::maxPackageBytes);
	if(!screen) return;
	json document = json::parse(*screen, nullptr, false);
	if(!document.is_object() || !document.contains("window") || !document["window"].is_object() ||
	   !document["window"].value("title", json()).is_string())
		return;
	document["window"]["title"] = name;
	writeWhole(entry, document.dump(1, '\t') + "\n");
}

/// @brief Removes a folder it made when an install doesn't finish.
class MadeFolder {
public:
	/// @brief Makes the folder.
	/// @param folder It: it must not exist.
	/// @param id Its name, for errors.
	/// @param root Its root's name, for errors.
	/// @throws PackagesFailure If it exists, or can't be made.
	MadeFolder(fs::path folder, const std::string& id, const std::string& root) : folder_(std::move(folder)) {
		std::error_code error;
		const fs::file_status status = fs::symlink_status(folder_, error);
		if(fs::exists(status) || !fs::create_directory(folder_, error))
			throw PackagesFailure("exists", root + ":" + id + " is there already: choose another name");
	}
	/// @brief Removes the folder, unless kept.
	~MadeFolder() {
		std::error_code error;
		if(!kept_) fs::remove_all(folder_, error);
	}
	MadeFolder(const MadeFolder&) = delete;
	MadeFolder& operator=(const MadeFolder&) = delete;
	MadeFolder(MadeFolder&&) = delete;
	MadeFolder& operator=(MadeFolder&&) = delete;
	/// @brief Keeps the folder: the install finished.
	void keep() noexcept { kept_ = true; }

private:
	fs::path folder_;   ///< See the constructor.
	bool kept_ = false; ///< See keep().
};

/// @brief The options of an `export` call.
/// @param with Its arguments.
/// @return Them.
format::PackageOptions exportOptions(const json& with) {
	format::PackageOptions options;
	options.kind = with.value("whole", false) ? format::PackageKind::App : format::PackageKind::Changes;
	options.name = with.value("name", std::string());
	options.release = with.value("release", std::string("1.0.0"));
	options.description = with.value("description", std::string());
	options.author = with.value("author", std::string());
	options.engine = AFFRESCOUI_VERSION;
	return options;
}

/// @brief The package an `export` call makes: its changes where another root has the app they were made on, else
/// the whole app.
/// @param grant What the service may touch.
/// @param screen The app, opened with its history.
/// @param app Where it is.
/// @param options The call's options: its kind becomes App when the changes have no base elsewhere.
/// @return It.
/// @throws PackagesFailure If it can't be made.
format::Package exportedPackage(const PackagesGrant& grant, const Screen& screen, const FoundApp& app,
                                format::PackageOptions& options) {
	try {
		format::Package package = screen.exportPackage(options);
		if(options.kind != format::PackageKind::Changes) return package;
		const std::vector<FoundApp> others = appsWithId(grant, app.id);
		const bool based = std::ranges::any_of(others, [&](const FoundApp& other) {
			return other.root != app.root && treeOf(other) == package.base.tree;
		});
		if(based) return package;
		options.kind = format::PackageKind::App;
		return screen.exportPackage(options);
	} catch(const std::exception& error) {
		throw PackagesFailure("invalid", error.what());
	}
}

/// @brief Refuses a package that holds one of the person's folders (format::scrubProblems()).
/// @param grant What the service may touch: its folders are private.
/// @param package The package.
/// @param app The app it was made from: its folder is private too.
/// @throws PackagesFailure If it holds one, each named the screen's way.
void refuseUnscrubbed(const PackagesGrant& grant, const format::Package& package, const FoundApp& app) {
	const PlaceNames names(grant);
	std::vector<std::string> privates = names.privateTexts();
	std::error_code error;
	privates.push_back(fs::weakly_canonical(app.manifest.parent_path(), error).string());
	const auto problems = format::scrubProblems(package, privates);
	if(problems.empty()) return;
	std::string why = "the version holds what must never be shared:";
	for(const std::string& problem : problems) why += " " + names(problem) + ";";
	why.pop_back();
	throw PackagesFailure("refused", why);
}

/// @brief The app an `export` call names.
/// @param grant What the service may touch.
/// @param with The call's arguments: `root` and `app`.
/// @return It.
/// @throws PackagesFailure If the root isn't granted, or the folder isn't an app's.
FoundApp exportedApp(const PackagesGrant& grant, const json& with) {
	const std::string rootName = with.at("root").get<std::string>(), folder = with.at("app").get<std::string>();
	const fs::path& root = rootNamed(grant, rootName);
	if(!isAppId(folder)) throw PackagesFailure("invalid", "app: expected the name of an app's folder, not a path");
	std::error_code error;
	std::optional<FoundApp> app; // a folder that is a link is no app of the root's, as the roots' listing has it
	if(!fs::is_symlink(root / folder, error)) app = appIn(rootName, root / folder);
	if(!app) throw PackagesFailure("notFound", rootName + ":" + folder + " isn't an app: it has no app.json");
	return *std::move(app);
}

} // namespace

json exportVersion(const PackagesGrant& grant, const json& with, const std::stop_token& stop) {
	const FoundApp app = exportedApp(grant, with);
	const ScratchFolder data;
	if(data.path().empty()) throw PackagesFailure("failed", "no temporary folder to read the app's history in");
	if(!grant.dataDirectory.empty()) copyData(grant.dataDirectory, app.id, data.path());
	if(stop.stop_requested()) throw PackagesFailure("failed", "stopped");
	format::PackageOptions options = exportOptions(with);

	Screen screen = Screen::fromApp(app.manifest, data.path(), Screen::History::OnDisk);
	const format::Package package = exportedPackage(grant, screen, app, options);
	refuseUnscrubbed(grant, package, app);
	std::size_t records = 0;
	const data::Store& store = screen.data();
	for(const auto& [collection, unused] : store.models()) records += store.size(collection);
	return {{"package", format::packageJson(package)},
	        {"summary", format::packageSummary(package, format::PackageReceiver{}, trustedPublishers(grant))},
	        {"leftOut", {{"records", records}, {"commits", screen.log().size()}}}};
}

json inspectVersion(const PackagesGrant& grant, const json& with) {
	const json trusted = trustedPublishers(grant);
	if(with.contains("catalogue") && !with.contains("package")) {
		// The entry as a file from disk would be reviewed, with where it was listed
		CatalogueEntry entry = catalogueEntry(grant, with);
		json result = entry.feature ? json{{"summary", featureReview(entry.text, trusted)}}
		                            : inspectVersion(grant, {{"package", parseUntrusted(entry.text)}});
		result["listed"] = std::move(entry.listed);
		return result;
	}
	std::string text;
	const format::Package package = packageOf(grant, with, text);
	if(package.kind == format::PackageKind::Changes)
		if(const std::optional<FoundApp> base = baseCopy(grant, package)) {
			const Screen screen = Screen::fromApp(base->manifest, {}, Screen::History::InMemory);
			return {{"summary", screen.inspectPackage(text, trusted)}};
		}
	// The whole app, installed as a new one: nothing of it is the person's yet, every capability new
	format::PackageReceiver receiver;
	receiver.known = true;
	json summary = format::packageSummary(package, receiver, trusted);
	if(const std::string problem = Screen::appFilesProblem(text); !problem.empty())
		summary["problems"].push_back(problem);
	return {{"summary", std::move(summary)}};
}

namespace {

/// @brief Puts an app's files in a new folder: a copy of its base from the root that has it, or a package's own.
/// @param package The package.
/// @param base The copy of its base app, for a package of changes.
/// @param target The new folder.
/// @param stop Asks the work to stop.
/// @return Where its manifest is in it: "", "json" or "lisp".
std::string placeFiles(const format::Package& package, const std::optional<FoundApp>& base, const fs::path& target,
                       const std::stop_token& stop) {
	if(!base) {
		const std::string sub = package.base.notation == "lisp" ? "lisp" : "json";
		try {
			format::installAppFiles(package, target / sub);
		} catch(const std::exception& error) {
			throw PackagesFailure("invalid", error.what());
		}
		return sub;
	}
	copyFolder(base->sub.empty() ? base->top : base->top / base->sub, base->sub.empty() ? target : target / base->sub,
	           stop);
	std::error_code error;
	if(!base->sub.empty() && fs::is_directory(base->top / "assets", error))
		copyFolder(base->top / "assets", target / "assets", stop);
	return base->sub;
}

/// @brief Whether a package is a whole app with nothing on top of its own files, so that it has nothing to propose.
/// @param package The package.
/// @return Whether it is.
bool isPlainApp(const format::Package& package) {
	const auto none = [](const json& value) { return value.is_null() || value.empty(); };
	return package.kind == format::PackageKind::App && format::baseOf(package) == package.document &&
	       none(package.state) && none(package.assets);
}

/// @brief Proposes a package on the app a manifest opens, its history closed once done.
/// @param grant What the service may touch: its data folder.
/// @param manifest The new app's manifest.
/// @param text The package's text.
/// @return Whether a proposal waits for the person.
/// @throws PackagesFailure If it is refused.
bool proposeOn(const PackagesGrant& grant, const fs::path& manifest, const std::string& text) {
	std::string why;
	RevisionResult result;
	{
		Screen screen =
		    Screen::fromApp(manifest, grant.dataDirectory,
			                grant.dataDirectory.empty() ? Screen::History::InMemory : Screen::History::OnDisk);
		result = screen.proposePackage(text, &why);
	} // its history closed, so the window that opens it next takes it
	if(result.status == RevisionStatus::Rejected) throw PackagesFailure("refused", why);
	return result.status == RevisionStatus::Proposed;
}

/// @brief Sets aside the data kept for a folder of the writable root (Screen::setDataAside()).
/// @param grant What the service may touch: its data folder (none: nothing is kept, nothing to do).
/// @param folder The folder's name (an app's id).
/// @return How many were set aside.
/// @throws PackagesFailure If one couldn't be moved: the log says where, a screen is never told the data folder's
/// paths.
std::size_t setAside(const PackagesGrant& grant, const std::string& folder) {
	if(grant.dataDirectory.empty()) return 0;
	try {
		return Screen::setDataAside(grant.dataDirectory, rootNamed(grant, grant.writable) / folder).size();
	} catch(const ScreenError&) {
		throw PackagesFailure("failed", "the data an earlier app at " + grant.writable + ":" + folder +
		                                    " left couldn't be set aside");
	}
}

/// @brief Refuses an `install` call's id unless it is a new app's folder name.
/// @param id The id.
/// @throws PackagesFailure If it is a path, or a name the root keeps for its own.
void checkInstalledId(const std::string& id) {
	if(!isAppId(id)) throw PackagesFailure("invalid", "id: expected an app's id ([a-z0-9-]), not a path");
	// "shared" holds the kits every app in the root includes, "launcher" the Launcher: never an installed app
	if(id == "shared" || id == "launcher")
		throw PackagesFailure("invalid", "id: '" + id + "' is kept for the root's own");
}

/// @brief Refuses a call that writes into the writable root when the grant has none.
/// @param grant The grant.
/// @throws PackagesFailure If it has none.
void checkWritable(const PackagesGrant& grant) {
	if(grant.writable.empty() || !grant.roots.contains(grant.writable))
		throw PackagesFailure("refused", "no root is granted to install into");
}

/// @brief The copy of a package of changes' base app, which an install starts from.
/// @param grant What the service may touch.
/// @param package The package.
/// @return It, or std::nullopt for a whole app, which brings its own files.
/// @throws PackagesFailure If the package is of changes and no root holds their base.
std::optional<FoundApp> installBase(const PackagesGrant& grant, const format::Package& package) {
	if(package.kind != format::PackageKind::Changes) return std::nullopt;
	std::optional<FoundApp> base = baseCopy(grant, package);
	if(!base) throw PackagesFailure("refused", "base.app: made for " + package.base.name + ", which isn't here");
	return base;
}

} // namespace

json setAsideData(const PackagesGrant& grant, const json& with) {
	const std::string folder = with.at("app").get<std::string>();
	if(!isAppId(folder)) throw PackagesFailure("invalid", "app: expected the name of an app's folder, not a path");
	checkWritable(grant);
	return {{"moved", setAside(grant, folder)}};
}

json installVersion(const PackagesGrant& grant, const json& with, const std::stop_token& stop) {
	const std::string id = with.at("id").get<std::string>(), name = with.at("name").get<std::string>();
	checkInstalledId(id);
	checkWritable(grant);
	std::string text;
	const format::Package package = packageOf(grant, with, text);
	const std::optional<FoundApp> base = installBase(grant, package);

	const fs::path target = rootNamed(grant, grant.writable) / id;
	MadeFolder made(target, id, grant.writable);
	(void)setAside(grant, id); // a folder of that name deleted earlier left its data: the new app starts with none
	const std::string sub = placeFiles(package, base, target, stop);
	const fs::path folder = sub.empty() ? target : target / sub;
	// what goes in is what inspecting it showed, or nothing (the folder made is removed)
	if(const std::string problem = Screen::appFilesProblem(text, folder); !problem.empty())
		throw PackagesFailure("refused", problem);
	std::error_code error;
	const fs::path manifest = fs::exists(folder / "app.json", error) ? folder / "app.json" : folder / "app.lisp";
	giveName(manifest, name);
	if(stop.stop_requested()) throw PackagesFailure("failed", "stopped");
	// A whole app with nothing on top of its own files is those files: there is nothing to propose
	const bool proposal = !isPlainApp(package) && proposeOn(grant, manifest, text);
	made.keep();
	return {{"id", id}, {"sub", sub.empty() ? "" : "/" + sub}, {"proposal", proposal}};
}

} // namespace affresco::detail
