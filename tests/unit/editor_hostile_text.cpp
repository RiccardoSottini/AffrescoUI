/// @file
/// @brief Unit tests for hostile texts in the text model and the editor: an 8 MB line, invalid UTF-8 cut where the
/// piece tree cuts its pieces and its 64 MiB buffers, and a find pattern that backtracks without end on every line.

#include "Headless.hpp"

#include <affresco/render/Font.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/TextModel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using affresco::TextEditor;
using affresco::TextModel;
using affresco::TextPosition;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr std::size_t chunkEdge = std::size_t{64} << 20; ///< Where the piece tree cuts a large text in buffers.

/// @brief The length of the UTF-8 sequence a lead byte starts.
/// @param lead The lead byte.
/// @return 1 to 4, or 0 if it can't start one.
std::size_t sequenceLength(unsigned char lead) {
	return lead < 0x80                   ? 1
	       : lead >= 0xC2 && lead < 0xE0 ? 2
	       : lead >= 0xE0 && lead < 0xF0 ? 3
	       : lead >= 0xF0 && lead < 0xF5 ? 4
	                                     : 0;
}

/// @brief Whether a decoded code point is one its sequence may encode: not overlong, not a surrogate, not past
/// U+10FFFF.
/// @param c The code point.
/// @param length The length of its sequence, 1 to 4.
bool validCodePoint(char32_t c, std::size_t length) {
	const char32_t least = length == 2 ? 0x80 : length == 3 ? 0x800 : length == 4 ? 0x10000 : 0;
	return c >= least && c <= 0x10FFFF && (c < 0xD800 || c >= 0xE000);
}

/// @brief Whether text is valid UTF-8: no stray continuation, short or overlong sequence, surrogate or code point past
/// U+10FFFF.
/// @param text The text.
bool validUtf8(std::string_view text) {
	for(std::size_t at = 0; at < text.size();) {
		const auto lead = static_cast<unsigned char>(text[at]);
		const std::size_t length = sequenceLength(lead);
		if(length == 0 || at + length > text.size()) return false;
		char32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
		for(std::size_t i = 1; i < length; ++i) {
			const auto next = static_cast<unsigned char>(text[at + i]);
			if((next & 0xC0u) != 0x80u) return false;
			c = (c << 6) | (next & 0x3Fu);
		}
		if(!validCodePoint(c, length)) return false;
		at += length;
	}
	return true;
}

/// @brief Checks that a model's lines and offsets agree with its text, on some lines.
/// @param model The model.
/// @param lines The lines to check.
void checkLines(const TextModel& model, std::initializer_list<std::size_t> lines) {
	for(const std::size_t line : lines) {
		CAPTURE(line);
		std::u32string text;
		model.line(line, text);
		CHECK(text.size() == model.lineLength(line));
		for(std::size_t column = 0; column <= text.size(); ++column)
			CHECK(model.positionOf(model.offsetOf({line, column})) == TextPosition{line, column});
	}
}

/// @brief A headless window holding one editor, 600 by 400, in Roboto.
struct EditorWindow {
	/// @brief Opens the window and sizes the editor.
	EditorWindow() {
		editor.setFont(affresco::Font::load(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf", 14.0f));
		editor.setSize(affresco::px(600.0f), affresco::px(400.0f));
	}

	ManualClock clock;                                                                ///< The window's clock.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(800, 600, clock); ///< The window.
	TextEditor& editor = window->root().add<TextEditor>();                            ///< The editor.
};

} // namespace

TEST_CASE("hostile text: an 8 MB line with no line feed is one line, edited, drawn and scrolled to its end") {
	constexpr std::size_t length = std::size_t{8} << 20;
	std::string text(length, 'a');
	for(std::size_t at = 7; at < length; at += 11) text[at] = ' ';
	const auto model = std::make_shared<TextModel>();
	model->assign(std::move(text));
	REQUIRE(model->lineCount() == 1);
	CHECK(model->lineLength(0) == length);
	CHECK(model->insert({0, length / 2}, "\xE2\x82\xAC") == TextPosition{0, length / 2 + 1});
	CHECK(model->lineLength(0) == length + 1);
	CHECK(model->offsetOf({0, length / 2 + 1}) == length / 2 + 3);
	CHECK(model->positionOf(length / 2 + 3) == TextPosition{0, length / 2 + 1});

	EditorWindow test;
	test.editor.setModel(model);
	const auto start = std::chrono::steady_clock::now();
	test.window->render();
	test.editor.setScroll({1.0e12f, 0.0f});
	test.window->render();
	MESSAGE("an 8 MB line drawn twice in ",
	        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), " ms");
	CHECK(test.editor.scroll().x > 0.0f);
	model->erase({0, 0}, {0, length / 2});
	test.window->render();
	CHECK(model->lineLength(0) == length - length / 2 + 1);
}

TEST_CASE("hostile text: invalid UTF-8 cut at piece edges is repaired insert by insert, and stays repaired") {
	// Halves of one sequence, inserted one after the other: each half is repaired on its own, never joined
	TextModel model;
	model.insert({0, 0}, "x\xE2\x82");
	model.insert({0, 2}, "\xAC"
	                     "y");
	model.insert({0, 1}, "\xF0\x9F");
	model.insert({0, 0}, "\x98\x80\n\xC3");
	const std::string text = model.text();
	CHECK(validUtf8(text));
	CHECK(static_cast<std::size_t>(std::ranges::count(text, '\n')) + 1 == model.lineCount());
	checkLines(model, {0, 1});
	// Valid sequences across piece edges: a piece cut inside a run of 3- and 4-byte code points keeps them whole
	TextModel valid;
	valid.insert({0, 0}, "\xE2\x82\xAC\xF0\x9F\x98\x80\xE2\x82\xAC");
	valid.insert({0, 1}, "|");
	valid.insert({0, 3}, "|");
	CHECK(valid.text() == "\xE2\x82\xAC|\xF0\x9F\x98\x80|\xE2\x82\xAC");
	valid.erase({0, 2}, {0, 3});
	CHECK(valid.text() == "\xE2\x82\xAC||\xE2\x82\xAC");
	checkLines(valid, {0});
}

TEST_CASE("hostile text: at the 64 MiB buffer edge, a code point cut in two buffers and invalid bytes stay one line") {
	// Short lines up to 3 bytes before the edge, then a line whose euro sign straddles it, then one whose invalid
	// sequence ends just before it and another whose stray lead byte starts just after it
	std::string text;
	text.reserve(chunkEdge + 64);
	while(text.size() < chunkEdge - 3 - 100) text += std::string(99, 'a') + "\n";
	text.append(chunkEdge - 3 - text.size(), 'b');
	REQUIRE(text.size() == chunkEdge - 3);
	text += "\nx\xE2\x82\xAC"
	        "y\n";
	REQUIRE(static_cast<unsigned char>(text[chunkEdge - 1]) == 0xE2);
	const std::size_t straddling = static_cast<std::size_t>(std::ranges::count(text, '\n')) - 1;
	text += "z\xC3\n\xE2"
	        "w";
	const std::size_t last = straddling + 2;

	TextModel viewed;
	viewed.assign(std::string_view(text));
	TextModel moved;
	moved.assign(std::move(text));
	for(const TextModel* model : {&viewed, &moved}) {
		REQUIRE(model->lineCount() == last + 1);
		std::u32string line;
		model->line(straddling, line);
		CHECK(line == U"x€y");
		CHECK(model->offsetOf({straddling, 2}) == chunkEdge + 2);
		CHECK(model->positionOf(chunkEdge + 2) == TextPosition{straddling, 2});
		CHECK(model->positionOf(chunkEdge - 1) == TextPosition{straddling, 1}); // the euro sign, before the edge
		// The invalid bytes repaired as they are in a short text
		TextModel small;
		small.assign(std::string_view("z\xC3\n\xE2"
		                              "w"));
		for(std::size_t i = 0; i < 2; ++i) {
			std::u32string expected;
			small.line(i, expected);
			model->line(straddling + 1 + i, line);
			CHECK(line == expected);
		}
		checkLines(*model, {straddling - 1, straddling, straddling + 1, last});
	}
	CHECK(viewed.equals(moved.text()));
	// An edit at the edge, in the euro sign's line
	moved.insert({straddling, 2}, "\xC3\xA9");
	moved.erase({straddling, 0}, {straddling, 1});
	std::u32string line;
	moved.line(straddling, line);
	CHECK(line == U"€éy");
	checkLines(moved, {straddling});
}

TEST_CASE("hostile text: a backtracking find pattern ends on every line, and its time on 100,000 lines is reported") {
	// Each line of 30 a's and a b makes (a+)+$ backtrack until the match limit, at each start: the time grows with the
	// lines, so a sample is timed and the time for 100,000 lines reported from it
	constexpr std::size_t sample = 20;
	std::string text;
	for(std::size_t line = 0; line < sample; ++line) text += std::string(30, 'a') + "b\n";
	EditorWindow test;
	test.editor.setText(std::move(text));
	REQUIRE_FALSE(test.editor.setFind("(a+)+$", {.regex = true}).has_value());
	auto start = std::chrono::steady_clock::now();
	CHECK(test.editor.matchCount() == 0);
	const double perLine =
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / sample;
	// A pattern that matches every line: the count stops at maxMatches, however many lines there are
	std::string lines;
	for(int line = 0; line < 100'000; ++line) lines += "a\n";
	test.editor.setText(std::move(lines));
	REQUIRE_FALSE(test.editor.setFind("(a*)*$", {.regex = true}).has_value());
	start = std::chrono::steady_clock::now();
	const std::size_t many = test.editor.matchCount();
	CHECK(many == TextEditor::maxMatches);
	const double manyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	MESSAGE("(a+)+$: ", perLine, " ms a line, so ", perLine * 100'000 / 1000.0, " s for 100,000 lines; (a*)*$ on ",
	        "100,000 lines of an a: ", many, " counted in ", manyMs, " ms");
}
