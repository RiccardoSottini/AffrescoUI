/// @file
/// What a server's document is told when it is wrong (RFC 0009 section 4): one change to the example for each.

#include "Osteria.hpp"

#include <affresco/lisp/DefForms.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// The example's document, a definition of it changed. @param at Its address in the program. @param from The text to
/// change, or "" to write the whole definition. @param to The new text. @return The document.
json changed(const std::string& at, const std::string& from, const std::string& to) {
	json document = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
	json& definition = document["program"][json::json_pointer(at)];
	std::string text = definition.is_string() ? definition.get<std::string>() : "";
	if(from.empty()) text = to;
	else {
		const std::size_t place = text.find(from);
		REQUIRE_MESSAGE(place != std::string::npos, at << " has no " << from << ": " << text);
		text.replace(place, from.size(), to);
	}
	definition = text;
	return document;
}

/// What is found in a document. @param document It. @return Each finding on a line, `file name: message`, warnings
/// with a `?`.
std::string found(const json& document) {
	std::vector<Finding> findings;
	try {
		findings = Program(document).warnings();
	} catch(const ProgramError& error) {
		findings = error.findings();
	}
	std::string all;
	for(const Finding& finding : findings) {
		if(finding.error) CHECK_MESSAGE(finding.line > 0, finding.message);
		all += finding.file + " " + finding.definition + (finding.error ? ": " : "? ") + finding.message + "\n";
	}
	return all;
}

/// Whether a change is found out. @param at Where. @param from What to change. @param to To what.
/// @param finding Part of the finding.
void finds(const std::string& at, const std::string& from, const std::string& to, const std::string& finding) {
	const std::string all = found(changed(at, from, to));
	CHECK_MESSAGE(all.contains(finding), at << ": expected \"" << finding << "\" in: " << all);
}

} // namespace

TEST_CASE("the example has nothing wrong with it") { CHECK(found(osteria()->document()) == ""); }

TEST_CASE("the server's words are in the language's table") {
	registerServerForms();
	registerServerForms(); // again: nothing changes
	const lisp::DefForm* rule = lisp::defForm("defrule", lisp::DocumentKind::Server);
	REQUIRE(rule);
	CHECK(rule->section == "rules");
	CHECK(rule->owner == "server");
	CHECK(lisp::defForm("defserver")->namesDocument);
	CHECK(lisp::defForm("defcommand", lisp::DocumentKind::Server)->section == "commands");
	CHECK(lisp::defForm("defcommand", lisp::DocumentKind::Screen)->section == "actions");
	CHECK_FALSE(lisp::defForm("defscreen", lisp::DocumentKind::Server));
}

TEST_CASE("errors name the file, the line and the definition") {
	finds("/menu/models.lisp/dishes", "integer", "intiger", "menu/models.lisp dishes: ");
	finds("/orders/models.lisp/lines", ":to dishes", ":to dish",
	      "orders/models.lisp lines: fields.dish.to: no collection 'dish'");
	finds("/menu/controller.lisp/menu", ":from dishes", ":from dish", "there is no model \"dish\"");
	finds("/menu/controller.lisp/markSoldOut", "(sell-out dish)", "(sellout dish)", "sellout");
	finds("/menu/controller.lisp/markSoldOut", "(defcommand markSoldOut \"", "(defcommand markSoldOut #_\"",
	      "sentence");
	finds("/menu/controller.lisp/menuPage", ":public true", "", "a route says who may call it");
	finds("/days/work.lisp/closeDay", ":as owner", "", "days/work.lisp closeDay: ");
	finds("/kitchen/work.lisp/printTicket", ":from tickets", ":from boxes", ":from is a queue's resource or a topic");
	finds("/orders/rules.lisp/ownTable", "it.table", "it.tabel", R"("orders" has no field "tabel")");
	finds("/orders/rules.lisp/ownTable", "placeOrder", "placeOrders", ":may: there is no command \"placeOrders\"");
	finds("/orders/service.lisp/open-order", "data.tableOrder", "data.tableOrders",
	      "there is no query \"tableOrders\"");
	finds("/index.server.lisp/osteria", "kitchenHours", "openingHours", "there is no defmiddleware \"openingHours\"");
	finds("/index.server.lisp/osteria", ":gives guest", ":gives guests", "there is no role \"guests\"");
	finds("/menu/controller.lisp/menuPage", ":public true", ":public 1", ":public is true or false");
	finds("/index.server.lisp/osteria", ":watches 32", ":wathces 32", ":limits has no \"wathces\"");
	finds("/menu/controller.lisp/setPrice", "", "(defscreen setPrice \"A price.\" [:column])", "defscreen");
	finds("/orders/service.lisp/order-total", "(:total", "(speak \"x\") (:total", "speak");
}

TEST_CASE("no definition is named as what :may says besides the commands") {
	for(const char* word : {"read", "run", "propose"})
		finds(std::string("/menu/controller.lisp/") + word, "",
		      std::format(R"((defcommand {} "It does." [] nil))", word),
		      std::format(R"("{}" is a word of the server's own: name it otherwise)", word));
}

TEST_CASE("an area owns its models, and one at the root has no owner") {
	const auto at = [](const std::string& model, const std::string& code) {
		const auto place = [](json& program, const std::string& file) -> json& {
			const std::size_t slash = file.find('/');
			return slash == std::string::npos ? program[file] : program[file.substr(0, slash)][file.substr(slash + 1)];
		};
		json document = {{"format", "affrescoui-server"}, {"version", 1}};
		json& program = document["program"];
		place(program, "index.server.lisp")["shelf"] = "(defserver shelf \"Books, lent.\")";
		place(program, "index.server.lisp")["main"] = "(defresource main \"The records.\" :is store)";
		place(program, model)["books"] =
		    "(defmodel books \"The books.\" :one book :version 1 :fields {:title (string :maxLength 80)})";
		place(program, code)["keep"] = "(defcommand keep \"Keeps a book.\" :arguments {:title {:type (string "
		                               ":maxLength 80) :description \"Its title.\"}} [title] "
		                               "(insert \"books\" {:title title}))";
		return found(document);
	};
	CHECK(at("shelf.lisp", "shelf.lisp") == "");
	CHECK(at("shelf.lisp", "desk/desk.lisp") == "");
	CHECK(at("shelf/models.lisp", "shelf/desk.lisp") == "");
	const std::string owned = "it writes \"books\", which the area shelf owns: call that area's service";
	CHECK_MESSAGE(at("shelf/models.lisp", "desk/desk.lisp").contains(owned), at("shelf/models.lisp", "desk/desk.lisp"));
	CHECK_MESSAGE(at("shelf/models.lisp", "desk.lisp").contains(owned), at("shelf/models.lisp", "desk.lisp"));
}

TEST_CASE("warnings are for what is allowed and seldom meant") {
	finds("/kitchen/service.lisp/move-line", "(set-line-state line step)",
	      "(update-record \"lines\" :id line :fields {:state step})", "? ");
	finds("/menu/controller.lisp/setPrice", "[dish price]",
	      "[dish price] (when (= viewer.roles [\"owner\"]) (set-price dish 0))", "it decides by viewer.roles");
	finds("/orders/controller.lisp/placeOrder", ":maxItems 40", "", "maxItems");
	finds("/orders/controller.lisp/order-line", ":maxLength 200", "", "maxLength");
	finds("/index.server.lisp/osteria", ":permissions", ":spaces {:alone [cook]} :permissions",
	      "there is no role \"cook\"");
	finds("/index.server.lisp/osteria", ":permissions", ":spaces {:most 3} :permissions", "has no \"most\"");
	finds("/orders/controller.lisp/order-line", ":maxLength 200", ":longest 200 :maxLength 200", "longest: unknown key");
	finds("/index.server.lisp/osteria", "[kitchenHours atATable", "[atATable", "it never runs");
}

TEST_CASE("files are read from the entry, and a circle of them is refused") {
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "affrescoui-server-circle";
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder / "a");
	std::filesystem::create_directories(folder / "b");
	const auto write = [&](const char* file, const char* text) {
		std::ofstream(folder / file, std::ios::binary) << text;
	};
	write("index.server.lisp", "(ns x.server.index (:require x.server.a))\n(defserver x \"A server.\")\n");
	write("a/service.lisp", "(ns x.server.a.service (:require x.server.b))\n(defn one \"One.\" [] 1)\n");
	write("b/service.lisp", "(ns x.server.b.service)\n(defn two \"Two.\" [] 2)\n");
	const json document = readServer(folder / "index.server.lisp");
	CHECK(document["program"]["b"]["service.lisp"].contains("two"));
	write("b/service.lisp", "(ns x.server.b.service (:require x.server.a))\n(defn two \"Two.\" [] 2)\n");
	CHECK_THROWS_AS((void)readServer(folder / "index.server.lisp"), ProgramError);
	write("a/service.lisp", "(ns x.server.a.service (:require x.server.c))\n");
	CHECK_THROWS_AS((void)readServer(folder / "index.server.lisp"), ProgramError);
	std::filesystem::remove_all(folder);
}
