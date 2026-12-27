/// @file
/// PageField: an edit of the page's own field reaches the engine's as it would have been typed, and the page's then
/// holds what the engine made of it.

#include "Headless.hpp"
#include "platform/web/PageField.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/TextArea.hpp>
#include <affresco/render/TextEditor.hpp>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

using affresco::TextArea;
using affresco::TextEditor;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::platform::PageField;
using nlohmann::json;

namespace {

/// One field in a headless window, with the focus.
struct Typing {
	ManualClock clock;                                                               ///< The window's time.
	std::unique_ptr<affresco::Window> window{createHeadlessWindow(400, 300, clock)}; ///< The window.
	affresco::Screen screen;                                                         ///< The screen.
	PageField field{*window};                                                        ///< What the page follows.

	/// Shows a field.
	/// @param node Its node, whose id is "field".
	/// @param text What it holds.
	Typing(json node, std::string_view text) : screen(made(std::move(node), text)) {
		screen.build(*window);
		window->render();
		window->setFocus(screen.find("field"));
		REQUIRE(field.follow());
		static_cast<void>(field.view());
	}
	/// The document of one field.
	/// @param node Its node.
	/// @param text What it holds.
	/// @return The screen.
	static affresco::Screen made(json node, std::string_view text) {
		node["id"] = "field";
		node["bind"] = "state.text";
		return affresco::Screen::fromString(json{{"format", "affrescoui-screen"},
		                                         {"version", 2},
		                                         {"window", {{"title", "Typing"}}},
		                                         {"state", {{"text", text}}},
		                                         {"root", {{"id", "root"}, {"children", json::array({node})}}}}
		                                        .dump());
	}
	/// The page's field was edited, its caret at the end.
	/// @param text What it holds now.
	/// @return What the page's field holds after it.
	PageField::View now(std::string_view text) { return now(text, text.size()); }
	/// The page's field was edited.
	/// @param text What it holds now, ASCII.
	/// @param caret Where its caret is.
	/// @return What the page's field holds after it.
	PageField::View now(std::string_view text, std::size_t caret) {
		field.edited(text, caret);
		return field.view();
	}
	/// The engine's text.
	/// @return It.
	[[nodiscard]] std::string text() {
		if(const auto* area = dynamic_cast<const TextArea*>(screen.find("field"))) return std::string(area->text());
		return dynamic_cast<const TextEditor&>(*screen.find("field")).text();
	}
};

/// A line of text's node.
/// @return It.
json line() { return {{"type", "textarea"}, {"width", 200}, {"height", 24}}; }

/// An editor's node.
/// @return It.
json editor() { return {{"type", "editor"}, {"width", 300}, {"height", 200}}; }

} // namespace

TEST_CASE("page field: what is typed, corrected and deleted is what the line of text holds") {
	Typing typing(line(), "Helo");
	CHECK(typing.now("Helo w").text == "Helo w");
	CHECK(typing.text() == "Helo w");
	CHECK(typing.now("Hello w", 5).text == "Hello w"); // a correction in the middle
	CHECK(typing.text() == "Hello w");
	CHECK(typing.now("Hello").text == "Hello");
	CHECK(typing.text() == "Hello");
	const PageField::View view = typing.now("");
	CHECK(view.text.empty());
	CHECK(view.to == 0);
	CHECK(typing.text().empty());
}

TEST_CASE("page field: the caret and the selection count UTF-16 units") {
	Typing typing(line(), "a\xF0\x9F\x8E\xA8"); // a palette, two units
	const PageField::View view = typing.field.view();
	CHECK(view.from == 3);
	CHECK(view.to == 3);
	typing.field.selected(0, 3);
	CHECK(typing.field.view().from == 0);
	CHECK(typing.now("b").text == "b"); // typed over what was selected
	CHECK(typing.text() == "b");
}

TEST_CASE("page field: the line's own rules decide what stays") {
	json node = line();
	node["maxLength"] = 4;
	node["accept"] = "digits";
	Typing typing(node, "12");
	CHECK(typing.now("12a").text == "12");
	CHECK(typing.now("123456").text == "1234");
	CHECK(typing.text() == "1234");
}

TEST_CASE("page field: a secret is dots on the page, and what is typed among them is kept") {
	json node = line();
	node["secret"] = true;
	Typing typing(node, "abc");
	const std::string three = "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";
	CHECK(typing.field.view().text == three);
	typing.field.edited(three + "d", 4);
	CHECK(typing.text() == "abcd");
	CHECK(typing.field.view().text == three + "\xE2\x80\xA2");
	typing.field.edited("filled in", 9); // a password manager
	CHECK(typing.text() == "filled in");
	CHECK(typing.field.view().text.find('f') == std::string::npos);
}

TEST_CASE("page field: a long text and one of several lines arrive as one paste") {
	Typing typing(editor(), "one\ntwo\n");
	const std::string lines = "one\nand\nmore\ntwo\n";
	CHECK(typing.now(lines, 12).text == lines);
	CHECK(typing.text() == lines);
	Typing area(line(), "");
	const std::string much(5'000, 'x');
	CHECK(area.now(much).text == much);
}

TEST_CASE("page field: an editor is edited where the page's caret is, and selects what the page does") {
	Typing typing(editor(), "one two three");
	typing.field.selected(4, 7);
	const auto& text = dynamic_cast<const TextEditor&>(*typing.screen.find("field"));
	CHECK(text.anchor() == affresco::TextPosition{.line = 0, .column = 4});
	CHECK(text.caret() == affresco::TextPosition{.line = 0, .column = 7});
	const PageField::View view = typing.now("one 2 three", 5);
	CHECK(typing.text() == "one 2 three");
	CHECK(view.from == 5);
	CHECK(view.to == 5);
	typing.field.undo(false);
	CHECK(typing.text() != "one 2 three");
}

TEST_CASE("page field: of a long editor only the lines around the caret are held") {
	std::string text;
	for(int i = 0; i < 500; ++i) text += "line " + std::to_string(i) + "\n";
	Typing typing(editor(), text);
	const PageField::View view = typing.field.view();
	CHECK(view.text.size() < 1'000);
	CHECK(view.text.starts_with("line 0\n"));
	CHECK(typing.now("x" + view.text, 1).text.starts_with("xline 0\n"));
	CHECK(typing.text() == "x" + text);
}
