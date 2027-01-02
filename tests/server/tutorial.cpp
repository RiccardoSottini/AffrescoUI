/// @file
/// The client of the website's server tutorial (website/tutorial/shopping) against its server: the app's own document
/// with no window, signed in with a code over the live binding. tests/server/tutorial.py follows the page itself.

#include "Opened.hpp"
#include "Served.hpp"

#include <affresco/lisp/Document.hpp>
#include <affresco/notation/Notation.hpp>

#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace affresco::serving {

namespace {

/// A file of the tutorial's app. @param name Its path in the app's folder. @return Its text.
std::string fileOf(const std::string& name) {
	std::ifstream file(std::string(AFFRESCOUI_TUTORIAL) + "/" + name, std::ios::binary);
	REQUIRE(file);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/// The client's screen, with its data and its contract, as a host makes it. @return It.
json screen() {
	const std::string folder = std::string(AFFRESCOUI_TUTORIAL) + "/";
	const std::string client = "clients/list/";
	json document = lisp::readDocument(fileOf(client + "index.screen.lisp"), folder + client + "index.screen.lisp");
	document.update(notation::readDocument(fileOf(client + "data.lisp"), folder + client + "data.lisp"));
	document["connections"]["home"]["contract"] =
	    notation::readDocument(fileOf("contract/member.contract.lisp"), folder + "contract/member.contract.lisp");
	return document;
}

} // namespace

TEST_CASE("the tutorial's shopping list: what somebody adds elsewhere is shown, and what is bought leaves the list") {
	const test::Folder folder;
	const ServerApp app = readApp(AFFRESCOUI_TUTORIAL);
	Options options;
	options.infrastructure = laptop(folder.path, *app.program);
	options.infrastructure.listen = "127.0.0.1:0";
	options.lines = false;
	Serving serving(app, std::move(options));
	const std::string code = serving.signIn().give({.way = "code", .id = "home"});

	test::Opened list(screen(), std::string(AFFRESCOUI_TUTORIAL) + "/clients/list", serving.port());
	(void)list.await("computed.outside", "true");
	(void)list.value(std::format(R"((set "state.code" "{}"))", code));
	(void)list.value("(enter)");
	(void)list.await("computed.outside", "false");
	CHECK(list.value("data.items") == "[]");

	(void)list.value(R"((set "state.draft" "Bread"))");
	(void)list.value("(add)");
	(void)list.await("data.items", "Bread");
	CHECK(list.await("state.draft", "\"\"") == "\"\"");

	// Somebody else adds one, and buys the other just before this one does
	test::Someone other(serving.port(), {{"code", code}});
	(void)other.hear("welcome");
	other.say({{"type", "run"}, {"id", 1}, {"command", "addItem"}, {"key", "a"}, {"with", {{"name", "Milk"}}}});
	(void)other.hear("done");
	(void)list.await("data.items", "Milk");
	const std::string bread = list.value("(:id (first data.items))");
	(void)list.value("(buy " + bread + ")");
	(void)list.await("(count data.items)", "1");
	(void)list.value("(buy " + bread + ")");
	(void)list.await("state.problem", "Somebody has bought this already.");
	for(const std::string& error : list.errors) FAIL_CHECK(error);
}

} // namespace affresco::serving
