/// @file
/// The accessibility tree as a page's elements hold it: ARIA's roles and nesting, and the changes the page is told.

#include "Headless.hpp"
#include "platform/web/PageTree.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/AccessibilityReader.hpp>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

using affresco::AccessibilityReader;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::platform::pageChanges;
using affresco::platform::shapeForPage;
using nlohmann::json;

namespace {

/// A document in a headless window, and what a page is told of it.
struct Page {
	ManualClock clock;                                                               ///< The window's time.
	std::unique_ptr<affresco::Window> window{createHeadlessWindow(400, 300, clock)}; ///< The window.
	affresco::Screen screen;                                                         ///< The screen.
	AccessibilityReader reader{*window, shapeForPage};                               ///< The reader.
	json told;                                                                       ///< What it was told last.

	/// Shows a document.
	/// @param root Its root node.
	/// @param state Its state.
	/// @param actions Its actions.
	explicit Page(const json& root, const json& state = json::object(), const json& actions = json::object())
	    : screen(affresco::Screen::fromString(json{
	          {"format", "affrescoui-screen"},
	          {"version", 2},

	          {"state", state},
	          {"actions", actions},
	          {"root", root}}.dump())) {
		screen.build(*window);
		tell();
	}
	/// Tells the page what changed, after a frame.
	/// @return The changes.
	const json& tell() {
		window->render();
		told = json::parse(pageChanges(reader, reader.read()));
		return told;
	}
	/// What the page was told last of a panel.
	/// @param id Its id in the document.
	/// @return It; null for nothing.
	json of(std::string_view id) {
		const affresco::Panel* panel = screen.find(id);
		REQUIRE(panel != nullptr);
		for(const json& change : told["changed"])
			if(change["i"] == affresco::accessibleId(*panel)) return change;
		return nullptr;
	}
};

} // namespace

TEST_CASE("page: a button says its own text, and the controls ARIA would hide in it go beside it") {
	const json closing = {{"id", "close"}, {"role", "button"}, {"label", "Close"}, {"width", 10}, {"height", 10}};
	Page page({{"id", "root"},
	           {"children",
	            json::array({{{"id", "card"},
	                          {"role", "button"},
	                          {"width", 100},
	                          {"height", 40},
	                          {"children", json::array({{{"type", "label"}, {"text", "Open it"}}, closing})}}})}});
	const json card = page.of("card"), close = page.of("close");
	CHECK(card["a"]["role"] == "button");
	CHECK(card["t"] == "Open it");
	CHECK_FALSE(card["a"].contains("aria-label")); // its text says it
	CHECK(card["c"].empty());
	CHECK(close["a"]["aria-label"] == "Close");
}

TEST_CASE("page: a text of its own is said along with the count in it, by a link and by a button") {
	const json count = {{"type", "label"}, {"text", "3"}, {"width", 10}, {"height", 10}};
	Page page({{"id", "root"},
	           {"children", json::array({{{"id", "inbox"},
	                                      {"type", "label"},
	                                      {"role", "link"},
	                                      {"text", "Inbox"},
	                                      {"children", json::array({count})}},
	                                     {{"id", "all"},
	                                      {"type", "label"},
	                                      {"role", "button"},
	                                      {"text", "All"},
	                                      {"children", json::array({count})}}})}});
	const json link = page.of("inbox"), button = page.of("all");
	CHECK(link["t"] == "Inbox");
	CHECK(link["c"].size() == 1); // the count, read after it
	CHECK(button["t"] == "All");
	CHECK(button["c"].empty()); // ARIA hides what is in a button: the count goes beside it
	std::size_t counts = 0;
	for(const json& change : page.told["changed"]) counts += change.value("t", "") == "3" ? 1U : 0U;
	CHECK(counts == 2);
}

TEST_CASE("page: an item outside a list, and a list without items, get roles that are right by themselves") {
	Page page(
	    {{"id", "root"},
		 {"children",
		  json::array({{{"id", "stray"}, {"role", "option"}, {"label", "Stray"}, {"width", 9}, {"height", 9}},
		               {{"id", "empty"}, {"role", "list"}, {"label", "Nothing"}, {"width", 9}, {"height", 9}}})}});
	CHECK(page.of("stray")["a"]["role"] == "button");
	CHECK(page.of("empty")["a"]["role"] == "group");
}

TEST_CASE("page: the window's element is the main one, and every place is within the element it is in") {
	Page page({{"id", "root"},
	           {"children", json::array({{{"id", "box"},
	                                      {"role", "group"},
	                                      {"label", "Box"},
	                                      {"x", 20},
	                                      {"y", 30},
	                                      {"width", 100},
	                                      {"height", 50},
	                                      {"children", json::array({{{"id", "in"},
	                                                                 {"role", "button"},
	                                                                 {"label", "In"},
	                                                                 {"x", 5},
	                                                                 {"y", 6},
	                                                                 {"width", 20},
	                                                                 {"height", 10}}})}}})}});
	const json window = page.told["changed"][0];
	CHECK(window["i"] == AccessibilityReader::windowId);
	CHECK(window["a"]["role"] == "main");
	CHECK(window["a"]["aria-label"] == page.window->title());
	CHECK(page.of("box")["b"] == json::array({20, 30, 100, 50}));
	CHECK(page.of("in")["b"] == json::array({5, 6, 20, 10}));
}

TEST_CASE("page: fields say what they take, and a secret's text is never told") {
	Page page(
	    {{"id", "root"},
		 {"children",
		  json::array(
	          {{{"id", "name"},
			    {"type", "textarea"},
			    {"bind", "state.name"},
			    {"label", "Name"},
			    {"placeholder", "Yours"}},
			   {{"id", "word"}, {"type", "textarea"}, {"bind", "state.word"}, {"label", "Password"}, {"secret", true}},
			   {{"id", "loud"},
			    {"type", "slider"},
			    {"bind", "state.loud"},
			    {"label", "Volume"},
			    {"min", 0},
			    {"max", 10},
			    {"step", 1},
			    {"width", 90},
			    {"height", 20}}})}},
	    {{"name", "Ada"}, {"word", "hunter2"}, {"loud", 4}});
	const json name = page.of("name"), word = page.of("word"), loud = page.of("loud");
	CHECK(name["f"]["k"] == static_cast<int>(affresco::TextEntry::Line));
	CHECK(name["f"]["v"] == "Ada");
	CHECK(name["f"]["p"] == "Yours");
	CHECK_FALSE(name["a"].contains("role")); // a text field already is one
	CHECK(word["f"]["k"] == static_cast<int>(affresco::TextEntry::Password));
	CHECK(word["f"]["o"] == "current-password");
	CHECK(page.told.dump().find("hunter2") == std::string::npos);
	CHECK(loud["f"]["k"] == -1);
	CHECK(loud["f"]["v"] == "4");
	CHECK(loud["f"]["m"] == json::array({"0", "10", "1"}));
}

TEST_CASE("page: only what changed is told") {
	Page page({{"id", "root"},
	           {"children", json::array({{{"id", "a"}, {"type", "label"}, {"text", "{{state.a}}"}},
	                                     {{"id", "b"}, {"type", "label"}, {"text", "Still"}}})}},
	          {{"a", "One"}}, {{"next", json::array({{{"set", "state.a"}, {"to", "Two"}}})}});
	CHECK(page.of("a")["t"] == "One");
	CHECK(page.tell()["changed"].empty());
	page.screen.runAction("next", page.window->root());
	page.tell();
	CHECK(page.of("a")["t"] == "Two");
	CHECK(page.of("b").is_null());
}
