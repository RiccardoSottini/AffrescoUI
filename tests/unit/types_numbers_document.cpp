/// @file
/// @brief Numbers a document gives a node type, out of every range a size or a count holds: each is clamped or
/// refused, never converted out of range (undefined behaviour, which the sanitizer job reports).

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <string>

using affresco::TextEditor;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

TEST_CASE("types numbers: an editor's find request beyond what a count holds runs once, as the largest") {
	ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	auto screen = affresco::Screen::fromString(R"json({
		"format": "affrescoui-screen", "version": 2,
		"root": { "id": "root", "children": [
			{ "type": "editor", "id": "code", "width": 400, "height": 300, "text": "a b a",
			  "find": { "text": "a", "step": "replaceAll", "replace": "x", "request": 0 } }
		] }
	})json");
	screen.build(*window);
	auto* editor = dynamic_cast<TextEditor*>(screen.find("code"));
	REQUIRE(editor);
	CHECK(editor->text() == "a b a"); // none asked for yet

	std::string error;
	REQUIRE(screen.applyRevision(
	    R"({"set": {"#code/find": {"text": "a", "step": "replaceAll", "replace": "x", "request": 1e30}}})", &error));
	CHECK(editor->text() == "x b x");
	// Beyond a count too, so the same request as the last: not run again
	REQUIRE(screen.applyRevision(
	    R"({"set": {"#code/find": {"text": "x", "step": "replaceAll", "replace": "y", "request": 1e38}}})", &error));
	CHECK(editor->text() == "x b x");
	REQUIRE(screen.applyRevision(
	    R"({"set": {"#code/find": {"text": "x", "step": "replaceAll", "replace": "y", "request": 2}}})", &error));
	CHECK(editor->text() == "y b y");
}
