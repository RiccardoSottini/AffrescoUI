/// @file
/// The screen queries, one definition (modules/shared/mcp/src/bridge/ScreenQueries.cpp): every case of
/// tests/intelligence/queries.json, which the MCP server's test runs too, gives the same text here; the outline map
/// of a large screen; and the agent's outlineMap option, off (as before) and on, in its first message and get_screen,
/// which say what the screen's collections hold.

#include "AgentHarness.hpp"

#include <affresco/intelligence/Agent.hpp>
#include <affresco/intelligence/Intelligence.hpp>
#include <affresco/intelligence/ScreenQueries.hpp>

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <variant>
#include <vector>

using affresco::json;
namespace intelligence = affresco::intelligence;
namespace network = affresco::network;
using agentharness::DataFolder;
using agentharness::FakeNetwork;
using agentharness::FakeServer;
using agentharness::ThreadExecutor;
using agentharness::toolUse;

namespace {

/// tests/intelligence/queries.json, read once.
/// @return Its cases, documents and guide.
const json& queries() {
	static const json read = [] {
		std::ifstream file(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY).parent_path() / "tests" /
		                   "intelligence" / "queries.json");
		REQUIRE(file);
		return json::parse(file);
	}();
	return read;
}

/// A text without one last new line: the MCP server's queries end without one, the assistant's with one.
/// @param text The text.
/// @return It.
std::string ended(std::string text) {
	if(text.ends_with('\n')) text.pop_back();
	return text;
}

/// A text member of a case, or "".
/// @param item The case.
/// @param key The member.
/// @return It.
std::string textOf(const json& item, const char* key) {
	return item.contains(key) && item[key].is_string() ? item[key].get<std::string>() : std::string();
}

/// A case's query run by the assistant's ScreenQueries.
/// @param item The case.
/// @return Its text, or null when it gives none (no such topic).
json run(const json& item) {
	const std::string query = item["query"];
	const json& document =
	    item.contains("document") ? queries()["documents"][item["document"].get<std::string>()] : json();
	const int depth = item.contains("depth") ? item["depth"].get<int>() : -1;
	if(query == "outline")
		return ended(intelligence::outline(document, textOf(item, "at"), depth, json(), textOf(item, "form")));
	if(query == "outline_map")
		return ended(intelligence::outlineMap(document, item["most"].get<std::size_t>(), json(), textOf(item, "form")));
	if(query == "find_nodes")
		return ended(intelligence::findNodes(document, textOf(item, "type"), textOf(item, "text"),
		                                     textOf(item, "property"), item.value("value", json()),
		                                     item.value("limit", 20)));
	if(query == "node_at") return intelligence::compact(intelligence::nodeAt(document, textOf(item, "at"), depth));
	if(query == "format_guide") {
		const auto part = intelligence::formatGuide(queries()["guide"].get<std::string>(), textOf(item, "topic"));
		return part ? json(ended(*part)) : json();
	}
	FAIL("an unknown query: " << query);
	return {};
}

/// The agent on Anthropic, with a stand-in screen holding a document, and the outlineMap option given.
struct MapBench {
	DataFolder data;                                                     ///< intelligence.json.
	ThreadExecutor executor;                                             ///< The "main thread".
	std::shared_ptr<FakeServer> server = std::make_shared<FakeServer>(); ///< The provider.
	json document;                                                       ///< The screen's document.
	json collections;                                                    ///< What its lists hold, or null.
	std::string form;                                                    ///< The form shown, or "".
	std::vector<json> sent;                                              ///< What the agent sent the screen.
	std::unique_ptr<intelligence::ProviderAgent> agent;                  ///< The agent.

	/// Starts the agent.
	/// @param screen The screen's document.
	/// @param map The outlineMap option.
	/// @param inlineDocument The inlineDocument option.
	MapBench(json screen, std::size_t map, std::size_t inlineDocument) : document(std::move(screen)) {
		intelligence::Settings settings;
		settings.provider = "anthropic";
		settings.model = "claude-haiku-5-5";
		settings.save(data.path);
		const auto keys = std::make_shared<affresco::MemorySecretStore>();
		keys->write("intelligence/anthropic", "sk-ant-test-key");
		intelligence::AgentOptions options;
		options.dataDir = data.path;
		options.catalog = intelligence::Catalog::standard();
		options.guide = "# Format\nIntro.\n## Revisions\nCompact edits.\n";
		options.keys = keys;
		options.inlineDocument = inlineDocument;
		options.outlineMap = map;
		options.network = [server = server](affresco::Executor& runner) -> std::unique_ptr<network::Network> {
			return std::make_unique<FakeNetwork>(server, runner);
		};
		int turn = 0;
		server->answer = [turn](const network::Request&) mutable -> std::variant<std::string, network::Failure> {
			return turn++ == 0 ? toolUse("t1", "get_screen", {{"outline", true}})
			                   : toolUse("t2", "reply", {{"text", "Read it."}});
		};
		agent = std::make_unique<intelligence::ProviderAgent>(executor, std::move(options));
		agent->onMessage.connect([this](const std::string& line) { answer(json::parse(line)); });
	}
	MapBench(const MapBench&) = delete;
	MapBench& operator=(const MapBench&) = delete;
	MapBench(MapBench&&) = delete;
	MapBench& operator=(MapBench&&) = delete;
	/// Stops the agent before the rest goes.
	~MapBench() = default;

	/// The stand-in screen answers getDocument.
	/// @param message What the agent sent.
	void answer(const json& message) {
		sent.push_back(message);
		if(message.value("type", "") != "getDocument") return;
		json reply{{"type", "document"}, {"id", message["id"]}, {"revision", 41}, {"document", document}};
		if(!collections.is_null()) reply["collections"] = collections;
		if(!form.empty()) reply["form"] = form;
		agent->send(reply.dump());
	}

	/// The person asks; once the agent replied, gives its first message and get_screen's answer.
	/// @return The first message's text, then the tool result's.
	std::pair<std::string, std::string> ask() {
		agent->send(json{{"type", "request"}, {"id", "ask-1"}, {"text", "Look"}, {"from", "user"}, {"source", "screen"}}
		                .dump());
		REQUIRE(executor.runUntil([this] {
			return std::ranges::any_of(sent, [](const json& message) {
				return message.value("type", "") == "reply" && message.value("done", false);
			});
		}));
		const std::scoped_lock lock(server->mutex);
		REQUIRE(server->requests.size() == 2);
		const json second = json::parse(server->requests[1].body);
		return {second["messages"][0]["content"].get<std::string>(),
		        second["messages"][2]["content"][0]["content"].get<std::string>()};
	}
};

/// A screen larger than any map of it: rows of cards, a button in each, and components.
/// @param rows The rows.
/// @return The document.
json largeScreen(int rows) {
	json root = {{"id", "root"}, {"children", json::array()}};
	for(int r = 0; r < rows; ++r) {
		json row = {{"id", "row-" + std::to_string(r)}, {"children", json::array()}};
		for(int n = 0; n < 4; ++n) {
			const std::string id = std::to_string(r) + "-" + std::to_string(n);
			row["children"].push_back(
			    {{"id", "card-" + id},
				 {"children",
				  {{{"type", "label"}, {"text", "Card " + id}},
				   {{"children", {{{"id", "done-" + id}, {"type", "button"}, {"text", "Done"}}}}}}}});
		}
		root["children"].push_back(row);
	}
	json components = json::object();
	for(int n = 0; n < 8; ++n)
		components["chip" + std::to_string(n)] = {{"node", {{"id", "chip-" + std::to_string(n)}, {"type", "label"}}}};
	return {{"root", root}, {"components", components}, {"stateTypes", {{"filter", {{"enum", {"all", "open"}}}}}}};
}

} // namespace

TEST_CASE("intelligence queries: every case of tests/intelligence/queries.json, as the MCP server gives it") {
	const json& cases = queries()["cases"];
	REQUIRE(cases.size() >= 20);
	for(const json& item : cases) {
		CAPTURE(item["name"].get<std::string>());
		const json& expect = item["expect"];
		CHECK(run(item) == (expect.is_string() ? json(ended(expect.get<std::string>())) : expect));
	}
}

TEST_CASE("intelligence queries: an address in a form says what is missing, as the MCP server does") {
	const json& player = queries()["documents"]["player"];
	CHECK_THROWS_WITH((void)intelligence::nodeAt(player, "/forms/mini/node#queue"),
	                  "no node with id 'queue' in /forms/mini/node");
	CHECK_THROWS_WITH((void)intelligence::outline(player, "/forms/missing"), "nothing at /forms/missing");
	CHECK_THROWS_WITH((void)intelligence::nodeAt(player, "/forms/tile/node#title"),
	                  "no node with id 'title' in /forms/tile/node");
	CHECK(intelligence::nodeAt(player, "#queue")["id"] == "queue"); // the root's
}

TEST_CASE("intelligence queries: the outline map of a large screen fits, a small one's is its outline") {
	const json large = largeScreen(40);
	const std::string whole = intelligence::outline(large);
	const std::string map = intelligence::outlineMap(large, 2400);
	CHECK(whole.size() > 2400);
	CHECK(map.size() <= 2401);
	CHECK(map.starts_with("outline to depth 1 of 4, a large screen (689 nodes): +N is how many nodes a line hides"));
	CHECK(map.contains("\nstate: filter (types: at=\"/stateTypes\")\n#root panel\n #row-0 panel +16\n"));
	CHECK(intelligence::outlineMap(large, 600).contains("\n#root panel +680\n#chip-0 label\n")); // depth 0
	const std::string deeper = intelligence::outlineMap(large, 1000000);
	CHECK(deeper == whole); // room for all of it: the outline itself

	const json small = {{"root", {{"id", "page"}, {"children", {{{"id", "title"}, {"type", "label"}}}}}}};
	CHECK(intelligence::outlineMap(small, 2400) == intelligence::outline(small));
}

TEST_CASE("intelligence queries: outlineMap off, the agent's first message and get_screen are the outline") {
	const json large = largeScreen(40);
	MapBench bench(large, 0, 2400);
	const auto [first, tool] = bench.ask();
	CHECK(first.contains("is large: its outline, one line per "));
	CHECK(first.contains(intelligence::outline(large).substr(0, 400)));
	CHECK_FALSE(first.contains("outline to depth "));
	CHECK(tool == intelligence::outline(large));
}

TEST_CASE("intelligence queries: outlineMap on, the agent's first message and get_screen are the map") {
	const json large = largeScreen(40);
	MapBench bench(large, 2400, 2400);
	const auto [first, tool] = bench.ask();
	CHECK(first.contains(ended(intelligence::outlineMap(large, 2400))));
	CHECK(tool == intelligence::outlineMap(large, 2400));
	CHECK(tool.size() < intelligence::outline(large).size() / 4);
}

TEST_CASE("intelligence queries: the agent's first message and get_screen say what the collections hold") {
	const json large = largeScreen(40);
	const json collections = {
	    {{"address", "/root/children/0/children/1"}, {"count", 3}, {"kind", "records"}},
	    {{"address", "/root/children/9/children/2/children/0"}, {"count", 2}, {"kind", "series"}}};
	for(const std::size_t map : {std::size_t{0}, std::size_t{2400}}) {
		CAPTURE(map);
		MapBench bench(large, map, 2400);
		bench.collections = collections;
		const auto [first, tool] = bench.ask();
		const std::string expected =
		    map ? intelligence::outlineMap(large, map, collections) : intelligence::outline(large, {}, -1, collections);
		CHECK(tool == expected);
		const std::string said = map ? "\n #card-0-1 · 3 records\n" : "\n  #card-0-1 panel · 3 records\n";
		CHECK(tool.contains(said));
		CHECK(first.contains(said));
	}
}

TEST_CASE("intelligence queries: the agent's first message and get_screen say the form the host shows") {
	const json& player = queries()["documents"]["player"];
	MapBench bench(player, 0, 2400);
	bench.form = "mini";
	const auto [first, tool] = bench.ask();
	CHECK(tool == intelligence::outline(player, {}, -1, json(), "mini"));
	CHECK(tool.contains(" · shown: mini\n"));
	CHECK(first.contains("\nThe form shown: mini.")); // a small screen goes whole, with the form shown after it
}
