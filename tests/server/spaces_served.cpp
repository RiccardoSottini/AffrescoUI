/// @file
/// People's own spaces on a server that is served: the kitchen's list of what to get ready, end to end.

#include "Served.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <string>

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;
using test::HttpClient;
using test::Someone;

/// Whether the server's store is one that spaces can be beside. @return true if so.
bool isAlone() {
	if(places::postgresAddress().empty()) return true;
	MESSAGE("not asked: spaces aren't served on a store that processes share (served_processes.cpp)");
	return false;
}

/// What is still to get ready, as a cook reads it. @param cook They. @return The records.
json toPrepare(Someone& cook) {
	cook.say(call("read", 90, {{"query", "kitchen/toPrepare"}}));
	return cook.hear("result")["value"];
}

/// Osteria, where each of the kitchen may have a list of their own.
/// @param folder Where its records are. @return Its server, as it is served.
std::unique_ptr<Serving> eachTheirOwn(const std::filesystem::path& folder) {
	ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
	json document = app.program->document();
	std::string text = document["program"]["index.server.lisp"]["osteria"];
	text.insert(text.find(":permissions"), ":spaces {:alone [kitchen]}\n  ");
	document["program"]["index.server.lisp"]["osteria"] = text;
	app.program = std::make_shared<const server::Program>(document, "c2");
	Options options;
	options.infrastructure = laptop(folder, *app.program);
	options.infrastructure.listen = "127.0.0.1:0";
	options.lines = false;
	options.given = {{"staff", json::array({{{"id", "s1"}, {"person", "ada"}, {"name", "Ada"}, {"role", "kitchen"}},
	                                        {{"id", "s2"}, {"person", "ugo"}, {"name", "Ugo"}, {"role", "kitchen"}}})}};
	return std::make_unique<Serving>(app, std::move(options));
}

/// Asks about spaces. @param who Who asks. @param more What. @return The answer.
json space(Someone& who, const json& more) {
	who.say(call("space", 91, more));
	return who.hear();
}

} // namespace

TEST_CASE("spaces served: the kitchen's own list, filled by the kitchen and by a dish that runs out") {
	if(!isAlone()) return;
	Evening osteria;
	const auto cook = osteria.kitchen();
	cook->say(call("run", 1, {{"command", "kitchen/addPrep"}, {"key", "a"}, {"with", {{"what", "Basil"}}}}));
	(void)cook->hear("done");

	const auto board = osteria.kitchen(); // a screen of the kitchen's that watches the list
	board->say(call("watch", 2, {{"query", "kitchen/toPrepare"}}));
	CHECK(board->hear("result")["value"].size() == 1);
	cook->say(call("run", 2, {{"command", "markSoldOut"}, {"key", "b"}, {"with", {{"dish", "dish_carbonara"}}}}));
	(void)cook->hear("done");
	const json change = board->hear("change"); // the space's own worker heard it, and nobody asked it to
	CHECK(change["id"] == 2);
	CHECK(change["patch"].dump().contains("More Carbonara"));

	// Its records are beside the server's, in a file of their own, and there again when the server is
	CHECK(std::filesystem::exists(osteria.folder.path / "osteria.spaces" / "kitchen.sqlite"));
	osteria.open();
	const auto later = osteria.kitchen();
	CHECK(toPrepare(*later).size() == 2);
}

TEST_CASE("spaces served: nobody else has the kitchen's list, whichever way they ask") {
	if(!isAlone()) return;
	const Evening osteria;
	const auto guest = osteria.guest();
	int id = 0;
	for(const char* verb : {"read", "watch"}) {
		guest->say(call(verb, ++id, {{"query", "kitchen/toPrepare"}}));
		CHECK(guest->hear("refused")["kind"] == "missing");
	}
	guest->say(call("run", ++id, {{"command", "kitchen/addPrep"}, {"key", "k"}, {"with", {{"what", "x"}}}}));
	CHECK(guest->hear("refused")["kind"] == "missing");
	CHECK(space(*guest, {{"do", "list"}})["value"].empty());
	CHECK(space(*guest, {{"do", "show"}, {"space", "kitchen"}})["kind"] == "missing");
	CHECK(space(*guest, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}})["type"] == "refused");
	CHECK(space(*guest, {{"do", "show"}, {"space", "../kitchen"}})["kind"] == "missing");

	// Not by the other bindings either, nor by somebody who never signed in
	const std::string kitchen = "Authorization: Bearer " + osteria.token + "\r\n";
	for(const char* path : {"/api/kitchen/toPrepare", "/api/kitchen%2FtoPrepare"}) {
		HttpClient client(osteria.serving->port());
		const std::string answer = client.ask("GET", path);
		CHECK_MESSAGE(answer.starts_with("HTTP/1.1 4"), answer);
	}
	HttpClient described(osteria.serving->port());
	CHECK_FALSE(described.ask("GET", "/api/openapi.json", kitchen).contains("toPrepare"));
}

TEST_CASE("spaces served: its owner sees it, switches it off, and what it made can be everyone's") {
	if(!isAlone()) return;
	const Evening osteria;
	const auto cook = osteria.kitchen();
	const auto leo = osteria.welcomed({{"token", osteria.owner}});
	const json listed = space(*leo, {{"do", "list"}});
	REQUIRE_MESSAGE(listed["type"] == "result", listed.dump());
	CHECK(listed["id"] == 91);
	REQUIRE(listed["value"].size() == 1);
	CHECK(listed["value"][0]["space"] == "kitchen");
	CHECK(listed["value"][0]["running"] == true);
	CHECK(listed["value"][0].contains("cost"));

	CHECK(space(*cook, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}})["rule"] == "owner");
	CHECK(space(*leo, {{"do", "switch"}, {"space", "kitchen"}, {"on", false}})["value"]["on"] == false);
	cook->say(call("read", 1, {{"query", "kitchen/toPrepare"}}));
	CHECK(cook->hear("refused")["rule"] == "switch");
	CHECK(space(*leo, {{"do", "switch"}, {"space", "kitchen"}, {"on", true}})["value"]["on"] == true);
	CHECK(toPrepare(*cook).empty());

	const json adopted = space(*leo, {{"do", "adopt"}, {"space", "kitchen"}, {"area", "kitchen"}});
	REQUIRE_MESSAGE(adopted["type"] == "result", adopted.dump());
	CHECK(adopted["value"]["revision"]["set"].contains("/server/program/kitchen/prep.lisp/addPrep"));
}

TEST_CASE("spaces served: where the server says so, each has one of their own, and keeps it") {
	const test::Folder folder;
	auto serving = eachTheirOwn(folder.path);
	const std::string ada = serving->signIn().give({.way = "token", .id = "ada"});
	const std::string ugo = serving->signIn().give({.way = "token", .id = "ugo"});
	const json change = {{"do", "change"},
	                     {"space", "my"},
	                     {"base", 0},
	                     {"about", "My notes."},
	                     {"files", {{"notes.lisp", R"lisp((ns osteria.spaces.my.notes)
(defmodel notes "Notes." :one note :fields {:text (string :required true :maxLength 80)})
(defquery all "All of them." :from notes)
(defcommand note "Notes something." :arguments {:text {:type (string :required true :maxLength 80) :description "What."}}
  [text]
  (insert "notes" :fields {:text text}))
)lisp"}}}};
	{
		Someone one(serving->port(), {{"token", ada}});
		(void)one.hear("welcome");
		const json made = space(one, change);
		REQUIRE_MESSAGE(made["type"] == "result", made.dump());
		one.say(call("run", 1, {{"command", "my/note"}, {"key", "a"}, {"with", {{"text", "Call the baker."}}}}));
		(void)one.hear("done");
	}
	serving.reset();
	serving = eachTheirOwn(folder.path);
	Someone one(serving->port(), {{"token", ada}});
	(void)one.hear("welcome");
	one.say(call("read", 2, {{"query", "my/all"}}));
	CHECK(one.hear("result")["value"][0]["text"] == "Call the baker.");
	Someone other(serving->port(), {{"token", ugo}});
	(void)other.hear("welcome");
	other.say(call("read", 2, {{"query", "my/all"}}));
	CHECK(other.hear("refused")["kind"] == "missing"); // his own is empty: it isn't there
}

} // namespace affresco::serving
