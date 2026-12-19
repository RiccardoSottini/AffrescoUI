/// @file
/// Unit tests for the edits written into a program's source text (lisp/Edit.hpp): a child moved among its siblings,
/// a node's keyword set and removed, a state key added, each keeping every other byte; refusals for every part the
/// text doesn't write out; and every example program's node forms round-tripping, an edit then its inverse.

#include "edit/SourceForms.hpp"

#include <affresco/lisp/Edit.hpp>
#include <affresco/lisp/Program.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using affresco::json;
namespace lisp = affresco::lisp;

namespace {

/// A program with a bar: comments around its children, a child a view's call makes, a list a repeat makes.
constexpr std::string_view kBar = R"lisp(;;; The bar

(defstate query "")

(defstate items [])

(defview tool-button "A button of the bar." [name]
  `(button :id ~name :text ~name))

(defview bar "The bar." []
  `(row#bar :gap 4
     ;; the first two
     (button#open :text "Open")
     (button#save :text "Save") ; saves
     ~(tool-button "close")
     (column#list
       ~(repeat [item state.items]
         `(label#item :text ~item.title)))))

(defscreen main "The screen." (node#root ~(bar)))
)lisp";

/// The place of the first occurrence of a text: where the form written there starts.
/// @param text The text.
/// @param needle What to find.
/// @return Its place.
lisp::TextPlace placeOf(std::string_view text, std::string_view needle) {
	const std::size_t offset = text.find(needle);
	REQUIRE(offset != std::string_view::npos);
	return affresco::lisp::edit::placeOf(text, offset);
}

/// The ids of a built node's children, in order.
/// @param node The node.
/// @return Their ids, "" for one without.
std::vector<std::string> childIds(const json& node) {
	std::vector<std::string> ids;
	for(const json& child : node.value("children", json::array())) ids.push_back(child.value("id", ""));
	return ids;
}

/// The bar's node in a built tree.
/// @param text The program's text.
/// @return The node.
json barOf(std::string_view text) {
	const json tree = lisp::buildText(text, "bar.lisp");
	return tree["root"]["children"][0];
}

/// A file's text.
/// @param path The file.
/// @return Its text.
std::string readText(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}

/// What the round trips over one file did.
struct RoundTrips {
	std::size_t nodes = 0;             ///< Literal nodes given a keyword and had it removed.
	std::size_t moves = 0;             ///< Children moved and moved back.
	std::size_t refusals = 0;          ///< Moves refused for a comment that wouldn't fit.
	std::vector<std::string> failures; ///< What went wrong, by place.
};

/// Round-trips a move of a node form's first literal child: to the end (or the start) and back, giving the same bytes.
/// @param text The text.
/// @param place Where the node's form starts.
/// @param where Its place, for failures.
/// @param trips Where the counts go.
void roundTripMove(const std::string& text, lisp::TextPlace place, const std::string& where, RoundTrips& trips) {
	std::vector<lisp::ChildForm> children;
	if(!lisp::childFormsOf(text, place, children).empty() || children.size() < 2) return;
	const auto literal = std::ranges::find_if(children, [](const lisp::ChildForm& child) { return child.literal; });
	if(literal == children.end()) return;
	const auto from = static_cast<std::size_t>(literal - children.begin());
	const std::size_t to = from + 1 < children.size() ? children.size() - 1 : 0;
	const lisp::TextEdit moved = lisp::reorderChild(text, place, from, to);
	if(!moved.made()) {
		if(!moved.refusal.contains("comment")) trips.failures.push_back(where + " move: " + moved.refusal);
		++trips.refusals;
		return;
	}
	const lisp::TextEdit back = lisp::reorderChild(moved.text, place, to, from);
	if(!back.made() || back.text != text) trips.failures.push_back(where + " move back: " + back.refusal);
	++trips.moves;
}

/// Round-trips every literal node form of a text: a keyword set then removed, and its first literal child moved to
/// the end and back, each giving the same bytes.
/// @param text The text.
/// @param name The file's name, for failures.
/// @param trips Where the counts go.
void roundTrip(const std::string& text, const std::string& name, RoundTrips& trips) {
	const lisp::edit::SourceForms forms(text);
	for(std::size_t index = 0; index < forms.forms().size(); ++index) {
		if(forms.forms()[index].kind != affresco::notation::TokenKind::OpenNode || !forms.notLiteralNode(index).empty())
			continue;
		const lisp::TextPlace place = lisp::edit::placeOf(text, forms.forms()[index].open);
		const std::string where = name + ":" + std::to_string(place.line) + ":" + std::to_string(place.column);
		const lisp::TextEdit set = lisp::setKeyword(text, place, "sculptProbe", "true");
		const lisp::TextEdit removed = set.made() ? lisp::removeKeyword(set.text, place, "sculptProbe") : set;
		if(!removed.made() || removed.text != text) trips.failures.push_back(where + " keyword: " + removed.refusal);
		++trips.nodes;
		roundTripMove(text, place, where, trips);
	}
}

/// The first failures of round trips, one a line.
/// @param trips The round trips.
/// @return The text.
std::string firstFailures(const RoundTrips& trips) {
	std::string text;
	for(std::size_t index = 0; index < trips.failures.size() && index < 20; ++index)
		text.append(trips.failures[index]).append("\n");
	return text;
}

} // namespace

TEST_CASE("lisp edit: a child moves among its siblings with its comments, and back") {
	const std::string text(kBar);
	const lisp::TextPlace bar = placeOf(text, "(row#bar");
	std::vector<lisp::ChildForm> children;
	REQUIRE(lisp::childFormsOf(text, bar, children).empty());
	REQUIRE(children.size() == 4);
	CHECK(children[0].head == "button#open");
	CHECK(children[2].head == "tool-button");
	CHECK_FALSE(children[2].literal);
	CHECK(children[3].literal);

	const lisp::TextEdit moved = lisp::reorderChild(text, bar, 0, 1);
	REQUIRE(moved.made());
	CHECK(moved.text.find("(row#bar :gap 4\n     (button#save :text \"Save\") ; saves\n     ;; the first two\n"
	                      "     (button#open :text \"Open\")\n     ~(tool-button \"close\")") != std::string::npos);
	CHECK(childIds(barOf(moved.text)) == std::vector<std::string>{"save", "open", "close", "list"});
	const lisp::TextEdit back = lisp::reorderChild(moved.text, bar, 1, 0);
	REQUIRE(back.made());
	CHECK(back.text == text);

	// Past a child a call makes, to the end: the others shift, the space between them stays
	const lisp::TextEdit last = lisp::reorderChild(text, bar, 0, 3);
	REQUIRE(last.made());
	CHECK(childIds(barOf(last.text)) == std::vector<std::string>{"save", "close", "list", "open"});
	CHECK(lisp::reorderChild(last.text, bar, 3, 0).text == text);
	CHECK(lisp::reorderChild(text, bar, 1, 1).text == text);
}

TEST_CASE("lisp edit: a move is refused where the text doesn't write the part out") {
	const std::string text(kBar);
	const lisp::TextPlace bar = placeOf(text, "(row#bar");
	CHECK(lisp::reorderChild(text, bar, 2, 0).refusal.find("worked out by `tool-button`") != std::string::npos);
	CHECK(lisp::reorderChild(text, bar, 0, 4).refusal.find("4 children") != std::string::npos);
	CHECK(lisp::reorderChild(text, placeOf(text, "(label#item"), 0, 0).refusal.find("`repeat`") != std::string::npos);
	CHECK(lisp::reorderChild(text, placeOf(text, "(tool-button \"close\")"), 0, 0).refusal.find("which runs") !=
	      std::string::npos);
	CHECK(lisp::reorderChild(text, placeOf(text, "(repeat"), 0, 0).refusal.find("which runs") != std::string::npos);
	CHECK(lisp::reorderChild(text, {200, 1}, 0, 1).refusal.find("no form starts") != std::string::npos);
	CHECK(lisp::reorderChild(text, placeOf(text, ":gap"), 0, 1).refusal.find("no form starts") != std::string::npos);
	CHECK(lisp::reorderChild("(row#r (a#x", {1, 1}, 0, 1).refusal.find("can't be read") != std::string::npos);

	// A comment that ends a line can't go where a form follows on that line
	const std::string commented = "(row#r (a#x) ; first\n  (b#y) (c#z))";
	CHECK(lisp::reorderChild(commented, {1, 1}, 0, 2).refusal.find("comment") != std::string::npos);
	CHECK(lisp::reorderChild(commented, {1, 1}, 1, 0).refusal.find("comment") != std::string::npos);
	const lisp::TextEdit swapped = lisp::reorderChild(commented, {1, 1}, 1, 2);
	CHECK(swapped.made());
	CHECK(swapped.text == "(row#r (a#x) ; first\n  (c#z) (b#y))");
	CHECK(lisp::buildText(swapped.text)["children"][1]["id"] == "z");
}

TEST_CASE("lisp edit: a keyword is set where the form's layout puts it, and removed to the same bytes") {
	const std::string text(kBar);
	const lisp::TextPlace save = placeOf(text, "(button#save");
	const lisp::TextEdit tucked = lisp::setKeyword(text, save, "tucked", "true");
	REQUIRE(tucked.made());
	CHECK(tucked.text.find("(button#save :tucked true :text \"Save\") ; saves") != std::string::npos);
	CHECK(barOf(tucked.text)["children"][1]["tucked"] == true);
	CHECK(lisp::removeKeyword(tucked.text, save, "tucked").text == text);

	// The next form on a line of its own: the keyword gets one, indented as it
	const lisp::TextPlace list = placeOf(text, "(column#list");
	const lisp::TextEdit filtered = lisp::setKeyword(text, list, "filter", "~state.query");
	REQUIRE(filtered.made());
	CHECK(filtered.text.find("(column#list\n       :filter ~state.query\n       ~(repeat") != std::string::npos);
	CHECK(barOf(filtered.text)["children"][3]["filter"] == "{{state.query}}");
	CHECK(lisp::removeKeyword(filtered.text, list, "filter").text == text);

	// A keyword it has: its value is replaced where it is
	const lisp::TextEdit gap = lisp::setKeyword(text, placeOf(text, "(row#bar"), "gap", "8");
	REQUIRE(gap.made());
	CHECK(gap.text.find("(row#bar :gap 8\n") != std::string::npos);
	CHECK(lisp::setKeyword(gap.text, placeOf(text, "(row#bar"), "gap", "4").text == text);

	// A node of a view's template is written out: whether the view runs more than once is the caller's check
	CHECK(lisp::setKeyword(text, placeOf(text, "(button :id"), "tucked", "true").made());
	// An id written apart from the head: the keyword comes after it
	CHECK(lisp::setKeyword("(row #r :gap 1)", {1, 1}, "tucked", "true").text == "(row #r :tucked true :gap 1)");
}

TEST_CASE("lisp edit: a keyword's removal takes its line, or the space before it") {
	CHECK(lisp::removeKeyword("(row#r :gap 1 :tucked true)", {1, 1}, "tucked").text == "(row#r :gap 1)");
	CHECK(lisp::removeKeyword("(row#r\n  :tucked true\n  :gap 1)", {1, 1}, "tucked").text == "(row#r\n  :gap 1)");
	CHECK(lisp::removeKeyword("(row#r\n  :tucked true :gap 1)", {1, 1}, "tucked").text == "(row#r\n  :gap 1)");
	CHECK(lisp::removeKeyword("(row#r :gap 1\n  :tucked true)", {1, 1}, "tucked").text == "(row#r :gap 1)");
	CHECK(lisp::removeKeyword("(row#r :gap 1 ; g\n  :tucked true)", {1, 1}, "tucked").text == "(row#r :gap 1 ; g\n  )");
	CHECK(lisp::removeKeyword("(row#r\r\n  :tucked true\r\n  :gap 1)", {1, 1}, "tucked").text == "(row#r\r\n  :gap 1)");
	CHECK(lisp::setKeyword("(row#r\r\n  :gap 1)", {1, 1}, "tucked", "true").text ==
	      "(row#r\r\n  :tucked true\r\n  :gap 1)");
}

TEST_CASE("lisp edit: a keyword edit is refused where the text doesn't write the node out, or the edit is wrong") {
	const std::string text(kBar);
	const lisp::TextPlace save = placeOf(text, "(button#save");
	CHECK(lisp::setKeyword(text, placeOf(text, "(label#item"), "tucked", "true").refusal.find("`repeat`") !=
	      std::string::npos);
	CHECK(lisp::setKeyword(text, placeOf(text, "(tool-button \"close\")"), "tucked", "true")
	          .refusal.find("`tool-button`") != std::string::npos);
	CHECK(lisp::setKeyword(text, save, "a b", "true").refusal.find("plain word") != std::string::npos);
	CHECK(lisp::setKeyword(text, save, "tucked", "true false").refusal.find("one form") != std::string::npos);
	CHECK(lisp::setKeyword(text, save, "tucked", "true ; why").refusal.find("one form") != std::string::npos);
	CHECK(lisp::setKeyword(text, save, "tucked", "(").refusal.find("can't be read") != std::string::npos);
	CHECK(lisp::setKeyword(text, save, "tucked", "").refusal.find("one form") != std::string::npos);
	CHECK(lisp::removeKeyword(text, save, "tucked").refusal.find("no keyword :tucked") != std::string::npos);
	CHECK(lisp::removeKeyword(text, placeOf(text, "(defview bar"), "tucked").refusal.find("which runs") !=
	      std::string::npos);
	CHECK(lisp::setKeyword("(row#r ~(if c `(a#x) `(b#y)))", {1, 16}, "tucked", "true").made());
	CHECK(lisp::setKeyword("(row#r #?(:web (a#x)))", {1, 16}, "tucked", "true").refusal.find("conditional") !=
	      std::string::npos);
	CHECK(lisp::setKeyword("(row#r ~@[`(a#x)])", {1, 12}, "tucked", "true").refusal.find("~@") != std::string::npos);
}

TEST_CASE("lisp edit: a state key goes after the last one, separated as it is, and comes out to the same bytes") {
	const std::string text(kBar);
	const lisp::TextEdit added = lisp::addDefstate(text, "filter", "\"\"");
	REQUIRE(added.made());
	CHECK(added.text.find("(defstate items [])\n\n(defstate filter \"\")\n\n(defview tool-button") !=
	      std::string::npos);
	CHECK(lisp::buildText(added.text, "bar.lisp")["state"]["filter"] == "");
	CHECK(lisp::removeDefstate(added.text, "filter").text == text);

	const lisp::TextEdit afterNs = lisp::addDefstate("(ns demo.x) ; the file\n", "open", "false");
	CHECK(afterNs.text == "(ns demo.x) ; the file\n\n(defstate open false)\n");
	CHECK(lisp::removeDefstate(afterNs.text, "open").text == "(ns demo.x) ; the file\n");
	CHECK(lisp::addDefstate("", "open", "false").text == "(defstate open false)");
	CHECK(lisp::addDefstate("(defn f \"F.\" [] 1)\n", "open", "false").text ==
	      "(defn f \"F.\" [] 1)\n\n(defstate open false)\n");

	CHECK(lisp::addDefstate(text, "query", "1").refusal.find("already defined here, by defstate") != std::string::npos);
	CHECK(lisp::addDefstate(text, "bar", "1").refusal.find("by defview") != std::string::npos);
	CHECK(lisp::addDefstate(text, "a.b c", "1").refusal.find("plain word") != std::string::npos);
	CHECK(lisp::addDefstate(text, "x", "1 2").refusal.find("one form") != std::string::npos);
	CHECK(lisp::removeDefstate(text, "nothing").refusal.find("no defstate") != std::string::npos);
}

TEST_CASE("lisp edit: a place in a file counted from a definition's start") {
	CHECK(lisp::placeWithin({10, 5}, {10, 3}).line == 1);
	CHECK(lisp::placeWithin({10, 5}, {10, 3}).column == 3);
	CHECK(lisp::placeWithin({12, 5}, {10, 3}).line == 3);
	CHECK(lisp::placeWithin({12, 5}, {10, 3}).column == 5);
	CHECK(lisp::placeWithin({9, 5}, {10, 3}).line == 0);
	// Columns count characters, not bytes
	CHECK(lisp::setKeyword("(label :text \"é\") (row#r)", {1, 19}, "tucked", "true").text ==
	      "(label :text \"é\") (row#r :tucked true)");
}

TEST_CASE("lisp edit: every example program's node forms round-trip, an edit then its inverse giving the same bytes") {
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	RoundTrips flow;
	RoundTrips all;
	for(const auto& entry : std::filesystem::recursive_directory_iterator(examples)) {
		if(!entry.is_regular_file() || entry.path().extension() != ".lisp") continue;
		const std::string name = std::filesystem::relative(entry.path(), examples).generic_string();
		roundTrip(readText(entry.path()), name, name.starts_with("flow/lisp/") ? flow : all);
	}
	CHECK_MESSAGE(flow.failures.empty(), firstFailures(flow));
	CHECK_MESSAGE(all.failures.empty(), firstFailures(all));
	MESSAGE("Flow: " << flow.nodes << " nodes, " << flow.moves << " moves, " << flow.refusals << " refused; others: "
	                 << all.nodes << " nodes, " << all.moves << " moves, " << all.refusals << " refused");
	CHECK(flow.nodes > 300);
	CHECK(flow.moves > 50);
	CHECK(all.nodes > flow.nodes);
}
