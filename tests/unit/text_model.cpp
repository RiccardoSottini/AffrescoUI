/// @file
/// @brief Unit tests for render's TextModel: edits, the line index, positions and offsets, undo as operations, change
/// events, invalid UTF-8, the cost of a 50 MB text (open, edit, memory), and texts handed over by move against copied
/// ones.

#include "Helpers.hpp"
#include <affresco/render/TextEditor.hpp>
#include <affresco/render/TextModel.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::TextChange;
using affresco::TextLines;
using affresco::TextModel;
using affresco::TextPosition;

namespace {

/// @brief A model's lines, decoded and encoded again, so a test compares strings.
/// @param model The model.
std::vector<std::string> linesOf(const TextModel& model) {
	std::vector<std::string> out;
	const std::string all = model.text();
	std::size_t start = 0;
	for(std::size_t feed = all.find('\n'); feed != std::string::npos; feed = all.find('\n', start)) {
		out.push_back(all.substr(start, feed - start));
		start = feed + 1;
	}
	out.push_back(all.substr(start));
	return out;
}

/// @brief The line a large source file is made of, in the tests of size.
constexpr std::string_view kSourceLine =
    "    const value = compute(first, second) + offset; // a line of a large source file\n";

/// @brief A large source file of whole lines.
/// @param bytes Its size at most.
/// @return Its text.
std::string sourceOf(std::size_t bytes) {
	std::string text;
	text.reserve(bytes);
	while(text.size() + kSourceLine.size() <= bytes) text += kSourceLine;
	return text;
}

/// @brief The fastest of a few runs of some work, in seconds.
/// @param runs How many.
/// @param work It.
/// @return The seconds.
double fastestOf(int runs, const std::function<void()>& work) {
	double fastest = std::numeric_limits<double>::infinity();
	for(int run = 0; run < runs; ++run) fastest = std::min(fastest, affresco::test::secondsOf(work));
	return fastest;
}

/// @brief Seconds a model takes for each edit of a character, inserted or erased, at lines spread through it.
/// @param model The model, of more than one line.
/// @param edits How many.
/// @return The seconds of one.
double secondsPerEdit(TextModel& model, int edits) {
	unsigned seed = 1;
	const double seconds = affresco::test::secondsOf([&] {
		for(int i = 0; i < edits; ++i) {
			seed = seed * 1103515245U + 12345U;
			const TextPosition at{(seed >> 4U) % (model.lineCount() - 1), 12};
			model.beginStep(false, at, at);
			if(i % 2 == 0) model.insert(at, "x");
			else model.erase(at, {at.line, at.column + 1});
			model.endStep();
		}
	});
	return seconds / edits;
}

} // namespace

TEST_CASE("text model: inserts and erases keep the text and its lines") {
	TextModel model;
	CHECK(model.lineCount() == 1);
	CHECK(model.size() == 0);
	model.assign("first\nsecond\nthird");
	CHECK(model.lineCount() == 3);
	CHECK(model.lineLength(1) == 6);

	CHECK(model.insert({1, 3}, "--\n--") == TextPosition{2, 2});
	CHECK(model.text() == "first\nsec--\n--ond\nthird");
	CHECK(model.lineCount() == 4);
	model.erase({0, 2}, {2, 2});
	CHECK(model.text() == "fiond\nthird");
	CHECK(linesOf(model) == std::vector<std::string>{"fiond", "third"});
	CHECK(model.textIn({0, 3}, {1, 2}) == "nd\nth");
	CHECK(model.equals("fiond\nthird"));
	CHECK_FALSE(model.equals("fiond\nthirds"));
}

TEST_CASE("text model: positions and offsets count code points, not bytes") {
	TextModel model;
	model.assign("caf\xC3\xA9\n\xE2\x82\xAC" "5");
	CHECK(model.lineLength(0) == 4);
	CHECK(model.offsetOf({0, 4}) == 5);
	CHECK(model.offsetOf({1, 1}) == 9);
	CHECK(model.offsetOf({1, 99}) == 10); // past the end of its line: the end
	CHECK(model.positionOf(9) == TextPosition{1, 1});
	std::u32string line;
	model.line(1, line);
	CHECK(line == U"€5");
	CHECK(model.longestLine() == 5);
}

TEST_CASE("text model: invalid UTF-8 becomes U+FFFD as it comes in") {
	TextModel model;
	model.assign("a\xFF" "b\xC3");
	CHECK(model.text() == "a\xEF\xBF\xBD" "b\xEF\xBF\xBD");
	model.insert({0, 1}, "\x80");
	CHECK(model.lineLength(0) == 5);
}

TEST_CASE("text model: many small edits in a large text agree with a string") {
	TextModel model;
	std::string expected;
	for(int line = 0; line < 2000; ++line) expected += "line " + std::to_string(line) + "\n";
	model.assign(expected);
	unsigned seed = 7;
	for(int i = 0; i < 3000; ++i) {
		seed = seed * 1103515245u + 12345u;
		const std::size_t offset = (seed >> 8) % (expected.size() + 1);
		if(i % 3 == 2 && offset < expected.size()) {
			const std::size_t length = std::min<std::size_t>(seed % 7 + 1, expected.size() - offset);
			model.erase(model.positionOf(offset), model.positionOf(offset + length));
			expected.erase(offset, length);
		} else {
			const std::string text = i % 5 == 0 ? "x\ny" : "ab";
			model.insert(model.positionOf(offset), text);
			expected.insert(offset, text);
		}
	}
	CHECK(model.text() == expected);
	CHECK(model.lineCount() == static_cast<std::size_t>(std::ranges::count(expected, '\n')) + 1);
	const std::vector<std::string> lines = linesOf(model);
	std::u32string decoded;
	for(std::size_t line = 0; line < lines.size(); line += 97) {
		model.line(line, decoded);
		CHECK(decoded.size() == lines[line].size()); // ASCII
		CHECK(model.offsetOf({line, 0}) + lines[line].size() == model.offsetOf({line, SIZE_MAX}));
	}
}

TEST_CASE("text model: undo and redo replay operations, restoring the caret") {
	TextModel model;
	model.assign("hello");
	model.beginStep(false, {0, 5}, {0, 5});
	model.insert({0, 5}, " world");
	model.endStep();
	model.beginStep(true, {0, 11}, {0, 11}); // typing on: the same step
	model.insert({0, 11}, "!");
	model.endStep();
	model.beginStep(false, {0, 0}, {0, 5});
	model.erase({0, 0}, {0, 6});
	model.endStep();
	CHECK(model.text() == "world!");
	CHECK(model.undoSteps() == 2);

	TextPosition caret{0, 0}, anchor{0, 0};
	CHECK(model.undo(false, caret, anchor));
	CHECK(model.text() == "hello world!");
	CHECK(caret == TextPosition{0, 0});
	CHECK(anchor == TextPosition{0, 5});
	CHECK(model.undo(false, caret, anchor));
	CHECK(model.text() == "hello");
	CHECK(caret == TextPosition{0, 5});
	CHECK_FALSE(model.undo(false, caret, anchor));
	CHECK(model.undo(true, caret, anchor));
	CHECK(model.text() == "hello world!");
	CHECK(model.undo(true, caret, anchor));
	CHECK(model.text() == "world!");
	CHECK_FALSE(model.undo(true, caret, anchor));

	model.insert({0, 0}, "x"); // an edit outside a step: the history no longer matches
	CHECK(model.undoSteps() == 0);
}

TEST_CASE("text model: a step of several edits redoes them in the order they were made") {
	TextModel model;
	model.beginStep(false, {0, 0}, {0, 0});
	model.insert({0, 0}, "a");
	model.insert({0, 0}, "b"); // not typing on: a second operation in the step
	model.endStep();
	CHECK(model.text() == "ba");

	TextPosition caret{0, 0}, anchor{0, 0};
	CHECK(model.undo(false, caret, anchor));
	CHECK(model.text().empty());
	CHECK(model.undo(true, caret, anchor));
	CHECK(model.text() == "ba");
	CHECK(model.undo(false, caret, anchor));
	CHECK(model.text().empty());
}

TEST_CASE("text model: change events give the range replaced") {
	TextModel model;
	model.assign("one\ntwo\nthree");
	std::vector<TextChange> changes;
	model.onChanged.connect([&changes](const TextChange& change) { changes.push_back(change); });
	model.erase({0, 1}, {2, 2});
	model.insert({0, 1}, "a\nb");
	REQUIRE(changes.size() == 2);
	CHECK(changes[0].from == TextPosition{0, 1});
	CHECK(changes[0].oldEnd == TextPosition{2, 2});
	CHECK(changes[0].newEnd == TextPosition{0, 1});
	CHECK(changes[0].removed == 9);
	CHECK(changes[1].newEnd == TextPosition{1, 1});
	CHECK(changes[1].inserted == 3);
}

TEST_CASE("text model: decoded lines are reused until the text changes") {
	TextModel model;
	model.assign("a\nb");
	const TextLines lines(model);
	CHECK(lines.size() == 2);
	CHECK(lines[1] == U"b");
	CHECK(&lines[1] == &lines[1]);
	model.insert({1, 1}, "c");
	CHECK(lines.back() == U"bc");
}

// The narrow test run in speed mode: a 50 MB text opens in a second, an edit costs 50 microseconds, memory 1.5 times.
// The times are ratios, so a loaded or instrumented machine proves the same: opening costs no more than a plain copy
// and count of the same bytes, and an edit costs about as much in 50 MB as in 5 MB. The timeout only guards a hang.
TEST_CASE(
    "text model: 50 MB opens like a scan of its bytes, an edit costs the same at any size, memory stays under 1.5 "
    "times the text" *
    doctest::timeout(affresco::test::timeLimit(60))) {
	const std::string text = sourceOf(std::size_t{50} << 20U);
	TextModel model;
	const double openSeconds = fastestOf(2, [&] { model.assign(text); });
	CHECK(model.lineCount() == text.size() / kSourceLine.size() + 1);
	// The scan copies the bytes one by one and notes where each line starts, as the model does: code built as the
	// model's is, so a Debug or sanitizer build slows both alike
	std::vector<std::size_t> starts;
	const double scanSeconds = fastestOf(3, [&] {
		std::string copy;
		copy.reserve(text.size());
		starts = {0};
		for(const char byte : text) {
			copy.push_back(byte);
			if(byte == '\n') starts.push_back(copy.size());
		}
	});
	CHECK(starts.size() == model.lineCount());
	// About a tenth of it in a release build on a Mac, and up to 1.3 times on CI's Linux runners: a model that
	// copied each line, or decoded the text as it opened, would take several times as long
	CHECK(openSeconds <= 2.0 * scanSeconds);

	constexpr int edits = 20000;
	TextModel small;
	small.assign(sourceOf(std::size_t{5} << 20U));
	double editSeconds = std::numeric_limits<double>::infinity();
	double smallEditSeconds = std::numeric_limits<double>::infinity();
	for(int run = 0; run < 3; ++run) { // the fastest of each: the same edits, at the same lines
		editSeconds = std::min(editSeconds, secondsPerEdit(model, edits));
		smallEditSeconds = std::min(smallEditSeconds, secondsPerEdit(small, edits));
	}
	CHECK(editSeconds <= 3.0 * smallEditSeconds);
	MESSAGE("open " << openSeconds << " s (a scan " << scanSeconds << " s), edit " << editSeconds * 1e6
	                << " us (in 5 MB " << smallEditSeconds * 1e6 << " us), memory "
	                << static_cast<double>(model.memory()) / static_cast<double>(text.size()) << "x");
	CHECK(static_cast<double>(model.memory()) <= 1.5 * static_cast<double>(text.size()));
}

namespace {

/// @brief A text of lines of seeded random length: ASCII, two-byte and three-byte characters, and optionally tabs and
/// "\r\n" line ends.
/// @param size Its bytes, about (a character is not cut).
/// @param seed The generator's seed.
/// @param controls Whether it has tabs and "\r".
std::string sampleText(std::size_t size, std::uint32_t seed, bool controls) {
	std::mt19937 random(seed);
	std::string text;
	text.reserve(size + 4);
	while(text.size() < size) {
		const auto pick = static_cast<std::uint32_t>(random() % 40U);
		if(pick == 0) text += controls ? "\r\n" : "\n";
		else if(pick == 1) text += controls ? "\t" : "\n";
		else if(pick == 2) text += "\xC3\xA9";
		else if(pick == 3) text += "\xE2\x82\xAC";
		else text.push_back(static_cast<char>('a' + pick % 26));
	}
	text.resize(std::min(text.size(), size));
	return text;
}

/// @brief The same string with a larger reserve, so its capacity is far over its size.
/// @param text The text.
std::string withReserve(const std::string& text) {
	std::string reserved;
	reserved.reserve(text.size() * 4 + 65536);
	reserved = text;
	return reserved;
}

/// @brief Checks that two models hold the same text, lines, positions and offsets, and that their memory differs by
/// no more than the spare room an adopted string may keep.
/// @param byView The model given its text through a view.
/// @param byMove The model given its text by moving a string.
/// @param seed The seed of the positions checked.
void checkSame(const TextModel& byView, const TextModel& byMove, std::uint32_t seed) {
	REQUIRE(byMove.text() == byView.text());
	REQUIRE(byMove.lineCount() == byView.lineCount());
	CHECK(byMove.longestLine() == byView.longestLine());
	std::u32string viewLine, moveLine;
	for(std::size_t line = 0; line < byView.lineCount(); ++line) {
		byView.line(line, viewLine);
		byMove.line(line, moveLine);
		REQUIRE(moveLine == viewLine);
	}
	const std::size_t size = byView.size();
	const std::size_t spare = size / 8 + 4096;
	CHECK(byMove.memory() <= byView.memory() + spare);
	CHECK(byView.memory() <= byMove.memory() + spare);
	std::mt19937 random(seed);
	for(int i = 0; i < 200; ++i) {
		const std::size_t offset = size == 0 ? 0 : random() % (size + 1);
		CHECK(byMove.positionOf(offset) == byView.positionOf(offset));
		const TextPosition at{random() % (byView.lineCount() + 1), random() % 200};
		CHECK(byMove.offsetOf(at) == byView.offsetOf(at));
	}
}

/// @brief Makes the same edit in a model, as an undo step.
/// @param model The model.
void editInStep(TextModel& model) {
	model.beginStep(false, {}, {});
	model.insert(model.positionOf(model.size() / 2), "inserted\n\xC3\xA9");
	const std::size_t from = model.size() / 3;
	model.erase(model.positionOf(from), model.positionOf(from + std::min<std::size_t>(from, 7)));
	model.endStep();
}

} // namespace

TEST_CASE("text model: a text handed over by move is the same as one copied from a view") {
	std::vector<std::string> texts{"",
	                               "a",
	                               sampleText((std::size_t{64} << 10) - 1, 1, false),
	                               sampleText(std::size_t{64} << 10, 2, false),
	                               sampleText(std::size_t{1} << 20, 3, false),
	                               sampleText(std::size_t{1} << 20, 4, true)};
	// A three-byte sequence cut short across the 64 KiB boundary
	texts.push_back(std::string((std::size_t{64} << 10) - 1, 'x') + "\xE2\x82" + "after\n" + std::string(70000, 'y'));
	const std::size_t reserved = texts.size(); // the next is moved in with a large reserve
	texts.push_back(sampleText(std::size_t{256} << 10, 5, false));
	std::uint32_t seed = 10;
	for(std::size_t i = 0; i < texts.size(); ++i) {
		const std::string& text = texts[i];
		CAPTURE(text.size());
		TextModel byView, byMove;
		byView.assign(std::string_view(text));
		byMove.assign(i == reserved ? withReserve(text) : std::string(text));
		checkSame(byView, byMove, ++seed);

		editInStep(byView);
		editInStep(byMove);
		checkSame(byView, byMove, ++seed);
		for(const bool redo : {false, true}) {
			TextPosition caretView, anchorView, caretMove, anchorMove;
			CHECK(byView.undo(redo, caretView, anchorView) == byMove.undo(redo, caretMove, anchorMove));
			CHECK(caretMove == caretView);
			CHECK(anchorMove == anchorView);
			checkSame(byView, byMove, ++seed);
		}
	}
}

TEST_CASE("text model: assigning by move picks the moving overload only for an rvalue std::string") {
	TextModel model;
	const std::string kept(std::size_t{100} << 10, 'k');
	model.assign(kept); // an lvalue: viewed, so still whole
	CHECK(kept.size() == std::size_t{100} << 10);
	model.assign("literal");
	CHECK(model.text() == "literal");
	std::string given(std::size_t{100} << 10, 'g');
	model.assign(std::move(given));
	CHECK(model.size() == std::size_t{100} << 10);
	CHECK(model.lineCount() == 1);
}

TEST_CASE("text editor: setText by move shows the same text as setText from a view") {
	for(const std::string& text : {std::string("short\ttext\r\n"), sampleText(std::size_t{1} << 20, 21, true),
	                               sampleText(std::size_t{1} << 20, 22, false)}) {
		affresco::TextEditor byView, byMove;
		byView.setText(std::string_view(text));
		byMove.setText(std::string(text));
		REQUIRE(byMove.text() == byView.text());
		checkSame(byView.model(), byMove.model(), 99);
		CHECK(byMove.model().undoSteps() == byView.model().undoSteps());
		byMove.setText(std::string(text)); // the same text again: no edit
		CHECK(byMove.model().undoSteps() == byView.model().undoSteps());
	}
}
