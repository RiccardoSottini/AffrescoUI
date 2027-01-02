/// @file
/// `affrescoui catalogue` (catalogue/README.md): `check` reads a catalogue's folder entry by entry and prints
/// one line per problem, `refresh` writes its index's digests and sizes from the files it lists.
///
/// The check is what a pull request that adds an entry must pass, and what a reviewer starts from: each entry's file
/// reads and passes a package's or a manifest's checks, its base app is in the examples' folder (its tree the one the
/// app has, when the entry names its current release), its proof's scenarios pass headless, it adds no capability,
/// its texts hold no path or key, it has a licence, and the index's digests and sizes are the files'. It checks; it
/// never signs, and passing it is no promise of safety.

#include "Cli.hpp"

#include "FeatureCatalog.hpp"
#include "FeatureManifest.hpp"
#include "FeatureSignatures.hpp"
#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/core/Portable.hpp>
#include <affresco/format/Package.hpp>
#include <affresco/format/PackageFiles.hpp>
#include <affresco/notation/Notation.hpp>

#include <array>
#include <cstdlib>
#include <format>
#include <iostream>
#include <optional>

namespace affresco::cli {

namespace {

namespace fs = std::filesystem;

/// Keeps what the library logs out of the output while it lives.
class Quiet {
public:
	/// Silences the log.
	Quiet() {
		setLogSink([](LogLevel, std::string_view) {});
	}
	/// Puts the default log back.
	~Quiet() { setLogSink({}); }
	Quiet(const Quiet&) = delete;
	Quiet& operator=(const Quiet&) = delete;
	Quiet(Quiet&&) = delete;
	Quiet& operator=(Quiet&&) = delete;
};

/// What the check found: one line per problem, each naming its entry.
struct Problems {
	std::vector<std::string> lines = {}; ///< "<entry>: <problem>".

	/// Adds one.
	/// @param entry The entry ("flowFocus 1.0.0"), or "index".
	/// @param problem What is wrong.
	void add(const std::string& entry, const std::string& problem) { lines.push_back(entry + ": " + problem); }
};

/// An app of the examples' folder.
struct ExampleApp {
	fs::path folder = {}; ///< Its folder ("examples/flow/lisp").
	std::string release;  ///< Its manifest's release, or "".
};

/// Finds the app of an id in the examples' folder: its manifest is in its lisp folder.
/// @param examples The examples' folder.
/// @param id The app's id.
/// @return It, or std::nullopt if no app there has that id.
std::optional<ExampleApp> exampleApp(const fs::path& examples, const std::string& id) {
	std::error_code error;
	for(const fs::directory_entry& entry : fs::directory_iterator(examples, error)) {
		const fs::path folder = entry.path() / "lisp";
		const fs::path manifest = notation::namedDocument(folder, "app");
		if(!fs::is_regular_file(manifest, error)) continue;
		try {
			const json app = notation::readDocument(readFile(manifest), manifest);
			if(!app.is_object() || app.value("id", json()) != id) continue;
			return ExampleApp{folder, app.value("release", std::string())};
		} catch(const std::exception&) {
			continue; // not an app's manifest; the examples' own check reports it
		}
	}
	return std::nullopt;
}

/// The texts a listed file must never hold: the home folder, and the folders the check reads.
/// @param folders The folders.
/// @return Them, absolute.
std::vector<std::string> privateTexts(std::initializer_list<fs::path> folders) {
	std::vector<std::string> texts;
	const auto add = [&texts](const fs::path& path) {
		std::error_code error;
		const fs::path real = fs::weakly_canonical(path, error);
		if(!error) texts.push_back(real.string());
	};
	for(const char* name : {"HOME", "USERPROFILE"})
		if(const std::optional<std::string> home = affresco::environmentVariable(name); home && !home->empty())
			add(*home);
	for(const fs::path& folder : folders) add(folder);
	return texts;
}

/// Plays scenarios headless on a document, the screen file they name being an app's entry.
/// @param scenarios The scenarios (a proof's list).
/// @param document The document, a program's as its source.
/// @param app The app's folder: its entry screen's files are found there.
/// @param entry The entry, for the lines.
/// @param problems Gets one line per scenario that fails.
void playProof(const json& scenarios, const json& document, const fs::path& app, const std::string& entry,
               Problems& problems) {
	constexpr const char* screen = "index.screen.lisp";
	const json file = {{"format", "affrescoui-scenarios"},
	                   {"version", 2},
	                   {"screen", screen},
	                   {"scenarios", scenarios}};
	automation::Options options;
	options.pictures = false; // a proof checks behaviour; pictures are the rendering check's
	options.document = document.dump();
	try {
		const Quiet quiet;
		const automation::ScenarioFile parsed =
		    automation::ScenarioFile::parse(file.dump(), app / "proof.scenarios.json");
		const automation::Report report = automation::run(parsed, options); // named: the loop outlives a temporary
		for(const automation::ScenarioResult& scenario : report.scenarios)
			if(!scenario.passed())
				problems.add(entry, std::format("its proof's scenario {} fails at step {}: {}", scenario.name,
				                                scenario.failures.front().step, scenario.failures.front().problem));
	} catch(const std::exception& failure) {
		problems.add(entry, std::string("its proof can't be played: ") + failure.what());
	}
}

/// Adds a problem for each section only a host grants (format::capabilitySections: the permissions, channels,
/// services...) that a whole app sets otherwise than its base app does. A package of changes can't change them, nor
/// can a revision, so neither may a version the catalogue lists as a whole app.
/// @param package The package, of kind "app".
/// @param base The base app's document, as the examples' folder holds it.
/// @param entry The entry, for the lines.
/// @param problems Gets them.
void checkGrantedSections(const format::Package& package, const json& base, const std::string& entry,
                          Problems& problems) {
	for(const std::string_view section : format::capabilitySections) {
		const std::string key(section);
		if(package.document.value(key, json()) != base.value(key, json()))
			problems.add(entry, "it changes " + key + ", which a version keeps as its base app has it");
	}
}

/// A package's entry being checked: what it is checked against, and where what is wrong goes.
struct PackageCheck {
	const format::CatalogIndex& index;            ///< The index.
	const std::string& id;                        ///< The entry's id.
	const format::CatalogPackageRelease& release; ///< The release.
	const fs::path& examples;                     ///< The examples' folder.
	Problems& problems;                           ///< Gets what is wrong.
	std::string entry;                            ///< The entry's id and release, for the lines.

	/// Adds a problem of the entry.
	/// @param problem What is wrong.
	void add(const std::string& problem) const { problems.add(entry, problem); }
};

/// Fetches a package's file and reads it.
/// @param check The entry.
/// @param package Gets the package.
/// @param text Gets the file's text.
/// @return false, with the problem added, if it can't be fetched or isn't a package.
bool fetchedPackage(const PackageCheck& check, format::Package& package, std::string& text) {
	try {
		text = format::fetchPackage(check.index, check.id, check.release);
		package = format::readPackage(text);
	} catch(const std::exception& failure) {
		check.add(failure.what());
		return false;
	}
	return true;
}

/// Checks a package's licence, and that its texts name nothing private.
/// @param check The entry.
/// @param package The package.
void checkPackageTexts(const PackageCheck& check, const format::Package& package) {
	if(package.license.empty()) check.add("it has no license");
	for(const std::string& problem : format::scrubProblems(package, privateTexts({check.examples, check.index.folder})))
		check.add(problem);
}

/// Inspects a package against its base app, as an app would before installing it.
/// @param check The entry.
/// @param app The base app.
/// @param text The package's file's text.
/// @param summary Gets the inspection's summary.
/// @param base Gets the base app's document.
/// @return false, with the problem added, if it can't be inspected.
bool inspectedPackage(const PackageCheck& check, const ExampleApp& app, const std::string& text, json& summary,
                      json& base) {
	try {
		const Quiet quiet;
		// in memory: nothing is kept in the data folder, which only has to be one
		Screen screen = Screen::fromApp(app.folder, fs::temp_directory_path(), Screen::History::InMemory);
		summary = screen.inspectPackage(text, json::object());
		base = screen.versions().sourceDocument();
	} catch(const std::exception& failure) {
		check.add(std::string("it can't be inspected against its base app: ") + failure.what());
		return false;
	}
	return true;
}

/// Checks what the inspection found: its problems, a base that names the app's current release but isn't its
/// tree, and the capabilities the package adds.
/// @param check The entry.
/// @param package The package.
/// @param app The base app.
/// @param summary The inspection's summary (not const: a summary without "base" gets a null one, which then throws,
/// as it always did).
void checkInspection(const PackageCheck& check, const format::Package& package, const ExampleApp& app, json& summary) {
	for(const json& problem : summary.value("problems", json::array())) check.add(problem.get<std::string>());
	if(check.release.baseRelease == app.release && summary["base"].value("exact", json()) != true)
		check.add("it names " + package.base.app + "'s current release (" +
		          (app.release.empty() ? std::string("none") : app.release) +
		          "), but its base isn't that app's tree: pack it again from the app as it is");
	for(const json& capability : summary.value("capabilities", json::array()))
		if(capability.value("added", false))
			check.add("it adds the capability " + capability.value("capability", std::string()));
}

/// Checks what a package's kind may not do: a whole app may not change the sections only a host grants, and a
/// package of changes may not use what its base app doesn't.
/// @param check The entry.
/// @param package The package.
/// @param summary The inspection's summary.
/// @param base The base app's document.
void checkPackageKind(const PackageCheck& check, const format::Package& package, const json& summary,
                      const json& base) {
	if(package.kind == format::PackageKind::App) checkGrantedSections(package, base, check.entry, check.problems);
	if(package.kind == format::PackageKind::Changes)
		for(const json& use : summary.value("uses", json::array())) // each {step, use, in}
			check.add("it uses " + use.value("use", std::string()) + " (in " + use.value("in", std::string()) +
			          "), which its base app doesn't");
}

/// Checks a package's proof: it has scenarios, and they pass on its document.
/// @param check The entry.
/// @param package The package.
/// @param app The base app.
void checkPackageProof(const PackageCheck& check, const format::Package& package, const ExampleApp& app) {
	const json scenarios = package.proof.is_object() ? package.proof.value("scenarios", json()) : json();
	if(!scenarios.is_array() || scenarios.empty()) check.add("it has no proof: list its scenarios in proof");
	else playProof(scenarios, package.document, app.folder, check.entry, check.problems);
}

/// Checks a package's entry: its file, its base app, its proof, what it adds, its texts and its licence.
/// @param check The entry.
void checkPackage(const PackageCheck& check) {
	format::Package package;
	std::string text;
	if(!fetchedPackage(check, package, text)) return;
	checkPackageTexts(check, package);
	if(package.base.notation != "lisp") {
		check.add("it was made from an app written in JSON: make it again from the app in Lisp");
		return;
	}
	const std::optional<ExampleApp> app = exampleApp(check.examples, package.base.app);
	if(!app) {
		check.add("its base app " + package.base.app + " isn't in the examples' folder");
		return;
	}
	json summary;
	json base;
	if(!inspectedPackage(check, *app, text, summary, base)) return;
	checkInspection(check, package, *app, summary);
	checkPackageKind(check, package, summary, base);
	checkPackageProof(check, package, *app);
}

/// Checks a feature's entry: its manifest, its scenarios, its texts and its licence. Its scenarios play on an
/// app that installs it, by the composition proof, since they need what an app binds.
/// @param index The index.
/// @param name The feature's name.
/// @param release The release.
/// @param examples The examples' folder.
/// @param problems Gets what is wrong.
void checkFeature(const format::CatalogIndex& index, const std::string& name, const format::CatalogRelease& release,
                  const fs::path& examples, Problems& problems) {
	const std::string entry = name + " " + release.release;
	json manifest;
	try {
		const std::string text =
		    format::readListedFile(index, release.url, release.size, release.digest, format::maxManifestBytes, entry);
		manifest = notation::read(text, notation::notationIn(text));
		expect::object(manifest, "feature");
		if(manifest.contains("signature")) static_cast<void>(format::verifySignature(manifest, "feature"));
		format::checkManifest(manifest, "feature"); // which refuses a capability
	} catch(const std::exception& failure) {
		problems.add(entry, failure.what());
		return;
	}
	if(manifest.value("name", json()) != name) problems.add(entry, "its manifest's name isn't the index's");
	if(manifest.value("release", json()) != release.release)
		problems.add(entry, "its manifest's release isn't the index's");
	if(manifest.value("license", std::string()).empty()) problems.add(entry, "it has no license");
	format::Package wrapped; // scanned as a package's document is
	wrapped.document = manifest;
	for(const std::string& problem : format::scrubProblems(wrapped, privateTexts({examples, index.folder})))
		problems.add(entry, problem);
	const json scenarios = manifest.value("scenarios", json());
	if(!scenarios.is_array() || scenarios.empty()) problems.add(entry, "it has no scenarios");
	else try {
			const json file = {{"format", "affrescoui-scenarios"},
			                   {"version", 2},
			                   {"screen", "index.screen.lisp"},
			                   {"scenarios", scenarios}};
			static_cast<void>(automation::ScenarioFile::parse(file.dump(), index.folder / "feature.scenarios.json"));
		} catch(const std::exception& failure) {
			problems.add(entry, std::string("its scenarios: ") + failure.what());
		}
}

/// `catalogue check`.
/// @param folder The catalogue's folder.
/// @param examples The examples' folder.
/// @return How it ended.
Exit checkCatalogue(const fs::path& folder, const fs::path& examples) {
	Problems problems;
	format::CatalogIndex index;
	try {
		index = format::readUnsignedCatalog(
		    format::readBounded(notation::namedDocument(folder, "index"), format::maxCatalogBytes, "catalog"),
		    fs::canonical(folder));
	} catch(const std::exception& failure) {
		std::cout << "index: " << failure.what() << '\n';
		return Exit::Problems;
	}
	std::size_t entries = 0;
	for(const auto& [id, package] : index.packages)
		for(const format::CatalogPackageRelease& release : package.releases) {
			++entries;
			checkPackage({index, id, release, examples, problems, id + " " + release.release});
		}
	for(const auto& [name, feature] : index.features)
		for(const format::CatalogRelease& release : feature.releases) {
			++entries;
			checkFeature(index, name, release, examples, problems);
		}
	for(const std::string& line : problems.lines) std::cout << line << '\n';
	std::cout << folder.string() << ": " << entries << (entries == 1 ? " entry, " : " entries, ")
	          << problems.lines.size() << (problems.lines.size() == 1 ? " problem\n" : " problems\n");
	return problems.lines.empty() ? Exit::Success : Exit::Problems;
}

/// `catalogue`: `check` checks a catalogue's folder entry by entry, `refresh` writes its index's digests and
/// sizes (commands/CatalogueCommand.cpp).
/// @param args The arguments.
/// @return How it ended: Problems if an entry has one.
Exit runCatalogue(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 1> valued = {"--examples"};
	const Arguments arguments(args, valued, {});
	const std::vector<std::string>& positional = arguments.positional();
	if(positional.size() != 2 || (positional[0] != "check" && positional[0] != "refresh"))
		throw UsageError("catalogue check <folder> [--examples DIR] | catalogue refresh <folder>");
	const fs::path folder = positional[1];
	if(positional[0] == "refresh") {
		const fs::path file = notation::namedDocument(folder, "index");
		const std::string text = readFile(file);
		json index;
		try {
			index = notation::readData(text, file);
		} catch(const notation::NotationError& error) {
			throw FileProblem(error.what()); // which names the file
		} catch(const std::exception& error) {
			throw FileProblem(file.string() + ": isn't JSON (" + error.what() + ")");
		}
		if(index.contains("signature")) throw FileProblem(file.string() + ": is signed: sign it again to refresh it");
		refreshReleases(index, folder);
		writeDocument(file, index, text);
		std::cerr << file.string() << ": digests and sizes written\n";
		return Exit::Success;
	}
	std::error_code error;
	const fs::path real = fs::weakly_canonical(fs::absolute(folder), error);
	const fs::path examples = arguments.value("--examples").value_or((real.parent_path() / "examples").string());
	return checkCatalogue(folder, examples);
}

} // namespace

Command catalogueCommand() {
	return {"catalogue", "check <folder> [--examples DIR] | refresh <folder>",
	        "Check a catalogue's folder: each entry reads, fits its app in examples/, plays its proof, adds no "
	        "capability, "
	        "holds no path or key and has a licence, and the index's digests match; refresh writes them",
	        runCatalogue};
}

} // namespace affresco::cli
