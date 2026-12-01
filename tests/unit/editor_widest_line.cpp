/// @file
/// @brief Unit tests for the editor's widest line, kept through edits instead of measured again: after every kind of
/// edit, the horizontal scroll range is the one a fresh measure of every line gives, in a headless window.

#include "Headless.hpp"

#include <affresco/render/Font.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/TextModel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <random>
#include <string>

using affresco::TextEditor;
using affresco::TextModel;
using affresco::TextPosition;
using affresco::Window;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A headless window with two editors of one font: one edited through its model, the other given the whole
/// text each time, its widest line measured afresh.
struct WidestWindow {
	/// @brief Opens the window, sizes the editors and gives the edited one its text.
	/// @param text The text.
	explicit WidestWindow(const std::string& text) {
		for(TextEditor* editor : {&edited, &fresh}) {
			editor->setFont(font);
			editor->setSize(affresco::px(400.0f), affresco::px(300.0f));
		}
		edited.setModel(model);
		model->assign(text);
		window->render();
	}

	/// @brief The furthest an editor scrolls to the right: the widest line less the text's width.
	/// @param editor The editor.
	static float furthest(TextEditor& editor) {
		editor.setScroll({1.0e7f, 0.0f});
		return editor.scroll().x;
	}

	/// @brief The furthest the fresh editor scrolls with the edited one's text, every line measured again.
	float measuredAgain() {
		fresh.setText(model->text());
		fresh.setFont(font); // forgets what it measured
		return furthest(fresh);
	}

	ManualClock clock;                                                      ///< The window's clock.
	std::unique_ptr<Window> window = createHeadlessWindow(900, 400, clock); ///< The window.
	std::shared_ptr<const affresco::Font> font =
	    affresco::Font::load(std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf", 14.0f); ///< The font.
	std::shared_ptr<TextModel> model = std::make_shared<TextModel>(); ///< The edited editor's model.
	TextEditor& edited = window->root().add<TextEditor>();            ///< The editor edited through its model.
	TextEditor& fresh = window->root().add<TextEditor>();             ///< The editor that measures every line.
};

/// @brief A line of seeded random length and letters.
/// @param random The generator.
std::string randomLine(std::mt19937& random) {
	std::string line(random() % 160, 'x');
	for(char& c : line) c = static_cast<char>(random() % 3 == 0 ? ' ' : 'a' + random() % 26);
	return line;
}

/// @brief The line of a model that measures widest in a font.
/// @param model The model.
/// @param font The font.
std::size_t widestOf(const TextModel& model, const affresco::Font& font) {
	std::size_t widest = 0;
	float width = -1.0f;
	std::u32string text;
	for(std::size_t line = 0; line < model.lineCount(); ++line) {
		model.line(line, text);
		if(const float measured = font.measure(text); measured > width) {
			width = measured;
			widest = line;
		}
	}
	return widest;
}

/// @brief Makes one seeded random edit: an insert, an erase, a paste of several lines, or the widest line cut short.
/// @param model The model.
/// @param font The font.
/// @param random The generator.
void randomEdit(TextModel& model, const affresco::Font& font, std::mt19937& random) {
	const auto at = [&] {
		const std::size_t line = random() % model.lineCount();
		return TextPosition{line, random() % (model.lineLength(line) + 1)};
	};
	switch(random() % 5) {
	case 0:
		model.insert(at(), std::string(1 + random() % 4, static_cast<char>('a' + random() % 26)));
		break;
	case 1: {
		const TextPosition from = at();
		const TextPosition to = std::max(from, at());
		model.erase(from, std::min(to, TextPosition{from.line + 2, to.column}));
		break;
	}
	case 2: {
		std::mt19937 lines(random());
		model.insert(at(), randomLine(lines) + "\n" + randomLine(lines) + "\n" + randomLine(lines));
		break;
	}
	case 3:
		model.insert(at(), "\n");
		break;
	default: { // the widest line cut short, so another may be the widest now
		const std::size_t widest = widestOf(model, font);
		model.erase({widest, model.lineLength(widest) / 3}, {widest, model.lineLength(widest)});
	}
	}
}

} // namespace

TEST_CASE("editor widest line: kept through every kind of edit, it is the widest a fresh measure finds") {
	std::mt19937 random(7); // NOLINT(bugprone-random-generator-seed): the same edits on every run
	std::string text;
	for(int line = 0; line < 300; ++line) text += (line ? "\n" : "") + randomLine(random);
	WidestWindow test(text);
	REQUIRE(WidestWindow::furthest(test.edited) > 0.0f);
	for(int edit = 0; edit < 400; ++edit) {
		CAPTURE(edit);
		randomEdit(*test.model, *test.font, random);
		REQUIRE(WidestWindow::furthest(test.edited) == test.measuredAgain());
		if(edit % 50 == 0) test.window->render(); // a frame between edits too
	}
}

TEST_CASE("editor widest line: several edits between two measures, and a text crossing the exact-width size") {
	std::mt19937 random(11); // NOLINT(bugprone-random-generator-seed): the same edits on every run
	std::string text;
	for(int line = 0; line < 200; ++line) text += (line ? "\n" : "") + randomLine(random);
	WidestWindow test(text);
	REQUIRE(WidestWindow::furthest(test.edited) > 0.0f);
	for(int round = 0; round < 40; ++round) {
		for(int edit = 0; edit < 5; ++edit) randomEdit(*test.model, *test.font, random);
		REQUIRE(WidestWindow::furthest(test.edited) == test.measuredAgain());
	}
	// Past 4,096 lines the widest is estimated, and back under it measured again
	test.model->insert({0, 0}, std::string(5000, '\n'));
	CHECK(WidestWindow::furthest(test.edited) == test.measuredAgain());
	test.model->erase({0, 0}, {5000, 0});
	CHECK(WidestWindow::furthest(test.edited) == test.measuredAgain());
	randomEdit(*test.model, *test.font, random);
	CHECK(WidestWindow::furthest(test.edited) == test.measuredAgain());
}
