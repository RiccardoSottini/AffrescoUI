/// @file
/// @brief An editor's accessible value is read from the start of its text alone: the same value as cutting a copy of
/// the whole text, at and around the cap, with characters of 2, 3 and 4 bytes straddling it, line feeds and invalid
/// UTF-8; and its time doesn't grow with the text.

#include "Headless.hpp"

#include <affresco/render/Accessibility.hpp>
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using affresco::maxAccessibleText;
using affresco::TextEditor;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief What the value was before: the whole text, cut to the cap at the start of a code point.
/// @param text The whole text.
/// @return Its beginning.
std::string cut(std::string text) {
	if(text.size() <= maxAccessibleText) return text;
	std::size_t end = maxAccessibleText;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end;
	text.resize(end);
	return text;
}

/// @brief A window holding one editor.
struct Editing {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< 300 by 200.
	TextEditor* editor = nullptr;             ///< The editor.

	/// @brief Opens it.
	Editing() : window(createHeadlessWindow(300, 200, clock)), editor(&window->root().add<TextEditor>()) {
		editor->setSize(affresco::px(300), affresco::px(200));
		window->render(); // laid out: only shown panels are in the tree
	}

	/// @brief The editor's accessible value.
	/// @return It.
	[[nodiscard]] std::string value() const {
		const affresco::AccessibleNode tree = affresco::accessibilityTree(window->root());
		REQUIRE(tree.children.size() == 1);
		return tree.children.front().value;
	}
};

} // namespace

TEST_CASE("accessibility: an editor's value is the start of its text, cut where cutting the whole text cuts") {
	const Editing editing;
	const std::vector<std::string> characters{"a",    "\xC3\xA9",     "\xE6\xBC\xA2", "\xF0\x9F\x99\x82", "\n", "\xFF",
	                                          "\x80", "\xF0\x9F\x99", "\xC3"}; // the last four are invalid
	std::size_t checked = 0;
	for(const std::string& character : characters) {
		for(const std::size_t size : {std::size_t{0}, maxAccessibleText - 1, maxAccessibleText, maxAccessibleText + 1,
		                              maxAccessibleText + 7, 3 * maxAccessibleText}) {
			for(std::size_t lead = 0; lead <= 4 && lead <= size; ++lead) { // shifts the characters across the cap
				std::string text(size >= maxAccessibleText ? maxAccessibleText - lead : size - lead, 'x');
				while(text.size() < size) text += character;
				editing.editor->setText(text);
				CAPTURE(character);
				CAPTURE(size);
				CAPTURE(lead);
				const std::string value = editing.value();
				CHECK(value == cut(editing.editor->text()));
				CHECK(value.size() <= maxAccessibleText);
				++checked;
			}
		}
	}
	CHECK(checked > 200);
}

TEST_CASE("accessibility: reading an editor's value takes as long for 50 MB of text as for 50 KB") {
	const Editing editing;
	const auto fastest = [&](std::size_t bytes) {
		std::string text;
		text.reserve(bytes);
		while(text.size() < bytes) text += "Lorem ipsum dolor sit amet, \xE6\xBC\xA2\xF0\x9F\x99\x82 consectetur\n";
		editing.editor->setText(text);
		double best = 1e9;
		for(int run = 0; run < 30; ++run) { // the fastest run: the machine may be busy
			const auto start = std::chrono::steady_clock::now();
			const std::string value = editing.value();
			best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
			CHECK(value.size() <= maxAccessibleText);
		}
		return best;
	};
	const double small = fastest(std::size_t{50} * 1024), large = fastest(std::size_t{50} << 20U);
	MESSAGE("accessible value of 50 KB: " << small * 1e6 << " us; of 50 MB: " << large * 1e6 << " us");
	CHECK(large <= 3.0 * small);
}
