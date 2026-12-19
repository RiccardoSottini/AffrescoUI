/// @file
/// The collections' lines of the outline on real apps: Flow, Arcadia, Tempo and the Launcher, in both notations, are
/// built in a window never shown; a peer's getDocument carries their collections (names, types, roles, counts, never
/// the items), and the agent's outline and outline map say each one once. With AFFRESCOUI_OUTLINE_REPLIES set to a
/// folder, each reply is written there as `<app>-<notation>.json` with the outline and outline map the agent reads,
/// to measure the outline's tokens and compare them with the MCP server's.

#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Portable.hpp>
#include <affresco/format/Shapes.hpp>
#include <affresco/intelligence/ScreenQueries.hpp>
#include <affresco/lisp/Document.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
namespace intelligence = affresco::intelligence;

namespace {

/// A file's text.
/// @param path The file.
/// @return Its text, empty if it can't be read.
std::string readText(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}

/// A folder of an example, loaded as the host opens it: an app whole, else its index screen.
/// @param folder E.g. examples/flow/json.
/// @return The screen, not built.
affresco::Screen loaded(const std::filesystem::path& folder) {
	if(std::filesystem::exists(folder / "app.json") || std::filesystem::exists(folder / "app.lisp"))
		return affresco::Screen::fromApp(folder, {}, affresco::Screen::History::InMemory);
	if(std::filesystem::exists(folder / "index.screen.json"))
		return affresco::Screen::fromString(readText(folder / "index.screen.json"), folder);
	const std::filesystem::path program = folder / "index.screen.lisp";
	return affresco::Screen::fromString(affresco::lisp::jsonText(readText(program), program), folder);
}

/// How many times a text holds another.
/// @param text The text.
/// @param part What to count.
/// @return How many times, not overlapping.
std::size_t occurrences(std::string_view text, std::string_view part) {
	std::size_t found = 0;
	for(std::size_t at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) ++found;
	return found;
}

/// The collections' notes an outline adds: each starts "· " (a lens adds a second, "· seen as").
/// @param with The outline with the collections.
/// @param without The same outline without them.
/// @return How many notes it adds.
std::size_t notesAdded(const std::string& with, const std::string& without) {
	return occurrences(with, "\u00b7 ") - occurrences(with, "\u00b7 seen as ") - occurrences(without, "\u00b7 ");
}

} // namespace

TEST_CASE("outline apps: real apps' getDocument carries their collections, and the outline says each once") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	const auto replies = affresco::environmentVariable("AFFRESCOUI_OUTLINE_REPLIES");
	for(const std::string app : {"flow", "arcadia", "tempo", "launcher"}) {
		std::set<std::size_t> counts; // the JSON app and its Lisp twin have as many collections
		for(const std::string notation : {"json", "lisp"}) {
			INFO(app, "/", notation);
			const ManualClock clock;
			const std::unique_ptr<affresco::Window> window = createHeadlessWindow(1280, 800, clock);
			affresco::test::MemoryChannel agent; // a channel outlives the screen it is connected to
			affresco::Screen screen = loaded(examples / app / notation);
			screen.setPlaceholderTypes(true);
			screen.build(*window);
			window->render();
			screen.connect(agent, "agent");
			agent.receive(R"({"type": "getDocument", "id": 1})");
			window->runDeferredTasks();
			const auto reply =
			    std::ranges::find_if(agent.sent, [](const json& one) { return one.value("id", 0) == 1; });
			REQUIRE(reply != agent.sent.end());
			REQUIRE(reply->value("type", "") == "document");

			// What the host infers, said by names, types, roles and counts: never an item
			const std::vector<affresco::format::Collection> collections = screen.collections();
			REQUIRE_FALSE(collections.empty());
			const json& said = reply->at("collections");
			REQUIRE(said.size() == std::min<std::size_t>(collections.size(), 64));
			counts.insert(said.size());
			for(std::size_t i = 0; i < said.size(); ++i) {
				CHECK(said[i].at("address") == collections[i].address);
				CHECK(said[i].at("count") == collections[i].shape.count);
				CHECK(
				    std::set<std::string>{"records", "series", "tree"}.contains(said[i].at("kind").get<std::string>()));
				CHECK_FALSE(said[i].contains("items"));
				CHECK(said[i].at("roles").size() <= 16);
			}

			// The outline and the outline map say each collection once: at its node, or under "collections:"
			json document = reply->at("document");
			document["state"] = reply->value("state", json::object());
			const std::string outline = intelligence::outline(document, {}, -1, said);
			CHECK(notesAdded(outline, intelligence::outline(document)) == said.size());
			const std::string map = intelligence::outlineMap(document, 2400, said);
			CHECK(notesAdded(map, intelligence::outlineMap(document, 2400)) == said.size());
			if(replies) {
				std::filesystem::create_directories(*replies);
				std::ofstream(std::filesystem::path(*replies) / std::format("{}-{}.json", app, notation))
				    << json{{"document", document}, {"collections", said}, {"outline", outline}, {"map", map}}.dump(1);
			}
		}
		INFO(app);
		CHECK(counts.size() == 1);
	}
}
