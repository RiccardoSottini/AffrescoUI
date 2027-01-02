/// @file
/// Unit tests for the notation module: the Lisp notation spells exactly the JSON tree (every example file, key
/// order included), is written canonically, reads the edge cases right, and refuses bad text with its line and column
/// within its limits.

#include "Examples.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/notation/Notation.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::notation::Notation;
using affresco::notation::NotationError;

namespace {

/// Writes a value in the Lisp notation.
/// @param value The value.
/// @return Its text.
std::string lisp(const json& value) { return affresco::notation::write(value, Notation::Lisp); }

/// Reads a text in the Lisp notation.
/// @param text The text.
/// @return Its value.
json fromLisp(std::string_view text) { return affresco::notation::read(text, Notation::Lisp); }

/// Reads a file's text.
/// @param file The file.
/// @return Its bytes.
std::string textOf(const std::filesystem::path& file) {
	const std::ifstream in(file, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

/// Checks that a value reads back from its Lisp text exactly, key order included, and that writing it again
/// gives the same text.
/// @param value The value.
void roundTrips(const json& value) {
	const std::string text = lisp(value);
	const json back = fromLisp(text);
	CHECK(back.dump() == value.dump()); // dump(): ordered_json's == would also compare, but this shows the difference
	CHECK(lisp(back) == text);
}

/// The error reading a text gives.
/// @param text The text.
/// @return The error, or a NotationError at line 0 if it read.
NotationError errorOf(std::string_view text) {
	try {
		static_cast<void>(fromLisp(text));
	} catch(const NotationError& error) {
		return error;
	}
	return {"", 0, 0, "it read"};
}

} // namespace

TEST_CASE("notation: every example, and every JSON document the tests have, reads back exactly from its Lisp text, "
          "which is canonical") {
	int files = 0;
	const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
	for(const auto& entry : std::filesystem::directory_iterator(examples)) {
		if(!std::filesystem::exists(entry.path() / "lisp" / "app.lisp")) continue;
		const std::string app = entry.path().filename().string();
		CAPTURE(app);
		roundTrips(affresco::test::builtExample(app));
		++files;
	}
	CHECK(files > 10);
	for(const std::filesystem::path& folder : {examples, examples.parent_path() / "tests" / "render"})
		for(const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
			if(entry.path().extension() != ".json") continue;
			CAPTURE(entry.path().string());
			roundTrips(affresco::parseUntrusted(textOf(entry.path())));
			++files;
		}
	CHECK(files > 100);
}

TEST_CASE("notation: a node is written with its type and id as its head, its children one per line") {
	const json node = json::parse(R"({"type": "node", "id": "x"})"); // the word node can't be a head: :type node
	CHECK(lisp(node) == "(node :type node :id x)\n");
	const json insights = json::parse(R"({"type": "panel", "id": "insights", "color": "transparent", "children": [
		{"id": "title", "style": "caption", "anchors": {"left": 0, "top": 0}, "text": "{{t('burndown.title')}}"},
		{"type": "column", "id": "list", "gap": 4}]})");
	CHECK(lisp(insights) ==
	      "(panel#insights :color transparent\n"
	      "  (node#title :style caption :anchors {:left 0 :top 0} :text \"{{t('burndown.title')}}\")\n"
	      "  (column#list :gap 4))\n");
	roundTrips(insights);
	// Every key keeps its place: an id before the type, a key before the id, children that aren't last
	CHECK(lisp(json::parse(R"({"id": "a", "type": "row"})")) == "(node#a :type row)\n");
	CHECK(lisp(json::parse(R"({"use": "chip", "id": "a"})")) == "(node :use chip :id a)\n");
	CHECK(lisp(json::parse(R"({"type": "row", "gap": 1, "id": "a"})")) == "(row :gap 1 :id a)\n");
	roundTrips(json::parse(R"({"type": "row", "id": "a", "children": [{"id": "b"}], "gap": 2})"));
	roundTrips(json::parse(R"({"type": "row", "id": "a", "children": "not a list"})"));
	CHECK(lisp(json::parse(R"({"type": "row", "id": "a", "children": []})")) == "(row#a :children [])\n");
	CHECK(lisp(json::parse(R"({"type": "my row", "id": "a"})")) == "(node :type \"my row\" :id a)\n");
	// An id that isn't a plain word is a key, in its place; the old spellings still read
	CHECK(lisp(json::parse(R"({"type": "label", "id": "{{'nav-' + tab}}"})")) == "(label :id \"{{'nav-' + tab}}\")\n");
	CHECK(fromLisp("(label #a)") == fromLisp("(label#a)"));
	CHECK(fromLisp("(label #\"a b\")") == fromLisp("(label :id \"a b\")"));
	CHECK(fromLisp("(node#a :type row)") == json::parse(R"({"id": "a", "type": "row"})"));
	// A type the language runs is never a head, so that the file means the same to the language (modules/shared/lisp)
	CHECK(lisp(json::parse(R"({"type": "not", "id": "a", "x": 1})")) == "(node :type not :id a :x 1)\n");
	CHECK(lisp(json::parse(R"({"id": "a", "type": "range"})")) == "(node#a :type range)\n");
	roundTrips(json::parse(R"({"type": "map", "children": [{"type": "defn"}]})"));
}

TEST_CASE("notation: only what is a node is written with parentheses") {
	CHECK(lisp(json::parse(R"({"item": {"id": "string", "name": "string"}})")) ==
	      "{:item {:id string :name string}}\n");
	CHECK(lisp(json::parse(R"({"id": 3, "type": "row"})")) == "(node :id 3 :type row)\n");
	CHECK(lisp(json::parse(R"({"use": "chip"})")) == "(node :use chip)\n");
	CHECK(lisp(json::parse(R"({"children": 3})")) == "(node :children 3)\n");
	// In a list of children, any object is a node, written after its parent's properties or as a key
	const json children = json::parse(R"({"type": "row", "children": [{"id": "a"}, {"text": "b"}, {}, 1]})");
	CHECK(lisp(children) == "(row\n  (node#a)\n  (node :text b)\n  (node)\n  1)\n");
	roundTrips(children);
	CHECK(lisp(json::parse(R"({"type": "row", "children": [{"id": "a"}], "gap": 1})")) ==
	      "(row :children [(node#a)] :gap 1)\n");
}

TEST_CASE("notation: a scenario's steps and an event are maps, whatever keys they have") {
	const json typed = json::parse(R"({"steps": [{"type": "pri"}, {"type": "a", "nth": 1}, {"click": "#menu"}],
		"event": {"type": "status", "online": true}})");
	const std::string text = affresco::notation::write(typed, affresco::notation::Notation::Lisp);
	CHECK(text == "{:steps [{:type pri} {:type a :nth 1} {:click \"#menu\"}] :event {:type status :online true}}\n");
	CHECK(affresco::notation::read(text, affresco::notation::Notation::Lisp) == typed);
	CHECK(affresco::notation::format(text) == text);
	// What a step holds is written as anywhere else
	const json added = json::parse(R"({"steps": [{"revision": {"add": {"/root/children/-": {"type": "label"}}}}]})");
	CHECK(affresco::notation::write(added, affresco::notation::Notation::Lisp) ==
	      "{:steps [{:revision {:add {\"/root/children/-\" (label)}}}]}\n");
}

TEST_CASE("notation: display text is in quotes, keys that aren't words are strings, and continuation lines align") {
	CHECK(lisp(json::parse(R"({"title": "Cut", "style": "caption"})")) == "{:title \"Cut\" :style caption}\n");
	CHECK(lisp(json::parse(R"({"Title": 1})")) == "{:Title 1}\n"); // a key is a name, not text
	CHECK(fromLisp("{:title Cut}") == json::parse(R"({"title": "Cut"})"));
	const json keys = json::parse(R"({"ctrl+f": "find", "a": 1})");
	CHECK(lisp(keys) == "{\"ctrl+f\" find :a 1}\n");
	CHECK(fromLisp("{:\"ctrl+f\" find :a 1}") == keys);
	CHECK(lisp(json::parse(R"({"type": "row", "a b": 1})")) == "(row :\"a b\" 1)\n"); // in a node a string is a child
	CHECK(errorOf("{\"a\" 1 :a 2}").message() == "the key \"a\" twice: a key has one value");
	// One column past the opener for maps and lists, two spaces for a node's body
	json wide = json::object();
	for(int i = 0; i < 12; ++i) wide["member" + std::to_string(i)] = std::string(12, 'x');
	const std::string text =
	    lisp(json{{"wide", wide}, {"items", json::array({std::string(70, 'a'), std::string(70, 'b')})}});
	CHECK(text.starts_with("{:wide {:member0 xxxxxxxxxxxx\n        :member1 xxxxxxxxxxxx\n"));
	CHECK(text.contains(" :items [" + std::string(70, 'a') + "\n         " + std::string(70, 'b') + "]}\n"));
	const json node = json::parse(R"({"type": "row", "id": "r", "children": [{"type": "label", "id": "é"}]})");
	CHECK(lisp(node) == "(row#r\n  (label :id \"é\"))\n");
	const std::string wideText = lisp(json{{"éé", wide}}); // columns count characters
	CHECK(wideText.contains("\n       :member1"));
}

TEST_CASE("notation: commas are spaces, and #_ discards the next form") {
	CHECK(fromLisp("[1, 2,3 ,4]") == json::array({1, 2, 3, 4}));
	CHECK(fromLisp("{:a 1, :b 2}") == json::parse(R"({"a": 1, "b": 2})"));
	CHECK(fromLisp("[1 #_ 2 3]") == json::array({1, 3}));
	CHECK(fromLisp("[1 #_[2 [3] (x :y z)] 4]") == json::array({1, 4}));
	CHECK(fromLisp("[1 #_ #_ 2 3 4]") == json::array({1, 4})); // two discards take two forms
	CHECK(fromLisp("[#_\"a\" #_:b 1]") == json::array({1}));
	CHECK(fromLisp("(row #_ :gap 1)") == json::parse(R"({"type": "row", "children": [1]})"));
	CHECK(fromLisp("#_ 1 2") == 2);
	CHECK(fromLisp("(row #_x)") == json::parse(R"({"type": "row", "id": "_x"})")); // #_x is the id it always was
	CHECK(errorOf("[#_]").message() == "expected a form to discard, found ']'");
	CHECK(errorOf("#_").message().starts_with("expected a form to discard after the #_"));
	CHECK(errorOf("#_ [ 1").message().starts_with("expected a form to discard after the #_"));
	CHECK(errorOf("#_ [ 1 )").message() == "expected a form to discard, found ')'");
	const std::string deep(100000, '[');
	CHECK(errorOf("#_ " + deep).message() == "nested more than 256 levels deep");
}

TEST_CASE("notation: formatting keeps comments and discarded forms") {
	using affresco::notation::format;
	CHECK(format("; top\n(label#a) ; end\n; after\n") == "; top\n(label#a) ; end\n; after\n");
	CHECK(format("[1 2 3]\n") == "[1 2 3]\n");
	const std::string list = "[1 ; one\n ; before two\n 2\n ; last\n ]\n";
	CHECK(format(list) == list);
	const std::string map = "{:a 1 ; one\n ; before b\n :b [2 ; two\n     ]}\n";
	CHECK(format(map) == map);
	const std::string node = "(row#a ; the row\n  :gap 2 ; the gap\n  ; the child\n  (label#b :text x) ; done\n  )\n";
	CHECK(format(node) == node);
	// Moved, never lost
	CHECK(format("(row ; c\n #a :gap 2)").contains("; c"));
	CHECK(format("{:a ; between\n 1 :b 2}") == "{:a 1 ; between\n :b 2}\n");
	CHECK(format("[ ; first\n 1]") == "[\n ; first\n 1]\n");
	CHECK(format("[#_ (x :y z) 1]") == "[\n #_ (x :y z)\n 1]\n");
	CHECK(format("(row\n  (label) ; c\n)") == "(row\n  (label) ; c\n  )\n");
	CHECK(format("(row ; only\n)") == "(row ; only\n  )\n");
	CHECK(format("[;a\n]") == "[\n ;a\n ]\n");
	// Found by fuzzing (tests/fuzz, notation): a comment before a node's type was lost when the type became its head
	CHECK(format("{:f ; c\n (node :type box :children [])}") ==
	      "{:f (node\n      ; c\n      :type box\n      :children [])}\n");
	// Canonical: the same tree, and twice is once
	for(const char* text :
	    {"; a\n[1 ; b\n 2]", "(row ; c\n #a ; d\n :x 1 ; e\n (y ; f\n ) ; g\n ; h\n)", "{;a\n:a [;b\n] ;c\n;d\n}",
	     "1 ;x", "#_ 1 2 #_ 3", "(node ;a\n)", "(row :children [;a\n (x)])", "(row #_a :b 1 #_(c) #_ d)",
	     "(node ; a\n :type box ; b\n #c (label))"}) {
		CAPTURE(text);
		const std::string once = format(text);
		CHECK(fromLisp(once).dump() == fromLisp(text).dump());
		CHECK(format(once) == once);
	}
	// No comments: what write() writes
	const json value = json::parse(R"({"type": "row", "id": "r", "gap": 2, "children": [{"type": "label"}]})");
	CHECK(format("(row #r :gap 2 (label))") == lisp(value));
}

TEST_CASE("notation: strings are bare words or quoted, and read back the same") {
	const std::vector<std::pair<std::string, std::string>> strings = {{"true", R"("true")"},
	                                                                  {"false", R"("false")"},
	                                                                  {"nil", R"("nil")"},
	                                                                  {"node", "node"},
	                                                                  {"", R"("")"},
	                                                                  {"a b", R"("a b")"},
	                                                                  {"1", R"("1")"},
	                                                                  {"-1", R"("-1")"},
	                                                                  {"-", R"("-")"},
	                                                                  {"12px", R"("12px")"},
	                                                                  {":a", R"(":a")"},
	                                                                  {"#a", R"("#a")"},
	                                                                  {"a;b", R"("a;b")"},
	                                                                  {"(a)", R"~("(a)")~"},
	                                                                  {"end\n", R"("end\n")"},
	                                                                  {"\n", R"("\n")"},
	                                                                  {"tab\there", R"("tab\there")"},
	                                                                  {"quote\"s", R"("quote\"s")"},
	                                                                  {"back\\slash", R"("back\\slash")"},
	                                                                  {"x\x01y", R"("x\u0001y")"},
	                                                                  {"caf\u00e9", "\"caf\u00e9\""},
	                                                                  {"\U0001F600", "\"\U0001F600\""},
	                                                                  {"a.b-c_d@e$f", "a.b-c_d@e$f"},
	                                                                  {"Cut", R"("Cut")"},
	                                                                  {"@color.accent", "@color.accent"},
	                                                                  {"$t", "$t"}};
	for(const auto& [value, written] : strings) {
		CAPTURE(written);
		CHECK(lisp(value) == written + "\n");
		roundTrips(value);
	}
	// A word of another place reads as it is, and is written in quotes
	CHECK(fromLisp("osteria/menu") == "osteria/menu");
	CHECK(lisp("osteria/menu") == "\"osteria/menu\"\n");
	CHECK_THROWS(fromLisp("a/b/c"));
	CHECK_THROWS(fromLisp("a/"));
	// Keys and ids that aren't plain words are quoted too
	const json keys = json::parse(R"({"#root/color": 1, "": 2, "true": 3, "a b": 4, "ok": 5})");
	CHECK(lisp(keys) == "{\"#root/color\" 1 \"\" 2 \"true\" 3 \"a b\" 4 :ok 5}\n");
	roundTrips(keys);
	const json id = json::parse(R"({"type": "label", "id": "{{'nav-' + tab}}"})");
	roundTrips(id);
	CHECK(fromLisp("\"\\u00e9\\ud83d\\ude00\"") == "\u00e9\U0001F600"); // escapes, a surrogate pair
}

TEST_CASE("notation: numbers, true, false, nil and the empty values") {
	const json values = json::parse(R"([0, -0, 1, -1, 1.5, -2.25, 1e10, 1E-7, -3.5e+300, 18446744073709551615,
		-9223372036854775808, 0.1, true, false, null, {}, [], [[]], {"a": {}}])");
	roundTrips(values);
	CHECK(lisp(json::parse("[1, -2.5, true, null, {}, []]")) == "[1 -2.5 true nil {} []]\n");
	CHECK(fromLisp("1e2") == json(100.0));
	CHECK(fromLisp("-0.5").get<double>() == -0.5);
	for(const char* scalar : {"\"a\"", "1", "nil", "true", "word"}) roundTrips(fromLisp(scalar));
	// A number that isn't finite, which only a computed value can hold, is nil, as JSON writes it null; never the
	// bare word null, which would read back as a string
	const json computed = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1.0};
	CHECK(lisp(computed) == "[nil nil 1.0]\n");
	CHECK(fromLisp(lisp(computed)) == json::parse(computed.dump()));
}

TEST_CASE("notation: long values break over lines, the same way every time") {
	json row = {{"type", "row"}, {"id", "r"}};
	for(int i = 0; i < 30; ++i) row["key" + std::to_string(i)] = i;
	const std::string text = lisp(row);
	CHECK(text.starts_with("(row#r :key0 0\n  :key1 1\n"));
	for(std::size_t start = 0, end = 0; start < text.size(); start = end + 1) {
		end = text.find('\n', start);
		CHECK(end - start <= 120);
	}
	roundTrips(row);
	const json list = json::array({std::string(200, 'a'), std::string(10, 'b')});
	CHECK(lisp(list) == "[" + std::string(200, 'a') + "\n " + std::string(10, 'b') + "]\n");
}

TEST_CASE("notation: comments and spaces are only between values") {
	CHECK(fromLisp("; a screen\n(label #a ; its id\n  :text \"a ; not a comment\") ; done\n") ==
	      json::parse(R"({"type": "label", "id": "a", "text": "a ; not a comment"})"));
	CHECK(fromLisp("\xEF\xBB\xBF[1\t2\r\n3]") == json::array({1, 2, 3})); // a byte order mark, tabs and CRLF
	CHECK(fromLisp("(row #a(label #b)[1])") == json::parse(R"({"type":"row","id":"a","children":[{"type":"label",
		"id":"b"},[1]]})"));
}

TEST_CASE("notation: a problem is reported at its line and column") {
	const NotationError open = errorOf("(row #a\n  (label #b :text hi)\n");
	CHECK(open.line() == 3);
	CHECK(open.column() == 1);
	CHECK(open.message() == "expected ')' to close the node opened at line 1, column 1");
	CHECK(std::string(open.what()) ==
	      "AffrescoUI screen: line 3, column 1: expected ')' to close the node opened at line 1, column 1");

	const NotationError unicode = errorOf("[\"\u65e5\u672c\" 12px]");
	CHECK(unicode.line() == 1);
	CHECK(unicode.column() == 7); // characters, not bytes
	CHECK(unicode.message().starts_with("unexpected '12px'"));

	CHECK(errorOf("\"never ends").message() == "a string that never ends: expected '\"'");
	CHECK(errorOf("{:a 1 :a 2}").message() == "the key \"a\" twice: a key has one value");
	CHECK(errorOf("(row #a #b)").message() == "the key \"id\" twice: a key has one value");
	CHECK(errorOf("(row #a (label #b) :gap 2)").message() == "':gap' after the node's children: properties come first");
	CHECK(errorOf("(row :children [] (label #b))").message() ==
	      "a node with :children and children after its properties");
	CHECK(errorOf("{:a}").message() == "expected a value, found '}'");
	CHECK(errorOf("{a 1}").message() == "expected a key (:name) or '}', found 'a'");
	CHECK(errorOf(":a 1").message() == "a key (':a') outside an object or a node");
	CHECK(errorOf("#a").message() == "an id ('#a') outside a node");
	CHECK(errorOf("(1 #a)").message() == "expected the node's type, or node, after '(', found '1'");
	CHECK(errorOf("(true)").message().starts_with("expected the node's type"));
	CHECK(errorOf("()").message().starts_with("expected the node's type"));
	CHECK(errorOf("{:1 2}").message().starts_with("expected a word or a string in quotes after ':'"));
	CHECK(errorOf("").message() == "expected a value, found the end of the text");
	CHECK(errorOf("1 2").message() == "expected the end of the text after the value, found '2'");
	CHECK(errorOf("]").message() == "expected a value, found ']'");
	CHECK(errorOf("\"a\"b").message() == "expected a space or a bracket after the string's closing quote");
	CHECK(errorOf("\"\\x\"").message().starts_with("a string in quotes that JSON can't read"));
	CHECK(errorOf("\"\x01\"").message().starts_with("a string in quotes that JSON can't read"));
	CHECK(errorOf("\"\xFF\"").message().starts_with("a string in quotes that JSON can't read"));
	CHECK(errorOf("01").message().starts_with("unexpected '01'"));
	CHECK(errorOf("1.").message().starts_with("unexpected '1.'"));
	CHECK(errorOf("caf\xC3\xA9").message().starts_with("unexpected")); // a bare word is ASCII
	CHECK(errorOf("1e400").message() == "a number too large: '1e400'");
	CHECK(errorOf(std::string(41, '1')).message() == "a number longer than 40 characters");
	// What an error quotes is short, and cut between characters: a key or a word can be as long as the text
	const std::string key(100000, 'k');
	std::string twice = "{:";
	twice.append(key).append(" 1 :").append(key).append(" 2}");
	CHECK(errorOf(twice).message() == "the key \"" + std::string(40, 'k') + "...\" twice: a key has one value");
	const NotationError cut = errorOf("[" + std::string(39, 'a') + "\u00e9" + std::string(10, 'b') + "]");
	CHECK(cut.message() == "unexpected '" + std::string(39, 'a') +
	                           "...': not a word, a number, true, false or nil (a "
	                           "string with other characters goes in quotes)");
}

TEST_CASE("notation: nesting stops at maxNesting, counted as JSON counts it") {
	const auto nested = [](std::size_t levels) { return std::string(levels, '[') + std::string(levels, ']'); };
	CHECK(affresco::nestingDepth(fromLisp(nested(static_cast<std::size_t>(affresco::maxNesting)))) ==
	      affresco::maxNesting);
	CHECK(errorOf(nested(static_cast<std::size_t>(affresco::maxNesting) + 1)).message() ==
	      "nested more than 256 levels deep");
	CHECK(errorOf(nested(100000)).message() == "nested more than 256 levels deep"); // no recursion that deep
	// A node's children are a list inside it: two levels, as in JSON
	std::string nodes;
	for(int i = 0; i < affresco::maxNesting / 2; ++i) nodes += "(row #r" + std::to_string(i) + " ";
	CHECK(affresco::nestingDepth(fromLisp(nodes + "1" + std::string(affresco::maxNesting / 2, ')'))) ==
	      affresco::maxNesting);
	CHECK(errorOf(nodes + "(row #last 1)" + std::string(affresco::maxNesting / 2, ')')).message() ==
	      "nested more than 256 levels deep");
	// A value deeper than that is never written
	json deep = json::array();
	for(int i = 0; i < affresco::maxNesting; ++i) deep = json::array({deep});
	CHECK_THROWS_AS(static_cast<void>(lisp(deep)), affresco::DocumentError);
}

TEST_CASE("notation: garbage is refused, never crashes") {
	for(const char* text :
	    {"(",         ")",   "[",    "{",    "#",       ":",          "#\"",  ":\"",      "\\", "(row",       "(row #",
	     "(row #a :", "{:a", "[1 2", "\"\\", "\"\\u12", "(node #a (", "\x00", "\x80\x81", ";",  "  \n ; only"}) {
		CAPTURE(text);
		CHECK_THROWS_AS(static_cast<void>(fromLisp(text)), NotationError);
	}
	CHECK_THROWS_AS(static_cast<void>(fromLisp(std::string(affresco::notation::maxLispBytes + 1, ' '))), NotationError);
}

TEST_CASE("notation: the notation of a file is its extension, and JSON reads as before") {
	using affresco::notation::notationOf;
	CHECK(notationOf("board.screen.lisp") == Notation::Lisp);
	CHECK(notationOf("parts/BOARD.LISP") == Notation::Lisp);
	CHECK(notationOf("board.screen.json") == Notation::Json);
	CHECK(notationOf("board") == Notation::Json);
	CHECK(affresco::notation::notationNamed("lisp") == Notation::Lisp);
	CHECK(affresco::notation::notationNamed("json") == Notation::Json);
	CHECK_FALSE(affresco::notation::notationNamed("yaml"));
	CHECK(affresco::notation::nameOf(Notation::Lisp) == "lisp");

	// JSON goes through parseUntrusted(), errors and all; its text is written compactly
	CHECK_THROWS_AS(static_cast<void>(affresco::notation::read("{", Notation::Json)), json::parse_error);
	CHECK_THROWS_AS(static_cast<void>(affresco::notation::readDocument("{", "a.json")), json::parse_error);
	CHECK(affresco::notation::write(json::parse(R"({"b": 1, "a": [true]})"), Notation::Json) ==
	      R"({"b":1,"a":[true]})");
	CHECK(affresco::notation::jsonText("{ \"kept\" : 1 }", "a.screen.json") == "{ \"kept\" : 1 }");
	CHECK(affresco::notation::jsonText("(label#a)", "a.screen.lisp") == R"({"type":"label","id":"a"})");

	// A file's error names the file
	try {
		static_cast<void>(affresco::notation::readDocument("\n  (label", "parts/a.lisp"));
		FAIL("it read");
	} catch(const NotationError& error) {
		CHECK(std::string(error.what()) ==
		      "AffrescoUI screen: parts/a.lisp: line 2, column 9: expected ')' to close the node opened at line 2, "
		      "column 3");
	}
}

TEST_CASE("notation: a map whose file isn't known says its notation by how it starts") {
	using affresco::notation::Notation;
	using affresco::notation::notationIn;
	for(const char* lisp : {"{:format affrescoui-package}", "  { :a 1}", "; a note\n{:a 1}", "{ ; a note\n:a 1}"}) {
		CAPTURE(lisp);
		CHECK(notationIn(lisp) == Notation::Lisp);
	}
	for(const char* json : {R"({"format": "x"})", "{}", "", "  ", "[1]", "{", "null"}) {
		CAPTURE(json);
		CHECK(notationIn(json) == Notation::Json);
	}
}
