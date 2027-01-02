/// @file
/// Unit tests for the html module (modules/ui/html): what changed between two pages, the names a page can hold, and a
/// file whose texts, whatever they are, stay texts.

#include <affresco/html/Document.hpp>
#include <affresco/html/Page.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace affresco::html;

namespace {

/// Makes an element.
/// @param id Its id.
/// @param text Its text.
/// @param children What is inside it.
/// @return It.
Element element(std::uint64_t id, std::string text = {}, std::vector<Element> children = {}) {
	Element made{.id = id};
	made.text = std::move(text);
	made.children = std::move(children);
	return made;
}

/// A page of some elements.
/// @param children What is in its root, whose id is 1.
/// @return The page.
Page pageOf(std::vector<Element> children) {
	Page page;
	page.root = element(1, {}, std::move(children));
	return page;
}

/// A page made at random: a tree of elements with ids from a small range, so that two of them share many.
/// @param random Where the choices come from.
/// @return The page.
Page anyPage(std::mt19937& random) {
	std::vector<std::uint64_t> ids(30);
	for(std::size_t i = 0; i < ids.size(); ++i) ids[i] = i + 2;
	std::ranges::shuffle(ids, random);
	Page page = pageOf({});
	const auto pick = [&random](std::size_t below) { return random() % below; };
	for(std::size_t at = pick(ids.size()); at < ids.size(); ++at) {
		Element made = element(ids[at], pick(3) == 0 ? "text " + std::to_string(pick(3)) : "");
		if(pick(4) == 0) made.tag = Tag::Button;
		if(pick(2) == 0) made.attributes.set(Attribute::Name, std::to_string(pick(3)));
		if(pick(2) == 0) made.styles.set(Style::Left, std::to_string(pick(3)) + "px");
		Element* parent = &page.root;
		while(!parent->children.empty() && pick(2) == 0) parent = &parent->children[pick(parent->children.size())];
		if(!parent->text.empty()) parent = &page.root; // an element with a text has no children
		parent->children.push_back(std::move(made));
	}
	page.focus = pick(3);
	return page;
}

} // namespace

TEST_CASE("html: the changes between two pages turn one into the other") {
	std::mt19937 random(7); // NOLINT(bugprone-random-generator-seed): the same pages every time
	Page shown = anyPage(random);
	for(int round = 0; round < 500; ++round) {
		const Page wanted = anyPage(random);
		// An element that goes into another parent is taken out and added again: its id is free by then
		affresco::html::apply(shown, difference(shown, wanted));
		REQUIRE(shown.root == wanted.root);
		REQUIRE(shown.focus == wanted.focus);
		REQUIRE(difference(shown, wanted).empty());
	}
}

TEST_CASE("html: a small change is a small list") {
	std::vector<Element> rows;
	rows.reserve(1000);
	for(std::uint64_t i = 0; i < 1000; ++i) rows.push_back(element(10 + i, "row " + std::to_string(i)));
	const Page before = pageOf(rows);

	Page after = before;
	after.root.children[500].text = "changed";
	CHECK(encode(difference(before, after)) == R"([["text",510,"changed"]])");

	after = before;
	after.root.children.erase(after.root.children.begin() + 3);
	CHECK(encode(difference(before, after)) == R"([["remove",13]])");

	after = before;
	std::ranges::rotate(after.root.children, after.root.children.begin() + 1);
	CHECK(encode(difference(before, after)) == R"([["move",1,10,0]])");

	after = before;
	after.root.children.insert(after.root.children.begin(), element(5, "new"));
	CHECK(encode(difference(before, after)) == R"([["add",1,10,[5,"div",{},{},"new"]]])");

	after = before;
	after.root.attributes.set(Attribute::Name, "Rows");
	after.focus = 12;
	CHECK(encode(difference(before, after)) == R"([["attribute",1,"aria-label","Rows"],["focus",12]])");
	const Page& named = after;
	const Page& unnamed = before;
	CHECK(encode(difference(named, unnamed)) == R"([["attribute",1,"aria-label",null],["focus",0]])");
}

TEST_CASE("html: a change that names no element is refused") {
	Page page = pageOf({element(2)});
	const auto refused = [&page](Patch patch) {
		CHECK_THROWS_AS(affresco::html::apply(page, std::vector<Patch>{std::move(patch)}), std::invalid_argument);
	};
	refused({.kind = Patch::Kind::Remove, .id = 9});
	refused({.kind = Patch::Kind::Add, .id = 2, .parent = 1, .element = element(2)});
	refused({.kind = Patch::Kind::Move, .id = 2, .parent = 1, .before = 9});
}

TEST_CASE("html: a text in a file is never markup") {
	const std::string hostile = "</textarea></style><script>alert(1)</script>\"'&\x01 onload=x";
	Element field = element(3);
	field.tag = Tag::TextArea;
	field.attributes.set(Attribute::Value, hostile);
	Element named = element(2, hostile);
	named.attributes.set(Attribute::Name, hostile);
	named.attributes.set(Attribute::Address, "https://example.org/\"><script>");
	const std::string written = document(pageOf({named, field}), {.title = hostile, .language = "en\" onload=\"x"});
	CHECK_FALSE(written.contains("<script"));
	CHECK_FALSE(written.contains("</textarea></style>"));
	CHECK_FALSE(written.contains("onload=\"x"));
	CHECK_FALSE(written.contains(" lang="));
	CHECK(written.contains("&lt;script&gt;alert(1)&lt;/script&gt;&quot;&#39;&amp;\xEF\xBF\xBD onload=x"));
	CHECK(written.contains("href=\"https://example.org/&quot;&gt;&lt;script&gt;\""));
}

TEST_CASE("html: styles can go in a sheet, each set of them once") {
	Element first = element(2, "a"), second = element(3, "b"), third = element(4, "c");
	first.styles.set(Style::Left, "1px");
	second.styles.set(Style::Left, "1px");
	third.styles.set(Style::Left, "2px");
	std::string sheet;
	const std::string written = markup(pageOf({first, second, third}), &sheet);
	CHECK(sheet == ".s0.s0.s0{left:1px;}\n.s1.s1.s1{left:2px;}\n");
	CHECK(written == "<div data-id=\"1\"><div data-id=\"2\" class=\"s0\">a</div><div data-id=\"3\" class=\"s0\">b</div>"
	                 "<div data-id=\"4\" class=\"s1\">c</div></div>");
	CHECK(markup(pageOf({third})).contains("style=\"left:2px;\""));
}

TEST_CASE("html: only addresses of the web are links") {
	for(const std::string_view good :
	    {"https://example.org", "http://example.org:8080/a?b=c#d", "https://xn--fsq.example/%20"})
		CHECK_MESSAGE(isWebAddress(good), good);
	for(const std::string_view bad :
	    {"", "javascript:alert(1)", "JAVASCRIPT:alert(1)", "data:text/html,x", "file:///etc/passwd", "https://",
	     "https:///x", "https://user:word@example.org", "https://example.org/a b", " https://example.org",
	     "https://example.org\n", "https://example.org\\@other.org", "//example.org", "mailto:a@b.c"})
		CHECK_MESSAGE(!isWebAddress(bad), bad);
	CHECK_FALSE(isWebAddress("https://example.org/" + std::string(3000, 'a')));
}
