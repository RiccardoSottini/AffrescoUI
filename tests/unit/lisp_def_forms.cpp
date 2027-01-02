/// @file
/// The table of def-forms (affresco/lisp/DefForms.hpp): what each word says of itself, the forms another module
/// registers, and the kind of document each goes in.

#include <affresco/lisp/DefForms.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/lisp/Interpreter.hpp>
#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Words.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

using affresco::json;
namespace lisp = affresco::lisp;

namespace {

/// The options of `defcheck` its document works out.
constexpr auto checkConditions = std::to_array<std::string_view>({"always"});

/// Words of a server, as a module of its own would register them; the names are no real module's.
constexpr auto testForms = std::to_array<lisp::DefForm>({
    {.name = "defplace",
	 .owner = "test",
	 .sentence = "A server: its name and what it serves.",
	 .documents = lisp::DocumentKind::Server,
	 .takes = {.options = true},
	 .leastItems = 2,
	 .namesDocument = true},
    {.name = "defcheck",
	 .owner = "test",
	 .sentence = "What must hold.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "checks",
	 .prefix = "checks",
	 .takes = {.options = true},
	 .conditions = checkConditions},
    {.name = "defchore",
	 .owner = "test",
	 .sentence = "Work on a clock.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "chores",
	 .prefix = "chores",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true}},
    {.name = "defunit",
	 .owner = "test",
	 .sentence = "A unit's size.",
	 .documents = lisp::DocumentKinds(lisp::DocumentKind::Server) | lisp::DocumentKind::Infrastructure,
	 .section = "units",
	 .prefix = "units",
	 .takes = {.value = true}},
    {.name = "defcommand",
	 .owner = "test",
	 .sentence = "A write a server offers.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "commands",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true}},
});

/// Registers them, as a module does when a program starts.
void registerTestForms() { lisp::registerDefForms(testForms); }

/// What a program builds.
/// @param text Its text.
/// @return The tree.
json built(std::string_view text) { return lisp::buildDocument(lisp::sourceDocument(text, "a.lisp")); }

/// Why a program can't be built.
/// @param text Its text.
/// @return The error, or "" if it builds.
std::string refusal(std::string_view text) {
	try {
		static_cast<void>(built(text));
	} catch(const affresco::DocumentError& error) {
		return error.what();
	}
	return "";
}

} // namespace

TEST_CASE("def-forms: every word has a sentence and one owner in a kind of document") {
	registerTestForms();
	std::set<std::pair<std::string_view, lisp::DocumentKind>> seen;
	for(const lisp::DefForm* form : lisp::defForms()) {
		CAPTURE(form->name);
		CHECK_FALSE(form->owner.empty());
		CHECK(form->sentence.ends_with('.'));
		CHECK(form->leastItems >= 2);
		CHECK(affresco::notation::isLanguageWord(form->name));
		for(const auto kind :
		    {lisp::DocumentKind::Screen, lisp::DocumentKind::Server, lisp::DocumentKind::Infrastructure}) {
			if(!form->documents.contains(kind)) continue;
			CHECK(seen.emplace(form->name, kind).second);
			CHECK(lisp::defForm(form->name, kind) == form);
		}
	}
	CHECK(lisp::defForm("defscreen", lisp::DocumentKind::Screen) != nullptr);
	CHECK(lisp::defForm("defscreen", lisp::DocumentKind::Server) == nullptr);
	CHECK(lisp::defForm("defn", lisp::DocumentKind::Infrastructure) != nullptr);
	for(const std::string_view word : {"", "d", "default", "defnothing", "screen"}) CHECK_FALSE(lisp::defForm(word));
}

TEST_CASE("def-forms: a module's form that can't be told from another is refused, and nothing is added") {
	registerTestForms();
	const std::size_t before = lisp::defForms().size();
	registerTestForms(); // the same table again
	CHECK(lisp::defForms().size() == before);
	static constexpr auto taken = std::to_array<lisp::DefForm>(
	    {{.name = "defnew", .owner = "test", .sentence = "New."},
		 {.name = "defstate", .owner = "test", .sentence = "Taken.", .section = "state", .prefix = "state"}});
	CHECK_THROWS_WITH_AS(lisp::registerDefForms(taken),
	                     "the def-form \"defstate\" is \"lisp\"'s already, in the same kind of document",
	                     std::logic_error);
	CHECK_FALSE(lisp::defForm("defnew"));
	static constexpr auto silent =
	    std::to_array<lisp::DefForm>({{.name = "defquiet", .owner = "test", .sentence = {}}});
	CHECK_THROWS_AS(lisp::registerDefForms(silent), std::logic_error);
	static constexpr auto moved = std::to_array<lisp::DefForm>(
	    {{.name = "defstate", .owner = "test", .sentence = "Elsewhere.", .documents = lisp::DocumentKind::Server}});
	CHECK_THROWS_AS(lisp::registerDefForms(moved), std::logic_error);
}

TEST_CASE("def-forms: a registered form builds what the table says it takes") {
	registerTestForms();
	const json tree = built("(defplace trattoria \"Six tables.\" :serve {:live \"/live\"})\n"
	                        "(defn twice [n] (* 2 n))\n"
	                        "(defunit cover \"A guest's place.\" ~(twice 2))\n"
	                        "(defcheck small :on orders :always (= it.total 3))\n"
	                        "(defchore closeDay \"Closes the day.\" :at \"04:00\" [day] (twice day))\n"
	                        "(defcommand order \"Orders a dish.\" :undo true [dish count] dish)");
	CHECK(tree["format"] == "affrescoui-server");
	CHECK(tree["version"] == 1);
	CHECK(tree["name"] == "trattoria");
	CHECK(tree["description"] == "Six tables.");
	CHECK(tree["serve"] == json{{"live", "/live"}});
	CHECK(tree["units"] == json{{"cover", 4}});
	CHECK(tree["checks"]["small"] == json{{"on", "orders"}, {"always", "{{(it.total == 3)}}"}});
	CHECK(tree["chores"]["closeDay"].dump() ==
	      R"({"at":"04:00","description":"Closes the day.","do":[{"lisp":"chores.closeDay"}],"arguments":["day"]})");
	CHECK(tree["commands"]["order"].dump() ==
	      R"({"undo":true,"description":"Orders a dish.","do":[{"lisp":"order"}],"arguments":["dish","count"]})");
	CHECK_FALSE(tree.contains("actions")); // the screen's defcommand is another form
	CHECK(refusal("(defplace a) (defchore b :at 1)")
	          .ends_with("defchore takes a name, maybe a docstring, :key value options, its arguments, a vector, and "
	                     "its body"));
}

TEST_CASE("def-forms: a word in the wrong kind of document names itself, the kind and the line") {
	registerTestForms();
	CHECK(refusal("(defscreen main (panel))\n(defchore closeDay [] 1)") ==
	      "AffrescoUI lisp: a.lisp: line 2, column 1: in chores.closeDay: \"defchore\" goes in a server, and this "
	      "program is a screen");
	CHECK(refusal("(defplace trattoria)\n\n(defview card [] `(panel))") ==
	      "AffrescoUI lisp: a.lisp: line 3, column 1: in card: \"defview\" goes in a screen, and this program is a "
	      "server");
	CHECK(refusal("(defscreen main (panel)) (defunit cover 1)")
	          .ends_with("\"defunit\" goes in a server or an infrastructure, and this program is a screen"));
	lisp::Program part; // a server's file by itself: its reader says so
	part.addFile("(defchore closeDay [] 1)", "work.lisp");
	CHECK(part.document() == lisp::DocumentKind::Screen);
	part.setDocument(lisp::DocumentKind::Server);
	CHECK(part.build()["chores"].contains("closeDay"));
}

TEST_CASE("def-forms: a revision that names another kind of document is built in full") {
	registerTestForms();
	const json screen = lisp::sourceDocument("(def a 1)\n(defscreen main (panel))", "a.lisp");
	CHECK(lisp::buildDocument(screen)["format"] == "affrescoui-screen");
	const json server = lisp::sourceDocument("(def a 1)\n(defplace main)", "a.lisp");
	CHECK(lisp::buildDocument(server)["format"] == "affrescoui-server");
	CHECK(lisp::buildDocument(screen)["format"] == "affrescoui-screen");
}
