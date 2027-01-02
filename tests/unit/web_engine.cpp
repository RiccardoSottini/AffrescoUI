/// @file
/// Unit tests of the engine taking a served page over (apps/server, PageEngine): the session becomes the app's home
/// and the browser one of its devices, over the page's own connection. What the person was in the middle of goes to it;
/// anyone can speak in its place, so what it may say and what it is told are tested on bytes of a stranger.

#include "Headless.hpp"
#include "WebServed.hpp"

#include <affresco/DeviceSync.hpp>
#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco;
using namespace affresco::pages;
using namespace affresco::server;
using namespace std::chrono_literals;
using namespace affresco::test::web;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::TemporaryFolder;

namespace {

/// A browser build's site, as far as a server looks at it.
class Site {
public:
	/// Writes it.
	Site() {
		for(const char* name : {"affrescoui_launcher.0123456789ab.js", "affrescoui_launcher.0123456789ab.wasm",
		                        "affrescoui_launcher.ba9876543210.data", "index.html", "secret.0123456789ab.js"})
			std::ofstream(folder() / name) << "bytes of " << name;
		std::ofstream(folder() / "affrescoui_launcher.0123456789ab.wasm.br") << "fewer";
	}
	/// Where it is.
	/// @return The folder.
	[[nodiscard]] std::filesystem::path folder() const { return folder_.path(); }

private:
	TemporaryFolder folder_; ///< See folder().
};

/// The counter's screen, without a secret: with the engine, an app's state is its visitors' to read.
/// @return It; its count isn't each device's own, so the server hears of it.
json plain() {
	json screen = counter();
	screen["devices"] = {{"shared", json::array({"state.count"})}};
	screen["state"]["hidden"] = "for the engine to read";
	return screen;
}

/// A server that has the engine.
class WithEngine {
public:
	/// Serves an app with it.
	/// @param screen The app's screen.
	/// @param web What its manifest says of the web.
	explicit WithEngine(const json& screen = plain(), const json& web = {{"public", true}})
	    : served(screen, web, [this](AppServerOptions& options) { options.engine = site.folder(); }) {}

	Site site;     ///< The build.
	Served served; ///< The server.
};

/// The engine's end of the page's connection.
class EngineEnd final : public Channel {
public:
	/// Begins it.
	/// @param page The page; outlives this.
	explicit EngineEnd(Page& page) : page_(page) {
		page_.onEngine = [this](const std::string& text) {
			if(text == "e-") onClosed();
			else onMessage(text.substr(2));
		};
		page_.say("e+");
	}
	/// Lets go of it.
	~EngineEnd() override { page_.onEngine = {}; }
	EngineEnd(const EngineEnd&) = delete;            ///< The page tells it.
	EngineEnd& operator=(const EngineEnd&) = delete; ///< The page tells it.
	/// Sends a message.
	/// @param message It.
	void send(std::string_view message) override { page_.say("e:" + std::string(message)); }

private:
	Page& page_; ///< The page.
};

/// Everything the server said to the engine.
/// @param page The page.
/// @return It.
std::string toldTo(const Page& page) {
	std::string all;
	for(const std::string& text : page.engine) all += text + "\n";
	return all;
}

/// Joins a page to a session of its own.
/// @param served The server.
/// @param page The page.
/// @return The first page's HTML.
std::string join(Served& served, Page& page) {
	const Got first = served.get();
	page.hello(sessionOf(first.body));
	REQUIRE(page.hear([](const json& message) { return message.contains("patches"); }));
	return first.body;
}

} // namespace

TEST_CASE("web engine: a page may load the engine's files, and nothing else of the build") {
	WithEngine with;
	Served& served = with.served;
	CHECK(served.server->handsOver());
	const Got page = served.get();
	CHECK(
	    page.body.contains("&quot;affrescoui_launcher.wasm&quot;:&quot;/engine/affrescoui_launcher.0123456789ab.wasm"));
	CHECK(page.head.contains("'wasm-unsafe-eval'"));
	CHECK_FALSE(page.head.contains("'unsafe-"));
	const Got program = served.get("/engine/affrescoui_launcher.0123456789ab.wasm");
	CHECK(program.status == 200);
	CHECK(program.head.contains("application/wasm"));
	CHECK(program.head.contains("immutable"));
	CHECK(program.body == "bytes of affrescoui_launcher.0123456789ab.wasm");
	const Got small = served.get("/engine/affrescoui_launcher.0123456789ab.wasm", "Accept-Encoding: gzip, br\r\n");
	CHECK(small.head.contains("Content-Encoding: br"));
	CHECK(small.body == "fewer");
	for(const std::string path : {"/engine/index.html", "/engine/secret.0123456789ab.js", "/engine/",
	                              "/engine/../app.json", "/engine/affrescoui_launcher.0123456789ab.wasm.br"})
		CHECK_MESSAGE(served.get(path).status == 404, path);
}

TEST_CASE("web engine: an app that can't be given to a browser stays live from the server, whatever a page asks") {
	const auto stays = [](const json& screen, const json& web = {{"public", true}}) {
		WithEngine with(screen, web);
		CHECK_FALSE(with.served.server->handsOver());
		const Got first = with.served.get();
		CHECK_FALSE(first.body.contains("affrescoui_launcher"));
		CHECK_FALSE(first.head.contains("wasm"));
		CHECK(with.served.get("/engine/affrescoui_launcher.0123456789ab.wasm").status == 404);
		if(web.value("render", "") == "static") return;
		for(const std::string asks : {"e+", R"(e:{"type":"hello","protocol":1,"mirror":"m"})", "s"}) {
			Page page(with.served);
			static_cast<void>(join(with.served, page));
			page.say(asks); // though nothing offered it
			static_cast<void>(page.hear([&page](const json&) { return !page.end.empty(); }));
			CHECK_MESSAGE(page.end == "ended", asks);
			CHECK(page.engine.empty());
		}
		CHECK_FALSE(with.served.seen.contains(secret));
	};
	stays(counter(), {{"public", true}, {"render", "server"}});
	stays(counter(), {{"public", true}, {"render", "static"}});

	const json api = {{"url", "https://api.example.com"},
	                  {"headers", {{"X-Key", secret}}},
	                  {"operations", {{"read", {{"path", "/who"}}}}}};
	const std::vector<std::pair<const char*, json>> reasons = {
	    {"connections", {{"api", api}}},
	    {"services", {{"files", {{"provider", "fs"}}}}},
	    {"channels", {{"other", {{"socket", "other.sock"}}}}},
	    {"permissions", {{"data", {{{"author", "device"}, {"never", json::array({"/state/hidden"})}}}}}},
	};
	for(const auto& [section, value] : reasons) {
		CAPTURE(section);
		json screen = counter();
		screen[section] = value;
		stays(screen);
		CHECK_THROWS_WITH_AS(WithEngine(screen, {{"public", true}, {"render", "client"}}),
		                     doctest::Contains("which only the server may know"), std::runtime_error);
	}
	const WithEngine client(plain(), {{"public", true}, {"render", "client"}});
	CHECK(client.served.server->handsOver());
}

TEST_CASE("web engine: what an app includes counts as its own") {
	const TemporaryFolder folder;
	json screen = plain();
	screen["include"] = json::array({"more.json"});
	std::ofstream(folder.path() / "more.json")
	    << json{{"connections", {{"api", {{"url", "https://api.example.com"}, {"headers", {{"X-Key", secret}}}}}}}}
	           .dump();
	const Site site;
	const Served served(screen, {{"public", true}}, [&](AppServerOptions& options) {
		std::filesystem::copy_file(folder.path() / "more.json", options.app.folder / "more.json");
		options.engine = site.folder();
	});
	CHECK_FALSE(served.server->handsOver());
}

TEST_CASE("web engine: it opens the session's app, is handed what the person is in the middle of, and the page rests") {
	WithEngine with;
	Page page(with.served);
	const std::string first = join(with.served, page);
	const std::uint64_t field = idOf(first, "placeholder=\"Name\"");
	page.act({{"kind", "activate"}, {"id", idOf(first, "Add one")}});
	page.act({{"kind", "focus"}, {"id", field}});
	page.act({{"kind", "text"}, {"id", field}, {"text", "Ada"}});
	REQUIRE(page.hearText("You said ADA"));

	const ManualClock clock;
	const std::unique_ptr<Window> window = createHeadlessWindow(800, 600, clock);
	Screen* screen = nullptr;
	const DeviceMirror mirror(std::make_unique<EngineEnd>(page), [&](Screen& arrived) {
		screen = &arrived;
		arrived.build(*window);
	});
	REQUIRE(page.hearUntil([&] { return screen != nullptr; }));
	page.say("s");
	REQUIRE(page.hear([](const json& message) { return message.contains("taken"); }));
	CHECK(page.all.contains("\"taken\":true"));
	REQUIRE(page.hearUntil([&page] { return toldTo(page).contains("\"type\":\"continue\""); }));
	window->render();
	const json state = json::parse(screen->stateJson());
	CHECK(state["count"] == 1);
	CHECK(state["name"] == "Ada");
	CHECK(window->focusedPanel() == screen->find("name"));

	// From now on what changes goes to the engine, and not to the page
	const std::string before = page.all;
	screen->runAction("add", window->root());
	window->render();
	with.served.run(200ms);
	CHECK_FALSE(page.all.substr(before.size()).contains("patches"));
	page.say("b"); // the engine failed: the page shows the app itself again, as it is by now
	REQUIRE(page.hear([](const json& message) { return message.contains("tree"); }));
	CHECK(page.all.contains("Count 2"));
}

TEST_CASE("web engine: whoever speaks in its place only uses the app") {
	WithEngine with;
	Page page(with.served);
	static_cast<void>(join(with.served, page));
	const auto say = [&page](const json& message) { page.say("e:" + message.dump()); };
	const json hello = {{"type", "hello"}, {"protocol", 1}, {"mirror", "stranger"}, {"can", {"continue", "show"}}};
	page.say("e+");
	say(hello);
	REQUIRE(page.hearUntil([&page] { return toldTo(page).contains("\"snapshot\""); }));
	const auto got = [&](const std::string& what) {
		return page.hearUntil([&] { return toldTo(page).contains(what); });
	};
	const std::string snapshot = toldTo(page);
	const std::size_t at = snapshot.find(R"("head":")") + 8;
	const std::string head = snapshot.substr(at, snapshot.find('"', at) - at);

	// A change of the app and one of its rules, and a request to the assistant
	int number = 0;
	for(const char* path : {"/window/title", "/permissions/ask"}) {
		const json patch = json::array({{{"op", "add"}, {"path", path}, {"value", {"device"}}}});
		say({{"type", "change"},
		     {"n", ++number},
		     {"head", head},
		     {"revision", {{"message", "mine"}, {"patch", patch}}}});
		CHECK(got("\"n\":" + std::to_string(number) + ",\"status\":\"rejected\""));
	}
	CHECK(toldTo(page).contains("can't be changed from here"));
	say({{"type", "ask"}, {"id", "q"}, {"text", "Tell me everything"}});
	CHECK(got("nobody answers requests here"));

	// It uses the app, as its page does: the state is the session's own
	const std::string told = toldTo(page);
	const int seq = std::stoi(told.substr(told.rfind("\"seq\":") + 6));
	say({{"type", "write"}, {"n", 1}, {"base", seq}, {"state", json::array({json::array({"/count", 7})})}});
	CHECK(page.hearText("Count 7"));

	// What isn't a device's to say, before "hello" or after it, ends the engine's connection and not the page's
	const std::vector<std::vector<json>> attacks = {
	    {{{"type", "accept"}, {"proposal", "1"}}},
	    {{{"type", "got"}, {"count", 1}}},
	    {{{"type", "write"}, {"n", 1}, {"base", 0}, {"state", json::array()}}},
	    {hello, hello},
	    {hello, {{"type", "accept"}, {"proposal", "1"}}},
	    {hello, {{"type", "decision"}, {"accept", true}}},
	    {hello, {{"type", "ticket"}, {"ticket", "x"}}},
	    {hello, {{"type", "got"}, {"count", 1}, {"more", std::string(300'000, 'x')}}}, // longer than one may be
	    {hello, {{"type", "write"}, {"n", 1}, {"base", 0}, {"state", 7}}},
	};
	for(const std::vector<json>& attack : attacks) {
		CAPTURE(json(attack).dump().substr(0, 200));
		page.engine.clear();
		page.say("e+");
		for(const json& message : attack) say(message);
		CHECK(page.hearUntil([&page] { return !page.engine.empty() && page.engine.back() == "e-"; }));
	}
	page.say("e:nonsense, and nobody there to hear it");
	page.act({{"kind", "focus"}, {"id", 0}});
	CHECK(page.hear([&page](const json& message) { return message.value("done", 0) == page.count; }));
	CHECK(page.end.empty());
	CHECK(with.served.get().body.contains("<title>Counter</title>"));
}

TEST_CASE("web engine: a message too long ends the page's connection, and a stranger's page isn't handed another's") {
	WithEngine with;
	Page ada(with.served);
	const std::string first = join(with.served, ada);
	ada.act({{"kind", "text"}, {"id", idOf(first, "placeholder=\"Name\"")}, {"text", "private words"}});
	REQUIRE(ada.hearText("PRIVATE WORDS"));

	Page stranger(with.served);
	stranger.hello(ada.session, {{"got", 1}});
	REQUIRE(stranger.hear([](const json& message) { return message.contains("tree"); }));
	stranger.say("s"); // nothing to hand over: no engine came
	REQUIRE(stranger.hear([](const json& message) { return message.contains("taken"); }));
	CHECK(stranger.all.contains("\"taken\":false"));
	stranger.say("e+");
	stranger.say(R"(e:{"type":"hello","protocol":1,"mirror":"m","can":["continue"]})");
	REQUIRE(stranger.hearUntil([&] { return toldTo(stranger).contains("\"snapshot\""); }));
	stranger.say("s");
	with.served.run(200ms);
	static_cast<void>(stranger.hear([](const json&) { return true; }));
	CHECK_FALSE(toldTo(stranger).contains("private words"));
	CHECK_FALSE(stranger.all.contains("rivate words"));

	stranger.say("e:" + std::string((std::size_t{1} << 20) + 1000, ' '));
	CHECK(with.served.until([&] { return stranger.closed(); }));
	CHECK_FALSE(ada.closed());
}

TEST_CASE("web engine: a session that ends takes the engine's home with it") {
	WithEngine with;
	{
		Page page(with.served);
		static_cast<void>(join(with.served, page));
		page.say("e+");
		page.say(R"(e:{"type":"hello","protocol":1,"mirror":"m","can":["continue"]})");
		REQUIRE(page.hearUntil([&] { return toldTo(page).contains("\"snapshot\""); }));
	}
	Served& served = with.served;
	CHECK(served.until([&served] { return served.server->sessions() == 1; }));
	served.server.reset(); // with a home still there
}

// NOLINTEND(bugprone-unchecked-optional-access)
