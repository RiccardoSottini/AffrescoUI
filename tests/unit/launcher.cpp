/// @file
/// What the Launcher (examples/launcher) stands on, headless: an `fs` copy from another granted root (binary
/// files, left-out names, a merge, read-only roots), the app-programs grant's rule (Grants.hpp) and detached runs; then
/// the Launcher itself on temporary folders: an app created blank and from an example, listed, duplicated and deleted,
/// and one exported to a file and installed from it through the packages service.

#include "Helpers.hpp"
#include "HistoryFiles.hpp" // TemporaryFolder

#include <affresco/PackagesProvider.hpp>
#include <affresco/affresco.hpp>
#include <affresco/automation/Scenarios.hpp>
#include <affresco/services/Grants.hpp>
#include <affresco/services/ServiceRegistry.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using affresco::json;
using affresco::test::TemporaryFolder;
namespace automation = affresco::automation;
namespace services = affresco::services;
namespace fs = std::filesystem;

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

namespace {

/// Writes a file, making its folder.
/// @param file The file.
/// @param bytes What it holds.
void writeFile(const fs::path& file, const std::string& bytes) {
	fs::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << bytes;
}

/// Reads a whole file.
/// @param file The file.
/// @return Its bytes.
std::string readFile(const fs::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

/// Plays scenarios on a document, headless, with a host's grants.
/// @param scenarios The scenarios (a JSON list).
/// @param screen The screen file they play (its folder resolves the document's relative files).
/// @param document The document, or empty for the screen file's own.
/// @param grant Grants what the screen uses, before it is built.
/// @return The report.
automation::Report play(const json& scenarios, const fs::path& screen, const std::string& document,
                        const std::function<void(affresco::Screen&)>& grant) {
	const json file = {{"version", 2}, {"screen", screen.filename().string()}, {"scenarios", scenarios}};
	automation::Options options;
	options.pictures = false;
	if(!document.empty()) options.document = document;
	options.prepare = grant;
	return automation::run(automation::ScenarioFile::parse(file.dump(), screen.parent_path() / "test.scenarios.json"),
	                       options);
}

/// A screen that copies from a read-only root into another.
constexpr const char* copyScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"services": {
		"source": { "provider": "fs", "root": "source", "readOnly": true },
		"target": { "provider": "fs", "root": "target", "copyFrom": ["source"] },
		"writable": { "provider": "fs", "root": "source" }
	},
	"state": { "copied": "", "errors": [] },
	"actions": {
		"copy": [{ "invoke": "target.copy", "with": { "from": "source", "path": "app", "to": "app", "exclude": ["*.cpp", ".*"] },
		           "onDone": [{ "set": "state.copied", "to": "{{result.path}}" }] }],
		"merge": [{ "invoke": "target.copy", "with": { "from": "source", "path": "shared", "to": "shared", "merge": true } }],
		"refused": [
			{ "invoke": "target.copy", "with": { "from": "source", "path": "app", "to": "app" },
			  "onError": [{ "set": "state.errors", "to": "{{concat(state.errors, [error.code])}}" }] },
			{ "invoke": "target.copy", "with": { "from": "source", "path": "../outside.txt", "to": "x.txt" },
			  "onError": [{ "set": "state.errors", "to": "{{concat(state.errors, [error.code])}}" }] },
			{ "invoke": "target.copy", "with": { "from": "elsewhere", "path": "app", "to": "y" },
			  "onError": [{ "set": "state.errors", "to": "{{concat(state.errors, [error.code])}}" }] },
			{ "invoke": "source.write", "with": { "path": "new.txt", "text": "x" },
			  "onError": [{ "set": "state.errors", "to": "{{concat(state.errors, [error.code])}}" }] },
			{ "invoke": "writable.write", "with": { "path": "new.txt", "text": "x" },
			  "onError": [{ "set": "state.errors", "to": "{{concat(state.errors, [error.code])}}" }] }
		]
	},
	"root": { "type": "label", "text": "" }
})json";

} // namespace

TEST_CASE(
    "launcher: fs copies from another root, without the names left out, merges, and never writes a read-only root") {
	const TemporaryFolder folder;
	const fs::path source = folder.path() / "source", target = folder.path() / "target";
	writeFile(source / "app" / "index.screen.json", "{}");
	writeFile(source / "app" / "Native.cpp", "int main() {}");
	writeFile(source / "app" / ".DS_Store", "x");
	writeFile(source / "app" / "covers" / "a.png", std::string("\x89PNG\0\x01\x02", 7)); // binary, a NUL inside
	writeFile(source / "shared" / "font.ttf", "new font");
	writeFile(source / "shared" / "same.txt", "kept");
	writeFile(source / "app" / "run.sh", "#!/bin/sh\n");
	fs::permissions(source / "app" / "run.sh", fs::perms::owner_all | fs::perms::group_all | fs::perms::others_all);
#ifndef _WIN32
	fs::create_symlink("/bin/sh", source / "app" / "shell");
#endif
	writeFile(folder.path() / "outside.txt", "secret");
	writeFile(target / "shared" / "font.ttf", "old font");
	writeFile(target / "shared" / "mine.txt", "mine");
	fs::last_write_time(target / "shared" / "font.ttf",
	                    fs::last_write_time(source / "shared" / "font.ttf") - std::chrono::hours(1));
	writeFile(target / "shared" / "same.txt", "newer here");
	fs::last_write_time(target / "shared" / "same.txt",
	                    fs::last_write_time(source / "shared" / "same.txt") + std::chrono::hours(1));
	const json scenarios = json::array(
	    {{{"name", "copy"},
		  {"steps",
		   {{{"action", "copy"}},
		    {{"expect", {{"state", "copied"}, {"is", "app"}}}},
		    {{"action", "merge"}},
		    {{"action", "refused"}},
		    {{"expect", {{"state", "errors"}, {"is", {"exists", "refused", "refused", "notFound", "refused"}}}}}}}}});
	const automation::Report report =
	    play(scenarios, folder.path() / "test.screen.json", copyScreen, [&](affresco::Screen& screen) {
		    screen.services().addRoot("source", source, true);
		    screen.services().addRoot("target", target);
	    });
	INFO(report.text());
	CHECK(report.failed() == 0);
	CHECK(readFile(target / "app" / "index.screen.json") == "{}");
	CHECK(readFile(target / "app" / "covers" / "a.png") == std::string("\x89PNG\0\x01\x02", 7));
	CHECK_FALSE(fs::exists(target / "app" / "Native.cpp"));
	CHECK_FALSE(fs::exists(target / "app" / ".DS_Store"));
	CHECK(readFile(target / "app" / "run.sh") == "#!/bin/sh\n");
#ifndef _WIN32
	// Nothing copied from another root can be run: no execute bit, no write for the others, and no link
	const fs::perms runnable = fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec |
	                           fs::perms::group_write | fs::perms::others_write;
	CHECK((fs::status(target / "app" / "run.sh").permissions() & runnable) == fs::perms::none);
	CHECK((fs::status(target / "app" / "index.screen.json").permissions() & runnable) == fs::perms::none);
	CHECK_FALSE(fs::exists(fs::symlink_status(target / "app" / "shell")));
#endif
	CHECK(readFile(target / "shared" / "font.ttf") == "new font");   // older there: replaced
	CHECK(readFile(target / "shared" / "same.txt") == "newer here"); // newer there: kept
	CHECK(readFile(target / "shared" / "mine.txt") == "mine");       // only there: kept
	CHECK_FALSE(fs::exists(target / "x.txt"));
	CHECK_FALSE(fs::exists(source / "new.txt"));
}

TEST_CASE("launcher: an example's json and lisp folders have a socket each, so both can be open") {
	const TemporaryFolder folder;
	const fs::path examples = folder.path() / "examples";
	writeFile(folder.path() / "bin" /
	              ("affrescoui_launcher" + std::string(
#ifdef _WIN32
	                                           ".exe"
#else
	                                           ""
#endif
	                                           )),
	          "");
	writeFile(examples / "flow" / "json" / "app.json", "{}");
	writeFile(examples / "flow" / "lisp" / "app.json", "{}");
	services::AppPrograms grant;
	grant.folder = folder.path() / "bin";
	grant.programs = {{"affrescoui_launcher", true, true}};
	grant.roots = {{"examples", fs::canonical(examples)}};
	grant.dataDirectory = folder.path() / "data";
	grant.socketDirectory = folder.path() / "sockets";
	const services::ProcessShaper shape = services::appProgramsShaper(grant);
	for(const std::string notation : {"json", "lisp"}) {
		services::ProcessRun run{{"affrescoui_launcher", "examples:flow/" + notation}, {}, "/bin/false"};
		REQUIRE_FALSE(shape(run));
		CHECK(run.arguments.back() == (folder.path() / "sockets" / ("examples-flow-" + notation)).string());
	}
}

TEST_CASE("launcher: every app its list names opens from its folder, a program among them") {
	const TemporaryFolder folder;
#ifdef _WIN32
	const std::string exe = ".exe"; // a program's file there
#else
	const std::string exe;
#endif
	writeFile(folder.path() / "bin" / ("affrescoui_launcher" + exe), "");
	const fs::path examples = fs::canonical(AFFRESCOUI_EXAMPLES_DIRECTORY);
	services::AppPrograms grant;
	grant.folder = folder.path() / "bin";
	grant.programs = {{"affrescoui_launcher", true, true}};
	grant.roots = {{"examples", examples}};
	grant.dataDirectory = folder.path() / "data";
	grant.socketDirectory = folder.path() / "sockets";
	const services::ProcessShaper shape = services::appProgramsShaper(grant);
	std::ifstream file(examples / "launcher" / "json" / "apps.json", std::ios::binary);
	const affresco::json apps = affresco::json::parse(file);
	std::vector<std::string> opened;
	for(const affresco::json& app : apps["state"]["examples"]) {
		if(app.value("program", "") != "host") continue;
		// Each opens in the notation Settings choose, json or lisp, unless its entry pins the only one it has
		const std::vector<std::string> notations = app.contains("notation")
		                                               ? std::vector<std::string>{app["notation"].get<std::string>()}
		                                               : std::vector<std::string>{"json", "lisp"};
		for(const std::string& notation : notations) {
			const std::string name = app["folder"].get<std::string>() + "/" + notation;
			services::ProcessRun run{{"affrescoui_launcher", "examples:" + name}, {}, "/bin/false"};
			CAPTURE(name);
			CHECK_FALSE(shape(run));
			CHECK(run.arguments.front() == fs::path(examples / name).make_preferred().string());
			opened.push_back(name);
		}
	}
	// The apps written as programs open from either folder; Calamaio, Lisp only, from its lisp folder whatever the
	// setting says
	CHECK(std::ranges::find(opened, "flow/json") != opened.end());
	CHECK(std::ranges::find(opened, "flow/lisp") != opened.end());
	CHECK(std::ranges::find(opened, "streak/json") != opened.end());
	CHECK(std::ranges::find(opened, "calamaio/lisp") != opened.end());
	CHECK(std::ranges::find(opened, "calamaio/json") == opened.end());
	for(const affresco::json& app : apps["state"]["examples"]) {
		// A pin for exactly the apps with no json folder, so none opens a folder that isn't there
		CAPTURE(app["folder"].get<std::string>());
		const bool pinned = app.value("notation", "json") == "lisp";
		CHECK(fs::exists(examples / app["folder"].get<std::string>() / "json") != pinned);
		CHECK(fs::exists(examples / app["folder"].get<std::string>() / "lisp"));
	}
}

TEST_CASE("launcher: the app-programs grant starts only its programs, on screens inside its roots") {
	const TemporaryFolder folder;
	const fs::path programs = folder.path() / "bin", examples = folder.path() / "examples";
#ifdef _WIN32
	const std::string exe = ".exe"; // a program's file there
#else
	const std::string exe;
#endif
	writeFile(programs / ("affrescoui_launcher" + exe), "");
	writeFile(programs / "examples" / "tool" / ("affrescoui_tool" + exe), ""); // a build tree's place for it
	writeFile(examples / "flow" / "index.screen.json", "{}");
	writeFile(examples / "flow" / "notes.txt", "");
	writeFile(folder.path() / "outside.screen.json", "{}");
	services::AppPrograms grant;
	grant.folder = programs;
	grant.programs = {
	    {"affrescoui_launcher", true, true}, {"affrescoui_tool", false, false}, {"affrescoui_gone", false, false}};
	grant.roots = {{"examples", fs::canonical(examples)}};
	grant.dataDirectory = folder.path() / "data";
	grant.socketDirectory = folder.path() / "sockets";
	grant.reveal = true;
	const services::ProcessShaper shape = services::appProgramsShaper(grant);
	const auto shaped = [&](std::vector<std::string> arguments) {
		services::ProcessRun run{std::move(arguments), {}, "/bin/false"};
		const std::optional<std::string> refused = shape(run);
		return refused ? std::optional<services::ProcessRun>() : std::optional<services::ProcessRun>(run);
	};

	const auto host = shaped({"affrescoui_launcher", "examples:flow/index.screen.json", "--ask", "Make it blue"});
	REQUIRE(host);
	CHECK(host->program == programs / ("affrescoui_launcher" + exe));
	const std::string screen = (fs::canonical(examples) / "flow" / "index.screen.json").string();
	CHECK(host->arguments == std::vector<std::string>{screen, "--ask", "Make it blue", "--data",
	                                                  (folder.path() / "data").string(), "--socket",
	                                                  (folder.path() / "sockets" / "examples-flow").string()});
	const auto tool = shaped({"affrescoui_tool"});
	REQUIRE(tool);
	CHECK(tool->program == programs / "examples" / "tool" / ("affrescoui_tool" + exe));
	CHECK(tool->arguments.back() == (folder.path() / "sockets" / "tool").string());

	CHECK_FALSE(shaped({}));
	CHECK_FALSE(shaped({"sh", "-c", "true"}));                                       // not one of its programs
	CHECK_FALSE(shaped({"affrescoui_gone"}));                                        // not there
	CHECK_FALSE(shaped({"affrescoui_launcher"}));                                    // no screen
	CHECK_FALSE(shaped({"affrescoui_launcher", "examples:../outside.screen.json"})); // outside the root
	CHECK_FALSE(shaped({"affrescoui_launcher", "/etc/passwd"}));                     // no root named
	CHECK_FALSE(shaped({"affrescoui_launcher", "nowhere:flow/index.screen.json"}));  // not one of its roots
	CHECK_FALSE(shaped({"affrescoui_launcher", "examples:flow/notes.txt"}));         // not a screen
	writeFile(examples / "flow" / "app.json", "{}");
	const auto app = shaped({"affrescoui_launcher", "examples:flow"}); // an app's folder
	REQUIRE(app);
	CHECK(app->arguments.front() == (fs::canonical(examples) / "flow").string());
	CHECK(app->arguments.back() == (folder.path() / "sockets" / "examples-flow").string());
	CHECK(shaped({"affrescoui_launcher", "examples:flow/app.json"}));
	CHECK_FALSE(shaped({"affrescoui_launcher", "examples:."})); // a folder without an app.json
	fs::remove(examples / "flow" / "app.json");
	CHECK_FALSE(shaped({"affrescoui_launcher", "examples:flow"}));
	CHECK_FALSE(
	    shaped({"affrescoui_launcher", "examples:flow/index.screen.json", "--data", "/tmp"})); // its own flags only
	CHECK_FALSE(shaped({"affrescoui_tool", "--ask", "hello"})); // it takes no first request
	CHECK_FALSE(shaped({"affrescoui_launcher", "examples:flow/index.screen.json", "--ask", std::string(5000, 'a')}));
	CHECK_FALSE(shaped({"reveal", "examples:flow/index.screen.json"})); // a folder only
	CHECK_FALSE(shaped({"reveal", "examples:.."}));
#ifdef __APPLE__
	const auto reveal = shaped({"reveal", "examples:flow"});
	REQUIRE(reveal);
	CHECK(reveal->program == "/usr/bin/open");
	CHECK(reveal->arguments == std::vector<std::string>{"-R", (fs::canonical(examples) / "flow").string()});
	fs::create_directories(examples / "Bundle" / "Contents");
	writeFile(examples / "Bundle" / "Contents" / "Info.plist", "");
	CHECK_FALSE(shaped({"reveal", "examples:Bundle"})); // a bundle without an extension is opened, never shown
#endif
	fs::create_directories(examples / "Tool.app");
	CHECK_FALSE(shaped({"reveal", "examples:Tool.app"})); // a name with an extension: a package, perhaps
#ifndef _WIN32
	fs::create_directory_symlink(examples / "flow", examples / "link");
	CHECK_FALSE(shaped({"reveal", "examples:link"}));         // a link, though to a folder inside
	CHECK_FALSE(shaped({"reveal", "examples:link/../flow"})); // nor through one
#endif
}

TEST_CASE("launcher: the app-programs grant refuses roots that overlap, resolved") {
	const TemporaryFolder folder;
	const fs::path examples = folder.path() / "examples", apps = folder.path() / "apps";
	fs::create_directories(examples / "inner");
	fs::create_directories(apps);
	CHECK(services::rootsOverlap(examples, examples / "inner"));
	CHECK(services::rootsOverlap(examples / "inner", examples));
	CHECK(services::rootsOverlap(examples / "inner" / "..", examples));
	CHECK_FALSE(services::rootsOverlap(examples, apps));
	CHECK_FALSE(services::rootsOverlap(folder.path() / "ex", examples)); // a common prefix isn't a parent
#ifndef _WIN32
	fs::create_directory_symlink(examples / "inner", folder.path() / "alias");
	CHECK(services::rootsOverlap(folder.path() / "alias", examples)); // through a link
#endif
	services::ServiceRegistry registry;
	services::AppPrograms programs;
	programs.folder = folder.path();
	programs.dataDirectory = folder.path() / "data";
	programs.socketDirectory = folder.path() / "sockets";
	programs.roots = {{"examples", examples}, {"apps", examples / "inner"}};
	const std::optional<std::string> refused = services::grantAppPrograms(registry, "affresco", programs);
	REQUIRE(refused);
	CHECK(refused->find("overlap") != std::string::npos);
	programs.roots = {{"examples", examples}, {"apps", apps}};
	CHECK_FALSE(services::grantAppPrograms(registry, "affresco", programs));
}

TEST_CASE("launcher: a read-only root is refused to the providers that run programs in it") {
	const TemporaryFolder folder;
	services::ServiceRegistry registry;
	registry.addRoot("examples", folder.path(), true);
#ifdef _WIN32
	registry.allowProcess("true", services::loginShell()); // cmd.exe: never started, a program by its absolute path
#else
	registry.allowProcess("true", "/usr/bin/true");
#endif
	const std::vector<std::string> refused =
	    registry.load({{"files", {{"provider", "fs"}, {"root", "examples"}, {"readOnly", true}}},
		               {"writes", {{"provider", "fs"}, {"root", "examples"}}},
		               {"search", {{"provider", "search"}, {"root", "examples"}}},
		               {"run", {{"provider", "process"}, {"process", "true"}, {"root", "examples"}}}});
	const json status = registry.status();
	INFO(status.dump());
	CHECK(refused.size() == 2);
	CHECK(status["files"]["state"] != "refused");
	CHECK(status["search"]["state"] != "refused");
	CHECK(status["writes"]["state"] == "refused");
	CHECK(status["run"]["state"] == "refused");
	CHECK(status["run"].dump().find("only fs, watch and search may use it") != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("launcher: a detached run is started, gives its pid, and takes no input") {
	const TemporaryFolder folder;
	constexpr const char* screen = R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"services": { "start": { "provider": "process", "process": "touch" } },
		"state": { "pid": 0, "error": "" },
		"actions": {
			"start": [{ "invoke": "start.run", "onDone": [{ "set": "state.pid", "to": "{{result.pid}}" }] }],
			"input": [{ "invoke": "start.run", "with": { "input": "x" }, "onError": [{ "set": "state.error", "to": "{{error.code}}" }] }]
		},
		"root": { "type": "label", "text": "" }
	})json";
	const fs::path touched = folder.path() / "touched";
	const json scenarios = json::array(
	    {{{"name", "detached"},
		  {"steps",
		   {{{"action", "start"}}, {{"action", "input"}}, {{"expect", {{"state", "error"}, {"is", "refused"}}}}}}}});
	const automation::Report report =
	    play(scenarios, folder.path() / "test.screen.json", screen, [&](affresco::Screen& played) {
		    services::ProcessGrant grant{"/usr/bin/touch", {touched.string()}, std::nullopt, {}, true};
		    played.services().allowProcess("touch", std::move(grant));
	    });
	INFO(report.text());
	CHECK(report.failed() == 0);
	// Waited for until it shows, up to 10 s (longer in a Debug or sanitizer build; before, 2 s a loaded machine missed)
	const auto deadline =
	    std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	                                           std::chrono::duration<double>(affresco::test::timeLimit(10.0)));
	while(!fs::exists(touched) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	CHECK(fs::exists(touched)); // it ran, though nothing waited for it
}
#endif

TEST_CASE("launcher: a detached run the host carries out itself starts nothing, and its result says so") {
	const TemporaryFolder folder;
	const fs::path programs = folder.path() / "bin", examples = folder.path() / "examples";
#ifdef _WIN32
	const std::string exe = ".exe"; // a program's file there
#else
	const std::string exe;
#endif
	writeFile(programs / ("affrescoui_launcher" + exe), "");
	writeFile(examples / "flow" / "index.screen.json", "{}");
	constexpr const char* screen = R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"services": { "launch": { "provider": "process", "process": "affresco" } },
		"state": { "handled": false, "pid": null, "error": "", "message": "" },
		"actions": {
			"open": [{ "invoke": "launch.run", "with": { "arguments": ["affrescoui_launcher", "examples:flow/index.screen.json", "--ask", "Hi"] },
			           "onDone": [{ "set": "state.handled", "to": "{{result.handled}}" }, { "set": "state.pid", "to": "{{result.pid ?? null}}" }],
			           "onError": [{ "set": "state.error", "to": "{{error.code}}" }] }],
			"outside": [{ "invoke": "launch.run", "with": { "arguments": ["affrescoui_launcher", "examples:../x.screen.json"] },
			              "onError": [{ "set": "state.error", "to": "{{error.code}}" }] }],
			"broken": [{ "invoke": "launch.run", "with": { "arguments": ["affrescoui_launcher", "examples:flow/index.screen.json"] },
			             "onError": [{ "set": "state.error", "to": "{{error.code}}" }, { "set": "state.message", "to": "{{error.message}}" }] }]
		},
		"root": { "type": "label", "text": "" }
	})json";
	std::vector<services::ProcessRun> seen;
	bool fail = false;
	const auto grant = [&](affresco::Screen& played) {
		services::AppPrograms granted;
		granted.folder = programs;
		granted.programs = {{"affrescoui_launcher", true, true}};
		granted.roots = {{"examples", examples}};
		granted.dataDirectory = folder.path() / "data";
		granted.socketDirectory = folder.path() / "sockets";
		granted.handle = [&](const services::ProcessRun& run) {
			if(fail) throw std::runtime_error("the app can't be read");
			seen.push_back(run);
			return true;
		};
		REQUIRE_FALSE(services::grantAppPrograms(played.services(), "affresco", std::move(granted)));
	};
	const json opened = json::array({{{"name", "handled"},
	                                  {"steps",
	                                   {{{"action", "open"}},
	                                    {{"expect", {{"state", "handled"}, {"is", true}}}},
	                                    {{"expect", {{"state", "pid"}, {"is", nullptr}}}},
	                                    {{"expect", {{"state", "error"}, {"is", ""}}}}}}}});
	automation::Report report = play(opened, folder.path() / "test.screen.json", screen, grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	REQUIRE(seen.size() == 1); // the rule shaped it first: the program, the app, and its own folders
	CHECK(seen[0].program == programs / ("affrescoui_launcher" + exe));
	CHECK(seen[0].arguments ==
	      std::vector<std::string>{(fs::canonical(examples) / "flow" / "index.screen.json").string(), "--ask", "Hi",
	                               "--data", (folder.path() / "data").string(), "--socket",
	                               (folder.path() / "sockets" / "examples-flow").string()});

	// A run the rule refuses never reaches the host; one the host can't carry out fails with its reason
	seen.clear();
	fail = true;
	const json refused = json::array({{{"name", "refused"},
	                                   {"steps",
	                                    {{{"action", "outside"}},
	                                     {{"expect", {{"state", "error"}, {"is", "refused"}}}},
	                                     {{"action", "broken"}},
	                                     {{"expect", {{"state", "error"}, {"is", "failed"}}}},
	                                     {{"expect", {{"state", "message"}, {"is", "the app can't be read"}}}}}}}});
	report = play(refused, folder.path() / "test.screen.json", screen, grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	CHECK(seen.empty());
}

#ifndef _WIN32
TEST_CASE("launcher: a detached run the host leaves to its program, as a folder shown, starts it") {
	const TemporaryFolder folder;
	constexpr const char* screen = R"json({
		"format": "affrescoui-screen",
		"version": 2,
		"services": { "start": { "provider": "process", "process": "touch" } },
		"state": { "pid": 0 },
		"actions": { "start": [{ "invoke": "start.run", "onDone": [{ "set": "state.pid", "to": "{{result.pid}}" }] }] },
		"root": { "type": "label", "text": "" }
	})json";
	const fs::path touched = folder.path() / "touched";
	int asked = 0;
	const json scenarios = json::array({{{"name", "left"}, {"steps", {{{"action", "start"}}}}}});
	const automation::Report report =
	    play(scenarios, folder.path() / "test.screen.json", screen, [&](affresco::Screen& played) {
		    services::ProcessGrant grant{"/usr/bin/touch", {touched.string()}, std::nullopt, {}, true};
		    grant.handle = [&](const services::ProcessRun& run) {
			    ++asked;
			    CHECK(run.program == "/usr/bin/touch");
			    CHECK(run.arguments == std::vector<std::string>{touched.string()});
			    return false; // not one the host opens itself
		    };
		    played.services().allowProcess("touch", std::move(grant));
	    });
	INFO(report.text());
	CHECK(report.failed() == 0);
	CHECK(asked == 1);
	const auto deadline =
	    std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
	                                           std::chrono::duration<double>(affresco::test::timeLimit(10.0)));
	while(!fs::exists(touched) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	CHECK(fs::exists(touched)); // started, as without a handler
}
#endif

TEST_CASE("launcher: a blank app is a program, named, listed, duplicated and opened where it is") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	fs::create_directories(apps);
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("examples", examples, true);
		screen.services().addRoot("apps", apps);
	};
	const json scenarios = json::parse(R"json([{ "name": "create", "steps": [
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "The \"garden\" planner" },
		{ "key": "enter" },
		{ "wait": 10 },
		{ "expect": { "state": "create.error", "is": "" } },
		{ "expect": { "state": "mine[0].id", "is": "the-garden-planner" } },
		{ "expect": { "state": "mine[0].sub", "is": "/index.screen.lisp" } },
		{ "action": "launcher.refresh" },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 1 } },
		{ "expect": { "state": "mine[0].name", "is": "The \"garden\" planner" } },
		{ "click": { "role": "button", "name": "Duplicate The \"garden\" planner" } },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 2 } }
	] }])json");
	const automation::Report report = play(scenarios, examples / "launcher" / "lisp" / "index.screen.lisp", "", grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	const fs::path made = apps / "the-garden-planner" / "index.screen.lisp";
	const std::string program = readFile(made);
	CHECK(program.contains(R"(:title "The \"garden\" planner")"));
	CHECK(readFile(apps / "the-garden-planner-copy" / "index.screen.lisp").contains("planner (copy)"));
	CHECK(fs::exists(apps / "shared" / "addons" / "assistant" / "assistant.lisp"));
	// The new app opens where it is: its includes and fonts are found in the shared folder beside it
	const json opened = json::parse(R"json([{ "name": "open", "steps": [
		{ "expect": { "node": "#welcomeTitle", "text": "The \"garden\" planner" } }
	] }])json");
	const automation::Report built = play(opened, made, "", nullptr);
	INFO(built.text());
	CHECK(built.failed() == 0);
}

TEST_CASE("launcher: an app is created blank and from an example, listed, duplicated and deleted") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	fs::create_directories(apps);
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("examples", examples, true);
		screen.services().addRoot("apps", apps);
		services::AppPrograms programs; // none there: opening fails, and the app is made all the same
		programs.folder = folder.path() / "no-programs";
		programs.programs = {{"affrescoui_launcher", true, true}};
		programs.roots = {{"examples", examples}, {"apps", apps}};
		programs.dataDirectory = folder.path() / "data";
		programs.socketDirectory = folder.path() / "sockets";
		REQUIRE_FALSE(services::grantAppPrograms(screen.services(), "affresco", programs));
	};
	const json scenarios = json::parse(R"json([{ "name": "create", "steps": [
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "Garden planner" },
		{ "key": "enter" },
		{ "wait": 10 },
		{ "expect": { "state": "page", "is": "mine" } },
		{ "expect": { "state": "mine[0].id", "is": "garden-planner" } },
		{ "expect": { "state": "mine[0].name", "is": "Garden planner" } },
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "Team board" },
		{ "click": { "role": "radio", "name": "Flow" } },
		{ "key": "mod+enter" },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 2 } },
		{ "click": { "role": "button", "name": "Duplicate Garden planner" } },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 3 } },
		{ "click": { "role": "button", "name": "Delete Team board" } },
		{ "wait": 10 },
		{ "click": { "role": "button", "name": "Delete" } },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 2 } }
	] }])json");
	const automation::Report report = play(scenarios, examples / "launcher" / "json" / "index.screen.json", "", grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	const std::string blank = readFile(apps / "garden-planner" / "index.screen.json");
	CHECK(blank.contains("\"title\": \"Garden planner\""));
	CHECK_FALSE(blank.contains("\"New app\""));
	CHECK(readFile(apps / "garden-planner-copy" / "index.screen.json").contains("Garden planner (copy)"));
	CHECK_FALSE(fs::exists(apps / "team-board")); // deleted
	CHECK(fs::exists(apps / "shared" / "fonts" / "Roboto-Regular.ttf"));
	CHECK(fs::exists(apps / "shared" / "addons" / "assistant" / "assistant.json"));
	CHECK_FALSE(fs::exists(apps / "shared" / "CodeEditor.cpp"));
	CHECK_FALSE(fs::exists(apps / "shared" / "Assets.hpp"));
	// The new app loads where it is: its includes and fonts are found in the shared folder beside it
	CHECK_NOTHROW((void)affresco::Screen::fromString(blank, apps / "garden-planner"));
	// ...and builds in a window, where the properties are checked (a root with "dir" failed only there)
	const json opened = json::parse(R"json([{ "name": "open", "steps": [
		{ "expect": { "node": "#welcomeTitle", "text": "Garden planner" } }
	] }])json");
	const automation::Report built = play(opened, apps / "garden-planner" / "index.screen.json", "", nullptr);
	INFO(built.text());
	CHECK(built.failed() == 0);
}

TEST_CASE("launcher: a new app of an old one's name starts with none of its data, which is set aside, not erased") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	const fs::path data = folder.path() / "data";
	fs::create_directories(apps);
	// What apps of these names left, their folders deleted in Finder: a bare screen's and an app's, and another's
	const auto record = [](const fs::path& place) { return fs::weakly_canonical(place).string() + "\n"; };
	writeFile(data / "garden-planner.location", record(apps / "garden-planner" / "index.screen.json"));
	writeFile(data / "garden-planner.state.json", R"({"/assistant": "the old chat"})");
	writeFile(data / "apps" / "flow~0123456789ab" / "location", record(apps / "team-board" / "json"));
	writeFile(data / "apps" / "flow~0123456789ab" / "state.json", R"({"/assistant": "the old chat"})");
	writeFile(data / "apps" / "flow" / "location", record(examples / "flow" / "json"));
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("examples", examples, true);
		screen.services().addRoot("apps", apps);
		affresco::PackagesGrant packages; // the host's grant: it sets the data aside
		packages.roots = {{"examples", examples}, {"apps", apps}};
		packages.writable = "apps";
		packages.dataDirectory = data;
		screen.services().add(affresco::makePackagesProvider(std::move(packages)));
	};
	const json scenarios = json::parse(R"json([{ "name": "again", "steps": [
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "Garden planner" },
		{ "key": "enter" },
		{ "wait": 10 },
		{ "expect": { "state": "mine[0].id", "is": "garden-planner" } },
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "Team board" },
		{ "click": { "role": "radio", "name": "Flow" } },
		{ "key": "mod+enter" },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 2 } }
	] }])json");
	for(const char* notation : {"json", "lisp"}) {
		CAPTURE(notation);
		fs::remove_all(apps / "garden-planner");
		fs::remove_all(apps / "team-board");
		const fs::path launcher = examples / "launcher" / notation / (std::string("index.screen.") + notation);
		const automation::Report report = play(scenarios, launcher, "", grant);
		INFO(report.text());
		CHECK(report.failed() == 0);
		CHECK(fs::exists(apps / "garden-planner"));
		CHECK_FALSE(fs::exists(data / "garden-planner.state.json"));
		CHECK_FALSE(fs::exists(data / "apps" / "flow~0123456789ab"));
		CHECK(fs::exists(data / "apps" / "flow" / "location")); // the example's own stays
	}
	int aside = 0; // each kept beside, renamed
	for(const auto& entry : fs::directory_iterator(data))
		aside += entry.path().filename().string().starts_with("garden-planner.state.json.replaced-") ? 1 : 0;
	for(const auto& entry : fs::directory_iterator(data / "apps"))
		aside += entry.path().filename().string().starts_with("flow~0123456789ab.replaced-") ? 1 : 0;
	CHECK(aside == 2);
}

TEST_CASE("launcher: with Lisp chosen in Settings, an app is created from an example written as a program, listed, "
          "duplicated and opened") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	fs::create_directories(apps);
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("examples", examples, true);
		screen.services().addRoot("apps", apps);
	};
	const json scenarios = json::parse(R"json([{ "name": "create", "steps": [
		{ "key": "mod+comma" },
		{ "click": { "role": "radio", "name": "Lisp" } },
		{ "key": "mod+1" },
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "Team board" },
		{ "click": { "role": "radio", "name": "Flow" } },
		{ "key": "mod+enter" },
		{ "wait": 10 },
		{ "expect": { "state": "create.error", "is": "" } },
		{ "expect": { "state": "mine[0].id", "is": "team-board" } },
		{ "expect": { "state": "mine[0].sub", "is": "/lisp" } },
		{ "key": "mod+n" },
		{ "click": "#createName" },
		{ "type": "My habits" },
		{ "click": { "role": "radio", "name": "Streak" } },
		{ "key": "mod+enter" },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 2 } },
		{ "click": { "role": "button", "name": "Duplicate My habits" } },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 3 } },
		{ "action": "launcher.refresh" },
		{ "wait": 10 },
		{ "expect": { "state": "mine.length", "is": 3 } },
		{ "expect": { "state": "mineError", "is": "" } }
	] }])json");
	const automation::Report report = play(scenarios, examples / "launcher" / "json" / "index.screen.json", "", grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	// The copies are the programs' lisp folders: titled and named by a keyword edit, every other character as it was
	const fs::path board = apps / "team-board" / "lisp", habits = apps / "my-habits" / "lisp";
	const std::string boardScreen = readFile(board / "index.screen.lisp");
	CHECK(boardScreen.contains(":window {:title \"Team board\" :width 1280"));
	CHECK(boardScreen.size() == readFile(examples / "flow" / "lisp" / "index.screen.lisp").size() +
	                                std::string("Team board").size() -
	                                std::string("Flow: an AffrescoUI template").size());
	CHECK(fs::exists(board / "flow.lisp"));
	CHECK(readFile(board / "app.lisp").contains(":id \"team-board\"\n :name \"Team board\""));
	CHECK(readFile(habits / "app.lisp").contains(":id \"my-habits\"\n :name \"My habits\""));
	CHECK(readFile(apps / "my-habits-copy" / "lisp" / "app.lisp").contains(":name \"My habits (copy)\""));
	CHECK(readFile(apps / "my-habits-copy" / "lisp" / "index.screen.lisp").contains(":title \"My habits (copy)\""));
	CHECK(fs::exists(apps / "shared" / "addons" / "assistant" / "assistant.lisp"));
	// Each copy opens where it is, its program built: its includes and fonts found in the shared folder beside it
	const json opened = json::parse(R"json([{ "name": "open", "steps": [
		{ "expect": { "node": "#panel-root", "exists": true } }
	] }])json");
	const automation::Report boardOpened = play(opened, board / "index.screen.lisp", "", nullptr);
	INFO(boardOpened.text());
	CHECK(boardOpened.failed() == 0);
	const json openedHabits = json::parse(R"json([{ "name": "open", "steps": [
		{ "expect": { "node": "#root", "exists": true } }
	] }])json");
	const automation::Report habitsOpened = play(openedHabits, habits / "index.screen.lisp", "", nullptr);
	INFO(habitsOpened.text());
	CHECK(habitsOpened.failed() == 0);
}

TEST_CASE("launcher: with Lisp chosen, every example that starts an app makes one from its lisp folder that opens, "
          "titled") {
	const fs::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	std::ifstream file(examples / "launcher" / "json" / "apps.json", std::ios::binary);
	const json list = json::parse(file);
	int made = 0;
	for(const json& app : list["state"]["examples"]) {
		if(!app.value("starter", true)) continue;
		// An apps folder each: listing several copies of programs nests past 32 actions where calls end at once
		const TemporaryFolder folder;
		const fs::path apps = folder.path() / "AffrescoUI";
		fs::create_directories(apps);
		const auto grant = [&](affresco::Screen& screen) {
			screen.services().addRoot("examples", examples, true);
			screen.services().addRoot("apps", apps);
		};
		const std::string name = "Made from " + app["name"].get<std::string>();
		CAPTURE(name);
		const json steps = {json{{"revision", {{"message", "lisp"}, {"set", {{"/state/notation", "lisp"}}}}}},
		                    json{{"key", "mod+n"}}, json{{"click", "#createName"}}, json{{"type", name}},
		                    // its tile may be scrolled out of sight: chosen as a click on it chooses it
		                    json{{"revision", {{"message", "from"}, {"set", {{"/state/create/from", app["id"]}}}}}},
		                    json{{"key", "mod+enter"}}, json{{"wait", 10}},
		                    json{{"expect", {{"state", "create.error"}, {"is", ""}}}},
		                    json{{"expect", {{"state", "mine[0].sub"}, {"is", "/lisp"}}}},
		                    json{{"expect", {{"state", "mine[0].name"}, {"is", name}}}}};
		const json scenarios = json::array({{{"name", "create"}, {"steps", steps}}});
		const automation::Report report =
		    play(scenarios, examples / "launcher" / "json" / "index.screen.json", "", grant);
		INFO(report.text());
		CHECK(report.failed() == 0);
		// The copy is a lisp folder, with no json one, that opens as an app with its new window title
		std::string id = name;
		std::ranges::transform(id, id.begin(),
		                       [](char c) { return c == ' ' ? '-' : static_cast<char>(std::tolower(c)); });
		CHECK_FALSE(fs::exists(apps / id / "json"));
		REQUIRE(fs::exists(apps / id / "lisp" / "app.lisp"));
		const affresco::Screen copy =
		    affresco::Screen::fromApp(apps / id / "lisp", {}, affresco::Screen::History::InMemory);
		REQUIRE(copy.app() != nullptr);
		CHECK(copy.app()->id == id);
		CHECK(json::parse(copy.documentJson())["window"]["title"] == name);
		++made;
	}
	CHECK(made >= 11); // the programs (Flow, Streak, Quaderno, Haven, Tempo, Arcadia, Orrery, Tempera, Sinopia,
	                   // Modello) and Sign in, whose lisp folder is generated
}

TEST_CASE("launcher: an app is exported to a file, reviewed and installed from it as a new app, in both notations") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		const TemporaryFolder folder;
		const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
		writeFile(apps / "pocket-notes" / "app.json", R"({ "format": "affrescoui-app", "version": 1,
			"id": "pocket-notes", "name": "Pocket notes", "release": "1.0.0", "entry": "index.screen.json" })");
		writeFile(apps / "pocket-notes" / "index.screen.json", R"({ "format": "affrescoui-screen", "version": 2,
			"window": { "title": "Pocket notes" }, "root": { "type": "label", "id": "title", "text": "Notes" } })");
		const auto grant = [&](affresco::Screen& screen) {
			screen.services().addRoot("examples", examples, true);
			screen.services().addRoot("apps", apps);
			affresco::PackagesGrant packages;
			packages.roots = {{"examples", examples}, {"apps", apps}};
			packages.writable = "apps";
			packages.dataDirectory = folder.path() / "data";
			screen.services().add(affresco::makePackagesProvider(std::move(packages)));
			screen.allowFileDialogs(true);
		};
		const json scenarios = json::parse(R"json([{ "name": "share", "steps": [
			{ "key": "mod+2" },
			{ "wait": 10 },
			{ "expect": { "state": "mine[0].id", "is": "pocket-notes" } },
			{ "click": { "role": "button", "name": "Export Pocket notes to share" } },
			{ "wait": 10 },
			{ "expect": { "state": "exporting.open", "is": true } },
			{ "expect": { "state": "exporting.summary.kind", "is": "app" } },
			{ "expect": { "node": "#exportLine", "text": "The whole app: its files and pictures" } },
			{ "click": "#exportDescription" },
			{ "type": "Short notes." },
			{ "choose": "pocket.affresco.json" },
			{ "click": { "role": "button", "name": "Save…" } },
			{ "wait": 10 },
			{ "expect": { "state": "exporting.open", "is": false } },
			{ "expect": { "state": "toasts[0].message", "is": "Saved pocket.affresco.json." } },
			{ "click": { "role": "button", "name": "Install from a file" } },
			{ "wait": 10 },
			{ "expect": { "state": "page", "is": "install" } },
			{ "expect": { "state": "install.summary.kind", "is": "app" } },
			{ "expect": { "node": "#installAbout", "text": "Release 1.0.0 · Short notes." } },
			{ "click": "#installButton" },
			{ "wait": 10 },
			{ "expect": { "node": "#installNameHint", "text": "You have an app with that name already." } },
			{ "click": "#installName" },
			{ "type": " two" },
			{ "click": "#installButton" },
			{ "wait": 10 },
			{ "expect": { "state": "page", "is": "mine" } },
			{ "expect": { "state": "mine[0].id", "is": "pocket-notes-two" } },
			{ "expect": { "state": "mine[0].sub", "is": "/json" } }
		] }])json");
		const automation::Report report =
		    play(scenarios, examples / "launcher" / notation / ("index.screen." + notation), "", grant);
		INFO(report.text());
		CHECK(report.failed() == 0);
		const json manifest = json::parse(readFile(apps / "pocket-notes-two" / "json" / "app.json"), nullptr, false);
		CHECK(manifest.value("name", "") == "Pocket notes two");
		CHECK(readFile(apps / "pocket-notes" / "index.screen.json").contains("Pocket notes")); // the original as it was
	}
}

TEST_CASE("launcher attack: a file the service refuses, into a folder that holds something, makes nothing") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	writeFile(apps / "kept" / "note.txt", "mine");
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("apps", apps);
		affresco::PackagesGrant packages;
		packages.roots = {{"apps", apps}};
		packages.writable = "apps";
		packages.dataDirectory = folder.path() / "data";
		screen.services().add(affresco::makePackagesProvider(std::move(packages)));
	};
	// "kept" holds no app, so the screen's own name check lets it through: the service refuses it all the same
	const json steps = {json{{"action", "launcher.review"},
	                         {"event",
	                          {{"summary", {{"kind", "app"}, {"name", "Kept"}, {"problems", json::array()}}},
	                           {"package", {{"format", "affrescoui-package"}, {"kind", "app"}}}}}},
	                    json{{"wait", 0}},
	                    json{{"click", "#installButton"}},
	                    json{{"wait", 10}},
	                    json{{"expect", {{"state", "page"}, {"is", "install"}}}},
	                    json{{"expect", {{"state", "install.busy"}, {"is", false}}}}};
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		const automation::Report report =
		    play(json::array({{{"name", "install"}, {"steps", steps}}}),
			     examples / "launcher" / notation / ("index.screen." + notation), "", grant);
		INFO(report.text());
		CHECK(report.failed() == 0);
	}
	CHECK(readFile(apps / "kept" / "note.txt") == "mine");
	CHECK_FALSE(fs::exists(apps / "kept" / "app.json"));
	CHECK(std::distance(fs::directory_iterator(apps), fs::directory_iterator()) == 1);
}

// NOLINTEND(bugprone-unchecked-optional-access)

// A program's app.lisp names its entry, and duplicating one wrote the copy's title into the file it names: an app put
// in the folder with an :entry going up and into another app had that other app's file rewritten
TEST_CASE("launcher attack: duplicating an app whose entry leaves its folder writes nothing outside the copy") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	const std::string victim = "(defscreen main :window {:title \"Victim\"} (panel#root))\n";
	writeFile(apps / "victim" / "lisp" / "app.lisp",
	          "{:format affrescoui-app :version 1 :id victim :name \"Victim\" :entry index.screen.lisp}\n");
	for(const std::string entry : {"../../victim/lisp/index.screen.lisp", "../../victim/lisp/./index.screen.lisp"}) {
		CAPTURE(entry);
		writeFile(apps / "victim" / "lisp" / "index.screen.lisp", victim);
		writeFile(apps / "hostile" / "lisp" / "app.lisp",
		          R"({:format affrescoui-app :version 1 :id hostile :name "Hostile" :entry ")" + entry + "\"}\n");
		writeFile(apps / "hostile" / "lisp" / "index.screen.lisp",
		          "(defscreen main :window {:title \"Hostile\"} (panel#root))\n");
		const auto grant = [&](affresco::Screen& screen) {
			screen.services().addRoot("examples", examples, true);
			screen.services().addRoot("apps", apps);
		};
		const json scenarios = json::parse(R"json([{ "name": "duplicate", "steps": [
			{ "key": "mod+2" },
			{ "wait": 10 },
			{ "click": { "role": "button", "name": "Duplicate Hostile" } },
			{ "wait": 10 }
		] }])json");
		const automation::Report report =
		    play(scenarios, examples / "launcher" / "json" / "index.screen.json", "", grant);
		INFO(report.text());
		CHECK(readFile(apps / "victim" / "lisp" / "index.screen.lisp") == victim);
		// The copy is made, and titled where its own entry would be
		CHECK(readFile(apps / "hostile-copy" / "lisp" / "app.lisp").contains(":name \"Hostile (copy)\""));
		fs::remove_all(apps / "hostile-copy");
	}
}

// The new app's name is written into its program's text by a keyword edit: a name that closes the string and goes on
// as code stays the string's text, in its screen and in its app.lisp
TEST_CASE("launcher attack: a new app's name can't write code into the program it copies") {
	const TemporaryFolder folder;
	const fs::path apps = folder.path() / "AffrescoUI", examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	fs::create_directories(apps);
	const auto grant = [&](affresco::Screen& screen) {
		screen.services().addRoot("examples", examples, true);
		screen.services().addRoot("apps", apps);
	};
	const std::string name = R"(Evil" :id "x"} (call "hit") \" ~(call "hit") ;)";
	const json steps = {json{{"key", "mod+n"}},
	                    json{{"click", "#createName"}},
	                    json{{"type", name}},
	                    json{{"revision", {{"message", "lisp"}, {"set", {{"/state/notation", "lisp"}}}}}},
	                    json{{"revision", {{"message", "from"}, {"set", {{"/state/create/from", "flow"}}}}}},
	                    json{{"key", "mod+enter"}},
	                    json{{"wait", 10}},
	                    json{{"expect", {{"state", "create.error"}, {"is", ""}}}},
	                    json{{"expect", {{"state", "mine[0].name"}, {"is", name}}}}};
	const automation::Report report = play(json::array({{{"name", "create"}, {"steps", steps}}}),
	                                       examples / "launcher" / "json" / "index.screen.json", "", grant);
	INFO(report.text());
	CHECK(report.failed() == 0);
	int copies = 0;
	for(const auto& entry : fs::directory_iterator(apps)) {
		if(entry.path().filename() == "shared") continue;
		CAPTURE(entry.path().filename().string());
		affresco::Screen copy =
		    affresco::Screen::fromApp(entry.path() / "lisp", {}, affresco::Screen::History::InMemory);
		REQUIRE(copy.app() != nullptr);
		CHECK(copy.app()->name == name);
		CHECK(json::parse(copy.documentJson())["window"]["title"] == name);
		// Its program is Flow's, definition for definition: the name added none, and is only main's window title, text
		affresco::Screen flow =
		    affresco::Screen::fromApp(examples / "flow" / "lisp", {}, affresco::Screen::History::InMemory);
		json copied = copy.versions().sourceDocument().value("program", json());
		json original = flow.versions().sourceDocument().value("program", json());
		REQUIRE(copied.contains("index.screen.lisp"));
		CHECK(copied["index.screen.lisp"]["main"].get<std::string>().contains(":title " + json(name).dump()));
		copied["index.screen.lisp"].erase("main");
		original["index.screen.lisp"].erase("main");
		CHECK(copied == original);
		++copies;
	}
	CHECK(copies == 1);
}
