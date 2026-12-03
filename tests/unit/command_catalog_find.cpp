/// @file
/// @brief The catalog's one command (Runtime::command(), what a run's arguments are checked against) is exactly the
/// list's entry of that name, built alone: over every command of a large app, past the list's limit, and for a name
/// that isn't one.

#include "Headless.hpp"

#include <affresco/Screen.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <system_error>

namespace {

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

/// @brief A document built on a headless window.
struct App {
	ManualClock clock;                                                                ///< The window's clock.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< The window.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The history.
	affresco::format::Runtime runtime;                                                ///< The running screen.

	/// @brief Builds it.
	/// @param document The document.
	/// @param folder Its folder.
	App(const json& document, const std::filesystem::path& folder)
	    : repository(rules, document), runtime(repository, folder) {
		runtime.build(*window);
		window->render();
	}
};

/// @brief Checks that each command of an app's list is what command() finds by its name.
/// @param runtime The app.
/// @return How many commands were compared.
std::size_t compareEachCommand(const affresco::format::Runtime& runtime) {
	const json listed = runtime.commandList();
	for(const json& entry : listed) {
		const std::string name = entry["name"].get<std::string>();
		CAPTURE(name);
		const json found = runtime.command(name).value_or(json()); // none is null, never an entry
		CHECK(found == entry);
	}
	return listed.size();
}

/// @brief A data folder of its own, unique to this run, removed afterwards.
struct DataFolder {
	/// @brief Makes the folder's name.
	DataFolder()
	    : path(std::filesystem::temp_directory_path() /
		       ("affrescoui-command-find-test-" + std::to_string(std::random_device{}()))) {}
	DataFolder(const DataFolder&) = delete;
	DataFolder& operator=(const DataFolder&) = delete;
	/// @brief Removes it.
	~DataFolder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	std::filesystem::path path; ///< It.
};

} // namespace

TEST_CASE("format: a command found by its name is the list's entry, for every command of a large app") {
	const std::filesystem::path folder = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "forge" / "json";
	const DataFolder data; // the app's data goes there, never beside the example
	affresco::Screen screen =
	    affresco::Screen::fromFile(folder / "index.screen.json", data.path, affresco::Screen::History::InMemory);
	const App app(screen.versions().document(), folder);
	CHECK(compareEachCommand(app.runtime) > 100);
	CHECK_FALSE(app.runtime.command("no such command").has_value());
	CHECK_FALSE(app.runtime.command("").has_value());
}

TEST_CASE("format: a command found by its name counts the list's limit, as the list does") {
	json actions = json::object();
	for(int i = 0; i < 1100; ++i)
		actions["c" + std::to_string(i)] = {{"title", "Command " + std::to_string(10000 + i)},
		                                    {"arguments", {{"n", {{"type", "integer"}}}}},
		                                    {"do", json::array({{{"set", "state.done"}, {"to", true}}})}};
	const json document = {{"format", "affrescoui-screen"},
	                       {"version", 2},
	                       {"state", {{"done", false}}},
	                       {"actions", actions},
	                       {"root", {{"type", "column"}, {"id", "root"}}}};
	const App app(document, ".");
	CHECK(compareEachCommand(app.runtime) == 1024);
	CHECK(app.runtime.command("c1023").has_value());
	CHECK_FALSE(app.runtime.command("c1024").has_value()); // past the limit: no command, as the list says
	CHECK_FALSE(app.runtime.command("c1099").has_value());
	json arguments = {{"n", 1}};
	CHECK(app.runtime.checkCommandArguments("c1024", arguments) == "no command 'c1024'");
	CHECK_FALSE(app.runtime.checkCommandArguments("c3", arguments).has_value());
	json wrong = {{"n", "one"}};
	CHECK(app.runtime.checkCommandArguments("c3", wrong).has_value());
}
