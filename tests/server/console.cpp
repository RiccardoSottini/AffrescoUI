/// @file
/// The Console (examples/console) against a server that runs: the app's own document with no window, signed in over the
/// live binding. What its pages would show is read from it, and nothing in it knows the restaurant that is served.

#include "Changed.hpp"
#include "Opened.hpp"
#include "Served.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <fstream>
#include <iterator>
#include <string>

namespace affresco::serving {

namespace {

using test::Evening;
using test::Opened;

/// Where the Console is.
const std::string consoleFolder = std::string(AFFRESCOUI_EXAMPLES) + "/console";

/// A file of the Console. @param name Its name. @return Its text.
std::string fileOf(const std::string& name) {
	std::ifstream file(std::string(AFFRESCOUI_EXAMPLES) + "/console/" + name, std::ios::binary);
	REQUIRE(file);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/// Puts a part of the Console into its screen, as a host does with what an app names. @param document The screen.
/// @param name The part's file.
void include(json& document, const std::string& name) {
	const std::string file = std::string(AFFRESCOUI_EXAMPLES) + "/console/" + name;
	const json part = lisp::readDocument(fileOf(name), file, name);
	for(const char* section : {"program", "strings", "connections", "queries"})
		if(part.contains(section)) document[section].update(part[section]);
}

/// The Console's screen with all its parts. @return It.
json screen() {
	const std::string folder = std::string(AFFRESCOUI_EXAMPLES) + "/console/";
	json document = lisp::readDocument(fileOf("index.screen.lisp"), folder + "index.screen.lisp");
	document.erase("include");
	for(const char* name : {"look.lisp", "pages.lisp", "detail.lisp", "door.lisp", "locales/en.lisp", "data.lisp"})
		include(document, name);
	document["connections"]["server"]["contract"] =
	    notation::readDocument(fileOf("console.contract.lisp"), folder + "console.contract.lisp");
	return document;
}

} // namespace

TEST_CASE("the Console, served: whoever keeps the server reads its pages, made from what the server says") {
	const Evening evening({}, test::usualDishes(), true);
	const auto guest = evening.guest();
	guest->say(test::call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	(void)guest->hear("done");

	Opened console(screen(), consoleFolder, evening.serving->port());
	console.enter(evening.owner);
	(void)console.await("data.contract.server", "osteria");
	CHECK(console.value("state.token") == "\"\"");

	// Records: the first model at once, then the one chosen
	(void)console.await("computed.model", "days");
	console.set("model", "dishes");
	(void)console.await("computed.rows", "Carbonara");
	CHECK(console.value("computed.headings").contains("price"));
	console.set("model", "orders");
	(void)console.await("computed.rows", "open");

	console.set("page", "runs");
	CHECK(console.await("computed.rows", "placeOrder").contains("table-7"));
	CHECK(console.value("computed.headings").contains("Command"));
	console.set("page", "measurements");
	(void)console.await("computed.rows", R"("placeOrder" "1")");
	console.set("page", "logs");
	(void)console.await("computed.columns", "level");
	CHECK(console.value("(written :time \"2027-01-01T22:52:44Z\")") == "\"2027-01-01 22:52:44 UTC\"");
	CHECK(console.value("(name-of \"at\" false)") == "\"When\"");
	console.set("page", "commands");
	(void)console.await("computed.rows", "markSoldOut");
	console.set("page", "rules");
	(void)console.await("computed.rows", "neverOversell");

	// A call, in sentences
	console.set("page", "traces");
	(void)console.await("computed.rows", "placeOrder");
	CHECK(console.value("(filter #(str/blank? (:name %)) data.traces)") == "[]"); // every server's own queries too
	(void)console.value("(choose (:id (first (filter #(= (:name %) \"placeOrder\") computed.found))))");
	(void)console.await("state.trace", "\"");
	(void)console.await("data.trace", "text");
	for(const std::string& error : console.errors) FAIL_CHECK(error);
}

TEST_CASE("the Console, served: a change that waits is read with its evidence") {
	const Evening evening({}, test::usualDishes(), true);
	const auto agent = evening.welcomed(
	    {{"token", evening.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"})}});
	const std::string text =
	    server::test::Edited()
	        .replace("menu", "models.lisp", "dishes", ":left (", ":spicy (boolean :default false)\n           :left (")
	        .text("menu", "models.lisp", "dishes");
	agent->say(test::call("propose", 1,
	                      {{"message", "Dishes say whether they are spicy."},
	                       {"revision", {{"set", {{"/server/program/menu/models.lisp/dishes", text}}}}}}));
	(void)agent->hear("proposed");

	Opened console(screen(), consoleFolder, evening.serving->port());
	console.enter(evening.owner);
	console.set("page", "proposals");
	(void)console.await("computed.rows", "spicy");
	(void)console.value("(choose (:id (first computed.found)))");
	(void)console.await("computed.evidence", "cases");
	CHECK(console.value("computed.facts").contains("agent/assistant"));
	CHECK_FALSE(console.value("computed.facts").contains(":key \"review\""));
	for(const std::string& error : console.errors) FAIL_CHECK(error);
}

TEST_CASE("the Console, served: whoever doesn't keep the server is told nothing of it") {
	const Evening evening({}, test::usualDishes(), true);
	Opened console(screen(), consoleFolder, evening.serving->port());
	console.enter(evening.token); // the kitchen's
	(void)console.await("computed.is-not-theirs", "true");
	CHECK(console.value("computed.models") == "{}");
	console.set("page", "runs");
	CHECK(console.await("computed.rows", "[]") == "[]");
}

} // namespace affresco::serving
