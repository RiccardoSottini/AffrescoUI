/// @file
/// affresco::Screen's apps (SCREEN_FORMAT.md, "Apps: app.lisp"): an app's folder read through its manifest,
/// its kits, themes, models and seed data merged into its entry screen, and its data kept by its id.

#include "ScreenFiles.hpp"
#include "ScreenImpl.hpp"
#include "StateFile.hpp"

#include "affresco/core/Log.hpp"
#include "affresco/data/Csv.hpp"
#include "affresco/data/Model.hpp"
#include "affresco/data/Query.hpp"
#include "affresco/format/Adapters.hpp"
#include "affresco/format/Migrate.hpp"
#include "affresco/lisp/Document.hpp"
#include "affresco/notation/Notation.hpp"
#include "affresco/themes/Themes.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <span>
#include <vector>

namespace affresco {

namespace {

/// The most bytes a seed file, a theme or a models file may have.
constexpr std::uintmax_t maxPartBytes = 16U << 20;

/// The sections an app's theme may hold: what a document looks like, never what it does.
constexpr auto themeKeys =
    std::to_array<std::string_view>({"$schema", "note", "components", "styles", "tokens", "colors", "fonts"});

/// The sections an app's models file may hold.
constexpr auto modelsKeys = std::to_array<std::string_view>({"$schema", "note", "models", "queries"});

/// The sections an app's file of what it reads from servers may hold.
constexpr auto queriesKeys = std::to_array<std::string_view>({"$schema", "note", "connections", "queries", "topics"});

/// An app's folder and its manifest.
struct AppFolder {
	std::filesystem::path folder; ///< The folder, canonical.
	format::AppManifest manifest; ///< Its app.lisp.
};

/// Reports a problem with an app's files.
/// @param where The file or the manifest's place.
/// @param problem What.
/// @throws ScreenError Always.
[[noreturn]] void fail(const std::string& where, const std::string& problem) {
	throw ScreenError("AffrescoUI app: " + where + ": " + problem);
}

/// Reads a whole file of at most a size.
/// @param file The file.
/// @param most Its largest size.
/// @return Its bytes.
/// @throws ScreenError If it can't be read or is larger.
std::string readWhole(const std::filesystem::path& file, std::uintmax_t most) {
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(file, error);
	if(error) fail(file.string(), "could not be read");
	if(size > most) fail(file.string(), "larger than " + std::to_string(most) + " bytes");
	const std::ifstream in(file, std::ios::binary);
	std::string text = detail::readAll(*in.rdbuf());
	if(!in) fail(file.string(), "could not be read");
	return text;
}

/// A file the manifest names, which must be inside the app's folder once links are resolved.
/// @param app The app.
/// @param relative The path the manifest gives.
/// @param place Its place in the manifest.
/// @return The file.
/// @throws ScreenError If it isn't there, or is outside the folder.
std::filesystem::path inside(const AppFolder& app, const std::string& relative, const std::string& place) {
	std::error_code error;
	const std::filesystem::path file = std::filesystem::canonical(app.folder / relative, error);
	if(error) fail(place, "'" + relative + "' is not in the app's folder");
	const auto [end, unused] = std::ranges::mismatch(app.folder, file);
	if(end != app.folder.end()) fail(place, "'" + relative + "' leads out of the app's folder");
	return file;
}

/// The folders an app's includes may be in: its own, and the "shared" folder beside it, where the apps of a
/// folder keep the kits they share (as a release lays them out), if it is a folder and not a link. An app in a "json"
/// or "lisp" folder is one notation of an example, so the "shared" folder beside that example counts too.
/// @param app The app.
/// @return The folders, canonical.
std::vector<std::filesystem::path> includeRoots(const AppFolder& app) {
	std::vector<std::filesystem::path> roots{app.folder};
	const auto addShared = [&roots](const std::filesystem::path& beside) {
		const std::filesystem::path shared = beside / "shared";
		std::error_code error;
		if(std::filesystem::symlink_status(shared, error).type() == std::filesystem::file_type::directory)
			roots.push_back(shared);
	};
	addShared(app.folder.parent_path());
	if(format::isNotationFolder(app.folder)) addShared(app.folder.parent_path().parent_path());
	return roots;
}

/// Reads an app's folder and its manifest.
/// @param location The folder, or its app.lisp.
/// @return Them.
/// @throws ScreenError If there is no manifest, or it isn't valid.
AppFolder readFolder(const std::filesystem::path& location) {
	const bool isManifest = notation::isNamedDocument(location, "app");
	std::error_code error;
	AppFolder app{std::filesystem::canonical(isManifest ? location.parent_path() : location, error), {}};
	if(error || !std::filesystem::is_directory(app.folder))
		fail(location.string(), "not an app: expected its folder, or its app.lisp");
	const std::filesystem::path file = notation::namedDocument(app.folder, "app");
	try {
		app.manifest = format::parseApp(notation::readDocument(readWhole(file, format::maxAppManifestBytes), file));
	} catch(const json::parse_error& parse) {
		fail(file.string(), std::string("invalid JSON: ") + parse.what());
	} catch(const DocumentError& invalid) {
		fail(file.string(), invalid.what());
	}
	return app;
}

/// Reads a theme or a models file of the app and checks its sections.
/// @param file The file.
/// @param keys The sections it may hold.
/// @throws ScreenError If it can't be read, or holds another section.
template <std::size_t N>
void checkPart(const std::filesystem::path& file, const std::array<std::string_view, N>& keys) {
	json part;
	try {
		// A template's ~form is read as the include reads it; a program holds `program`, which a part can't
		part = lisp::readDocument(readWhole(file, maxPartBytes), file);
	} catch(const json::parse_error& parse) {
		fail(file.string(), std::string("invalid JSON: ") + parse.what());
	}
	if(!part.is_object()) fail(file.string(), "expected a JSON object");
	for(const auto& [key, value] : part.items())
		if(std::ranges::find(keys, key) == keys.end()) fail(file.string(), "an app's part can't hold \"" + key + "\"");
}

/// Adds the app's themes and models file to the entry screen's includes, after its own: the screen's entries
/// win, then its own includes'.
/// @param document The entry screen.
/// @param app The app.
/// @param base The entry screen's folder, which its include paths start from.
void includeParts(json& document, const AppFolder& app, const std::filesystem::path& base) {
	json includes = document.value("include", json::array());
	if(includes.is_string()) includes = json::array({includes});
	if(!includes.is_array()) return; // resolveIncludes() reports it
	for(std::size_t i = 0; i < app.manifest.themes.size(); ++i) {
		const std::filesystem::path file = inside(app, app.manifest.themes[i], "themes[" + std::to_string(i) + "]");
		checkPart(file, themeKeys);
		includes.push_back(file.lexically_relative(base).generic_string());
	}
	if(!app.manifest.models.empty()) {
		const std::filesystem::path file = inside(app, app.manifest.models, "data.models");
		checkPart(file, modelsKeys);
		includes.push_back(file.lexically_relative(base).generic_string());
	}
	if(!app.manifest.queries.empty()) {
		const std::filesystem::path file = inside(app, app.manifest.queries, "data.queries");
		checkPart(file, queriesKeys);
		includes.push_back(file.lexically_relative(base).generic_string());
	}
	if(!includes.empty()) document["include"] = std::move(includes);
}

/// A name in lower case, for headers and fields that match case aside.
/// @param name The name.
/// @return It, in lower case.
std::string lowered(std::string name) {
	std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return name;
}

/// The CSV columns of a seed's fields: each field by the header that names it, case aside, leaving "id" out.
/// @param model The collection's model.
/// @param headers The CSV's first row.
/// @return The columns, by field.
json seedColumns(const json& model, const std::vector<std::string>& headers) {
	json columns = json::object();
	// Named: items() of the temporary that value() returns would outlive it (C++23 extends it only in newer compilers)
	const json fields = model.value("fields", json::object());
	for(const auto& [field, unused] : fields.items())
		for(const std::string& header : headers)
			if(lowered(header) == lowered(field)) columns[field] = header;
	return columns;
}

/// The records a CSV seed's import stored, each with the id its row's "id" column gives, if any.
/// @param store The store the rows were imported into.
/// @param collection The collection.
/// @param ids The stored records' ids, row by row (the import's report).
/// @param rows The CSV's rows, its headers first.
/// @return The records.
json seedRecords(const data::Store& store, const std::string& collection, const json& ids,
                 const std::vector<std::vector<std::string>>& rows) {
	const auto idColumn = std::ranges::find_if(rows.front(), [](const std::string& h) { return lowered(h) == "id"; });
	const auto column = static_cast<std::size_t>(idColumn - rows.front().begin());
	json records = json::array();
	for(std::size_t r = 0; r < ids.size(); ++r) {
		const auto stored = store.get(collection, ids[r].get<std::string>());
		if(!stored) continue;
		json record = stored->fields;
		if(idColumn != rows.front().end() && column < rows[r + 1].size() && !rows[r + 1][column].empty())
			record["id"] = rows[r + 1][column];
		records.push_back(std::move(record));
	}
	return records;
}

/// The records of a CSV seed: its rows imported into a store of its own with the screen's models (all or
/// none), each cell converted to its field's type; an "id" column gives the records' ids.
/// @param models The screen's models.
/// @param collection The collection.
/// @param text The CSV text.
/// @param place The seed's place, for errors.
/// @return The records.
/// @throws ScreenError If a row doesn't fit the model.
json csvSeed(const json& models, const std::string& collection, const std::string& text, const std::string& place) {
	json plain = models; // the store makes the collections; the seeds are what is being read
	for(auto& [name, model] : plain.items())
		if(model.is_object()) {
			model.erase("seed");
			model.erase("importFrom");
		}
	data::Store store;
	store.follow(plain, "seed");
	const std::vector<std::vector<std::string>> rows = data::parseCsv(text);
	if(rows.empty()) return json::array();
	const json columns = seedColumns(models[collection], rows.front());
	const json report = data::importCsv(store, text, {collection, columns, ',', true, "seed"}, {});
	if(report.value("failed", 0) > 0)
		fail(place,
		     "row " + report["failures"][0]["row"].dump() + ": " + report["failures"][0]["error"].get<std::string>());
	return seedRecords(store, collection, report["ids"], rows);
}

/// The screen's models, for a seed of one of them: the model must be there, an object without a seed of its
/// own.
/// @param document The entry screen, its includes merged.
/// @param collection The seed's collection.
/// @param place The seed's place, for errors.
/// @return The models.
/// @throws ScreenError If the model is missing or has a seed of its own.
json& seededModels(json& document, const std::string& collection, const std::string& place) {
	json* model = document.contains("models") ? &document["models"] : nullptr;
	if(!model || !model->is_object() || !model->contains(collection) || !(*model)[collection].is_object())
		fail(place, "no model \"" + collection + "\" in the screen or the app's models");
	if((*model)[collection].contains("seed")) fail(place, "the model has a \"seed\" of its own");
	return *model;
}

/// Reads a seed file's records: a CSV's (csvSeed()), else a JSON or Lisp list.
/// @param models The screen's models.
/// @param collection The seed's collection.
/// @param relative The file, as the manifest names it.
/// @param file The file.
/// @param place The seed's place, for errors.
/// @return The records.
/// @throws ScreenError If the file can't be read or isn't a list, or a CSV record doesn't fit.
json readSeed(const json& models, const std::string& collection, const std::string& relative,
              const std::filesystem::path& file, const std::string& place) {
	const std::string text = readWhole(file, maxPartBytes);
	json records;
	try {
		records =
		    relative.ends_with(".csv") ? csvSeed(models, collection, text, place) : notation::readData(text, file);
	} catch(const json::parse_error& parse) {
		fail(place, std::string("invalid JSON: ") + parse.what());
	} catch(const DocumentError& invalid) {
		if(std::string_view(invalid.what()).starts_with("AffrescoUI app:")) throw;
		fail(place, invalid.what());
	}
	if(!records.is_array()) fail(place, "expected a list of records");
	return records;
}

/// Gives each seed file's records to its model's "seed".
/// @param document The entry screen, its includes merged.
/// @param app The app.
/// @throws ScreenError If a file can't be read, its model is missing or has a seed of its own, or a record doesn't
/// fit (a CSV's; a JSON seed is checked by the store, as the model's own).
void giveSeeds(json& document, const AppFolder& app) {
	for(const auto& [collection, relative] : app.manifest.seed) {
		const std::string place = "data.seed." + collection;
		json& models = seededModels(document, collection, place);
		const std::filesystem::path file = inside(app, relative, place);
		json records = readSeed(models, collection, relative, file, place);
		models[collection]["seed"] = std::move(records);
	}
}

/// Moves the data an earlier version kept for the entry screen (fromFile(): `<data>/<name>.history` and the
/// others) into the app's folder, the first time the app is opened. Only the entry's own: stateLocation() names another
/// file's data otherwise. A file the app's folder has already is kept.
/// @param dataDirectory The data folder.
/// @param entry The entry screen.
/// @param appData The app's data folder, which doesn't exist yet.
void adoptOldData(const std::filesystem::path& dataDirectory, const std::filesystem::path& entry,
                  const std::filesystem::path& appData) {
	std::error_code error;
	// The person's data: theirs only
	detail::makePrivateFolders(appData, error);
	if(error) return; // the history and state files report it
	for(const std::string_view old : detail::screenDataSuffixes) {
		const std::string_view now = old.substr(1); // "<name>.state.json" is the app folder's "state.json"
		const std::filesystem::path from = detail::stateLocation(dataDirectory, entry, old);
		if(!std::filesystem::exists(from, error) || std::filesystem::exists(appData / now, error)) continue;
		std::filesystem::rename(from, appData / now, error);
		affresco::log(error ? LogLevel::Warning : LogLevel::Info,
		              "AffrescoUI app: " + from.string() + (error ? " could not be moved to " : " moved to ") +
		                  (appData / now).string());
	}
}

/// The names of the clients that somebody wrote. @param manifest The app. @return They, for a sentence.
std::string writtenClients(const format::AppManifest& manifest) {
	std::string names;
	for(const format::AppClient& client : manifest.clients)
		if(!client.entry.empty()) names.append(names.empty() ? "" : ", ").append(client.name);
	return names;
}

} // namespace

std::filesystem::path Screen::clientOf(const std::filesystem::path& location, const std::string& name) {
	const AppFolder app = readFolder(location);
	const std::vector<format::AppClient>& clients = app.manifest.clients;
	if(clients.empty() && name.empty()) return location;
	const auto written = [](const format::AppClient& client) { return !client.entry.empty(); };
	const auto chosen = std::ranges::find_if(clients, [&](const format::AppClient& client) {
		return written(client) && (name.empty() || client.name == name);
	});
	const std::string which = " (it has " + (clients.empty() ? "none" : writtenClients(app.manifest)) + ")";
	if(chosen == clients.end()) fail(app.folder.string(), "no client is called '" + name + "'" + which);
	if(name.empty() && std::ranges::count_if(clients, written) > 1)
		affresco::log(LogLevel::Info, "AffrescoUI app: opening its client " + chosen->name + which);
	return inside(app, chosen->entry, "clients." + chosen->name + ".entry").parent_path();
}

Screen Screen::fromApp(const std::filesystem::path& location, const std::filesystem::path& dataDirectory,
                       History history) {
	themes::install(); // the kits' components and tokens, before the document is checked against them
	const AppFolder app = readFolder(clientOf(location, {}));
	const std::filesystem::path entry = inside(app, app.manifest.entry, "entry");
	json document;
	try {
		document = lisp::readDocument(readWhole(entry, maxPartBytes), entry);
	} catch(const json::parse_error& parse) {
		fail(entry.string(), std::string("invalid JSON: ") + parse.what());
	}
	if(format::adapters::detect(document) != format::adapters::SourceFormat::Screen)
		fail(entry.string(), R"(an app's entry is a screen ("format": "affrescoui-screen"))");
	bool migrated = !format::migrate(document).empty();
	includeParts(document, app, entry.parent_path());
	detail::SourceMap sources;
	detail::resolveIncludes(document, entry.parent_path(), migrated, includeRoots(app), 0, &sources);
	giveSeeds(document, app);
	for(const auto& [collection, relative] : app.manifest.seed)
		sources.assign(detail::SourceMap::child(detail::SourceMap::child("/models", collection), "seed"),
		               (app.folder / relative).lexically_normal().generic_string());
	if(migrated)
		affresco::log(LogLevel::Info, "AffrescoUI screen: written for format version 1, read as version 2 "
		                              "(`affrescoui_convert migrate --write <files>` rewrites the files)");

	Screen screen(std::make_unique<Impl>(std::move(document), entry.parent_path()));
	screen.impl_->app = app.manifest;
	screen.impl_->sources = std::move(sources);
	screen.impl_->entryFile = entry.filename().string();
	screen.impl_->repairs.setTemplateName(detail::templateName(entry));
	if(dataDirectory.empty()) return screen; // a check: nothing kept
	const std::filesystem::path data = appDataDirectory(dataDirectory, app.manifest.id, app.folder);
	// Only the entry's own old data (stateLocation() binds its name to the entry, as it bound it then)
	if(!std::filesystem::exists(data / "history") && !std::filesystem::exists(data / "state.json"))
		adoptOldData(dataDirectory, entry, data);
	// The history first: it sets the live state that the "persist" paths are then loaded into
	if(history == History::OnDisk) screen.setHistoryDirectory(data / "history");
	screen.setStateFile(data / "state.json");
	screen.setDataFile(data / "data.sqlite"); // after the state: they may import it
	screen.setUsageFile(data / "usage.json");
	return screen;
}

std::filesystem::path Screen::appOf(const std::filesystem::path& screenFile) {
	std::error_code error;
	const std::filesystem::path folder = std::filesystem::absolute(screenFile, error).parent_path();
	std::filesystem::path manifest = notation::namedDocument(folder, "app");
	if(error || !std::filesystem::is_regular_file(manifest, error)) return {};
	const AppFolder app = readFolder(manifest);
	if(!std::filesystem::equivalent(app.folder / app.manifest.entry, screenFile, error)) return {};
	return manifest;
}

std::filesystem::path Screen::appDataDirectory(const std::filesystem::path& dataDirectory, std::string_view id) {
	return dataDirectory / "apps" / format::appId(id);
}

std::filesystem::path Screen::appDataDirectory(const std::filesystem::path& dataDirectory, std::string_view id,
                                               const std::filesystem::path& location) {
	const std::filesystem::path apps = dataDirectory / "apps";
	return apps / detail::boundDataName([&](const std::string& name) { return apps / name / "location"; },
	                                    format::appId(id), location);
}

const format::AppManifest* Screen::app() const noexcept { return impl_->app ? &*impl_->app : nullptr; }

} // namespace affresco
