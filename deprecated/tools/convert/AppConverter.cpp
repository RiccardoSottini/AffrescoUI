/// @file
/// Finds an app's JSON documents by their names and by what they name, then writes each in Lisp (AppConverter.hpp).

#include "AppConverter.hpp"

#include "Cli.hpp"
#include "ScreenFiles.hpp"

#include <affresco/Screen.hpp>
#include <affresco/document/Migrate.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/vcs/Repository.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace affresco::convert {

namespace fs = std::filesystem;

namespace {

/// How the name of a document that is found by its name ends.
constexpr std::array<std::string_view, 6> documentEndings = {
    "app.json", "feature.json", ".screen.json", ".policy.json", ".adapter.json", ".scenarios.json"};

/// A file's name in Lisp: a scenarios file's says scenario.
/// @param file A .json file.
/// @return The same path with its Lisp ending.
fs::path lispName(const fs::path& file) {
	std::string name = file.filename().string();
	constexpr std::string_view scenarios = ".scenarios.json", plain = ".json";
	if(name.ends_with(scenarios)) name = name.substr(0, name.size() - scenarios.size()) + ".scenario.lisp";
	else if(name.ends_with(plain)) name = name.substr(0, name.size() - plain.size()) + ".lisp";
	return file.parent_path() / name;
}

/// Reads a JSON file, without the schema it names for an editor.
/// @param file The file.
/// @return Its value.
/// @throws std::runtime_error If it isn't JSON, naming it.
json readJson(const fs::path& file) {
	try {
		json value = parseUntrusted(cli::readFile(file));
		if(value.is_object()) value.erase("$schema");
		return value;
	} catch(const json::exception& error) {
		throw std::runtime_error(file.string() + ": invalid JSON: " + error.what());
	} catch(const DocumentError& error) {
		throw std::runtime_error(file.string() + ": " + error.what());
	}
}

/// Whether a file is one a reader finds by its name, wherever it is in an app.
/// @param file The file.
/// @return Whether it is.
bool namedAsDocument(const fs::path& file) {
	const std::string name = file.filename().string();
	return std::ranges::any_of(documentEndings, [&](std::string_view ending) {
		return ending.starts_with('.') ? name.ends_with(ending) : name == ending;
	});
}

/// The files a value names: one text, or the texts of a list or of a map's values.
/// @param value The value.
/// @return Them.
std::vector<std::string> namesIn(const json& value) {
	if(value.is_string()) return {value.get<std::string>()};
	std::vector<std::string> names;
	if(value.is_array() || value.is_object())
		for(const json& item : value)
			if(item.is_string()) names.push_back(item.get<std::string>());
	return names;
}

/// The files a document is made of: what it includes, or what an app's manifest names.
/// @param document The document.
/// @return Their names, as it writes them.
std::vector<std::string> partsOf(const json& document) {
	std::vector<std::string> parts;
	const auto add = [&parts](const json& holder, std::string_view key) {
		if(const auto at = holder.find(key); at != holder.end()) std::ranges::copy(namesIn(*at), std::back_inserter(parts));
	};
	if(!document.is_object()) return parts;
	add(document, "include");
	if(document.value("format", json()) != "affrescoui-app") return parts;
	for(const std::string_view key : {"entry", "themes"}) add(document, key);
	if(const auto data = document.find("data"); data != document.end() && data->is_object())
		for(const std::string_view key : {"models", "seed"}) add(*data, key);
	return parts;
}

/// The documents to write, and where each goes.
class Documents {
public:
	/// Prepares to read an app.
	/// @param folder Its folder, absolute.
	explicit Documents(fs::path folder) : folder_(std::move(folder)) {}

	/// Adds a document and what it names inside the app's folder. A signed one is left in JSON, and named.
	/// @param file The file, absolute.
	void add(const fs::path& file) {
		const fs::path normal = file.lexically_normal();
		if(documents_.contains(normal) || normal.extension() != ".json" || !isInside(normal) || !fs::exists(normal))
			return;
		json document = readJson(normal);
		if(document.is_object() && document.contains("signature")) {
			signed_.push_back(normal);
			return;
		}
		const std::vector<std::string> parts = partsOf(document);
		documents_.emplace(normal, std::move(document));
		for(const std::string& part : parts) add(normal.parent_path() / part);
	}

	/// Adds every document of the folder that a reader finds by its name, but for what a catalogue lists.
	void addNamed() {
		for(fs::recursive_directory_iterator at(folder_), end; at != end; ++at) {
			if(at->is_directory() && fs::exists(at->path() / "index.json") && at->path().filename() == "catalog")
				at.disable_recursion_pending(); // its index says each file's digest
			else if(at->is_regular_file() && namedAsDocument(at->path()))
				add(at->path());
		}
	}

	/// The documents, by their files.
	/// @return Them.
	[[nodiscard]] const std::map<fs::path, json>& all() const noexcept { return documents_; }

	/// Writes an app's screen whole, in place of what its file holds: nothing is left for it to include, and its
	/// manifest names no theme, model or record that is in it already.
	/// @param file The screen.
	/// @param document What it is now.
	void setWhole(const fs::path& file, json document) {
		documents_[file] = std::move(document);
		const auto manifest = documents_.find(folder_ / "app.json");
		if(manifest == documents_.end()) return;
		manifest->second.erase("themes");
		manifest->second.erase("data");
	}

	/// The signed files left in JSON.
	/// @return Them.
	[[nodiscard]] const std::vector<fs::path>& left() const noexcept { return signed_; }

private:
	/// Whether a file is in the app's folder.
	/// @param file The file.
	/// @return Whether it is.
	[[nodiscard]] bool isInside(const fs::path& file) const {
		const fs::path inside = file.lexically_relative(folder_);
		return !inside.empty() && *inside.begin() != "..";
	}

	fs::path folder_;                    ///< The app's folder.
	std::map<fs::path, json> documents_; ///< What add() found.
	std::vector<fs::path> signed_;       ///< What it left.
};

/// Renames what a document names to the Lisp files it is now written in.
class Renaming {
public:
	/// Prepares to rename in one document.
	/// @param file The document's file.
	/// @param documents Every document being written.
	/// @param warnings Receives what stays in JSON.
	Renaming(const fs::path& file, const std::map<fs::path, json>& documents, std::vector<std::string>& warnings)
	    : file_(file), documents_(documents), warnings_(warnings) {}

	/// Renames in place: what a screen includes, and in any other document every text that names a written file.
	/// @param document The document.
	void rename(json& document) {
		if(!document.is_object()) return;
		if(document.value("format", json()) == "affrescoui-app" && !document.contains("entry"))
			document["entry"] = "index.screen.json"; // what it meant
		if(const auto include = document.find("include"); include != document.end()) each(*include, true);
		if(document.contains("root") || document.contains("components") || document.contains("state")) return;
		for(auto& [key, value] : document.items())
			if(key != "include") each(value, false);
	}

private:
	/// Renames the texts of a value, however deep.
	/// @param value The value.
	/// @param included Whether each is an included file, which must be in Lisp.
	void each(json& value, bool included) {
		if(value.is_structured()) {
			for(json& item : value) each(item, included);
			return;
		}
		if(!value.is_string() || !value.get_ref<const std::string&>().ends_with(".json")) return;
		const fs::path named = fs::path(value.get<std::string>());
		const fs::path target = (file_.parent_path() / named).lexically_normal();
		std::error_code none;
		if(documents_.contains(target) || (included && fs::exists(lispName(target), none)))
			value = lispName(named).generic_string();
		else if(included)
			warnings_.push_back(file_.string() + " includes " + named.generic_string() +
			                    ", which is outside the app and has no Lisp version beside it");
	}

	const fs::path& file_;                      ///< The document's file.
	const std::map<fs::path, json>& documents_; ///< Every document being written.
	std::vector<std::string>& warnings_;        ///< What stays in JSON.
};

/// Copies the other files of a `json` folder into its `lisp` folder: those that aren't documents, which it reads.
/// @param from The json folder.
/// @param to The lisp folder.
/// @param documents What is written in Lisp.
void copyOthers(const fs::path& from, const fs::path& to, const std::map<fs::path, json>& documents) {
	for(const fs::directory_entry& entry : fs::recursive_directory_iterator(from)) {
		if(!entry.is_regular_file() || documents.contains(entry.path().lexically_normal())) continue;
		const fs::path target = to / entry.path().lexically_relative(from);
		fs::create_directories(target.parent_path());
		fs::copy_file(entry.path(), target);
	}
}

/// Writes a document in Lisp, as version 2.
/// @param file Its JSON file.
/// @param document What it holds.
/// @param out The Lisp file.
/// @param documents Every document being written.
/// @param warnings Receives what stays in JSON.
void write(const fs::path& file, json document, const fs::path& out, const std::map<fs::path, json>& documents,
           std::vector<std::string>& warnings) {
	static_cast<void>(format::migrate(document));
	Renaming(file, documents, warnings).rename(document);
	fs::create_directories(out.parent_path());
	cli::writeFile(out, notation::write(document, notation::Notation::Lisp));
}

} // namespace

namespace {

/// Where an app's history is kept, if the data folder holds any.
/// @param documents The app's documents.
/// @param folder Its folder.
/// @param screen Its screen.
/// @param data The data folder.
/// @return Its folder, which may not be there.
fs::path historyOf(const Documents& documents, const fs::path& folder, const fs::path& screen, const fs::path& data) {
	if(!fs::is_directory(data)) return {};
	const auto manifest = documents.all().find(folder / "app.json");
	if(manifest == documents.all().end()) return affresco::detail::stateLocation(data, screen, ".history");
	return Screen::appDataDirectory(data, manifest->second.value("id", std::string()), folder) / "history";
}

/// The screen an app opens.
/// @param documents The app's documents.
/// @param folder Its folder.
/// @return The file.
fs::path entryOf(const Documents& documents, const fs::path& folder) {
	const auto manifest = documents.all().find(folder / "app.json");
	const std::string entry = "index.screen.json";
	return folder / (manifest == documents.all().end() ? entry : manifest->second.value("entry", entry));
}

} // namespace

Conversion convertApp(const fs::path& given, const fs::path& data) {
	const fs::path at = fs::absolute(given).lexically_normal();
	const bool whole = fs::is_directory(at) || at.filename() == "app.json";
	fs::path folder = fs::is_directory(at) ? at : at.parent_path();
	if(!folder.has_filename()) folder = folder.parent_path(); // "app/" is "app"
	if(whole && !fs::exists(folder / "app.json") && fs::is_directory(folder / "json")) folder /= "json"; // an example's
	const fs::path target = folder.filename() == "json" ? folder.parent_path() / "lisp" : folder;

	Documents documents(folder);
	if(whole) documents.addNamed();
	else documents.add(at);
	if(documents.all().empty()) throw std::runtime_error(given.string() + ": nothing here is an app written in JSON");

	Conversion done{.opens = whole ? target : lispName(target / at.filename()), .files = {}, .warnings = {}, .history = false};
	const fs::path screen = whole ? entryOf(documents, folder) : at;
	if(std::optional<json> began = vcs::Repository::beginningOf(historyOf(documents, folder, screen, data))) {
		documents.setWhole(screen, *std::move(began));
		done.history = true;
	}
	if(whole && !documents.all().contains(folder / "app.json")) done.opens = target / "index.screen.lisp";
	for(const auto& [file, document] : documents.all())
		done.files.push_back({file, lispName(target / file.lexically_relative(folder))});
	for(const Written& written : done.files)
		if(fs::exists(written.to)) throw std::runtime_error(written.to.string() + ": is there already; nothing was written");

	for(const Written& written : done.files)
		write(written.from, documents.all().at(written.from), written.to, documents.all(), done.warnings);
	if(target != folder) copyOthers(folder, target, documents.all());
	for(const fs::path& file : documents.left()) done.warnings.push_back(file.string() + " is signed, so it stays in JSON");
	return done;
}

void convertFile(const fs::path& file, const fs::path& out) {
	const fs::path at = fs::absolute(file).lexically_normal();
	std::vector<std::string> warnings; // it was asked for alone: what it includes is the person's to convert
	write(at, readJson(at), out, {}, warnings);
}

} // namespace affresco::convert
