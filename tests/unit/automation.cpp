/// @file
/// The automation module, headless: reading scenarios files (and the errors that name the place), key names,
/// state paths, the PNG reader golden images go through, and scenarios played on a small screen.

#include "HistoryFiles.hpp" // TemporaryFolder
#include "Internal.hpp"
#include "Pictures.hpp"
#include "Png.hpp"
#include "PngReader.hpp"

#include <affresco/automation/Scenarios.hpp>
#include <affresco/channel/Sockets.hpp>
#include <affresco/core/Executor.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::DocumentError;
using affresco::json;
namespace automation = affresco::automation;

namespace {

/// A screen with a counter, a text field that adds what is typed to a list, and a delayed message.
constexpr std::string_view counterScreen = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"window": { "width": 400, "height": 300 },
	"state": { "clicks": 0, "items": [], "draft": "", "message": "" },
	"root": { "id": "root", "children": [
		{ "type": "label", "id": "count", "text": "{{state.clicks}} clicks", "width": 200, "height": 40,
		  "onClick": [{ "increment": "state.clicks" }, { "after": 500, "do": [{ "set": "state.message", "to": "later" }] }],
		  "onContextMenu": [{ "set": "state.message", "to": "menu" }] },
		{ "type": "textarea", "id": "field", "bind": "state.draft", "anchors": { "top": 50 }, "width": 200, "height": 30,
		  "onSubmit": [{ "push": "state.items", "value": "{{event.text}}" }, { "set": "state.draft", "to": "" }] },
		{ "type": "label", "id": "item", "text": "{{item}}", "repeat": { "for": "item", "in": "state.items" },
		  "anchors": { "top": 100 }, "width": 200, "height": 20 },
		{ "type": "panel", "id": "hidden", "visible": false, "color": "#ff0000" }
	] }
})json";

/// A folder with the counter screen in it, and a scenarios file next to it.
class Fixture {
public:
	Fixture() {
		std::ofstream(folder_.path() / "counter.screen.json") << counterScreen;
	}

	/// Reads scenarios written for the counter screen.
	/// @param scenarios The "scenarios" list, as JSON text.
	/// @return The file.
	[[nodiscard]] automation::ScenarioFile scenarios(std::string_view scenarios) const {
		return automation::ScenarioFile::parse(R"({"version": 2, "screen": "counter.screen.json", "scenarios": )" +
		                                           std::string(scenarios) + "}",
		                                       folder_.path() / "counter.scenarios.json");
	}

	/// The folder the screen is in.
	/// @return It.
	[[nodiscard]] const std::filesystem::path& folder() const { return folder_.path(); }

private:
	affresco::test::TemporaryFolder folder_; ///< Holds the screen.
};

/// The error reading a scenarios file gives.
/// @param text The file.
/// @return Its message, or "" if it reads.
std::string errorOf(std::string_view text) {
	try {
		static_cast<void>(automation::ScenarioFile::parse(text, "place.scenarios.json"));
	} catch(const DocumentError& error) {
		return error.what();
	}
	return "";
}

/// Whether two scenarios say the same: every field, but the screen's file, which each names in its own notation.
/// @param a One. @param b The other.
/// @return true if they do.
bool sameScenario(const automation::Scenario& a, const automation::Scenario& b) {
	return a.name == b.name && a.screen.stem() == b.screen.stem() && a.scale == b.scale && a.morph == b.morph &&
	       a.needsPictures == b.needsPictures && a.steps == b.steps;
}

/// Reads a key as a step writes it.
/// @param text The key.
/// @return It, or Key::Unknown with no modifiers if it isn't one.
automation::detail::KeyPress key(std::string_view text) {
	return automation::detail::parseKey(text).value_or(automation::detail::KeyPress{});
}

/// A scenarios file with one scenario of one step.
/// @param step The step, as JSON text.
/// @return The file.
std::string oneStep(std::string_view step) {
	return R"({"version": 2, "screen": "a.json", "scenarios": [{"name": "a", "steps": [)" + std::string(step) + "]}]}";
}

/// An Executor that drops what it is given: a server that listens, and never answers.
class Dropping final : public affresco::Executor {
public:
	/// Drops @p task.
	/// @param task The task.
	void post(std::function<void()> task) override { static_cast<void>(task); }
};

/// A scenarios file with one scenario at a scale.
/// @param scale The scale, as JSON text.
/// @return The file.
std::string atScale(std::string_view scale) {
	return R"({"version": 2, "screen": "a.json", "scenarios": [{"name": "a", "scale": )" + std::string(scale) +
	       R"(, "steps": []}]})";
}

} // namespace

TEST_CASE("automation: a scenarios file in Lisp is the same scenarios, checked the same") {
	const Fixture fixture;
	const automation::ScenarioFile lisp =
	    automation::ScenarioFile::parse(R"lisp(;;; counter.scenario.lisp --- the counter
{:screen counter.screen.json
 :scenarios [{:name typed
              :note "What is typed is a map too."
              :steps [{:type pri} {:click {:role button :name "Add"} :nth 0} {:wait 50}
                      {:expect {:state count :is 1}}]}]})lisp",
		                                fixture.folder() / "counter.scenario.lisp");
	const automation::ScenarioFile json = fixture.scenarios(R"([{"name": "typed", "steps": [
		{"type": "pri"}, {"click": {"role": "button", "name": "Add"}, "nth": 0}, {"wait": 50},
		{"expect": {"state": "count", "is": 1}}]}])");
	REQUIRE(lisp.scenarios.size() == 1);
	CHECK(sameScenario(lisp.scenarios[0], json.scenarios[0]));

	const auto lispError = [](std::string_view text) {
		try {
			static_cast<void>(automation::ScenarioFile::parse(text, "place.scenario.lisp"));
		} catch(const DocumentError& error) {
			return std::string(error.what());
		}
		return std::string();
	};
	CHECK(lispError("{:screen a.screen.lisp :scenarios [{:name a :steps [{:clik \"#a\"}]}]}")
	          .contains("place.scenario.lisp: scenarios[0].steps[0]: unknown step"));
	CHECK(lispError("{:screen a.screen.lisp\n :scenarios [}").contains("place.scenario.lisp: line 2, column 14"));
	CHECK(lispError("{:version 3 :screen a.screen.lisp :scenarios []}").contains("version: expected 1 or 2"));
}

TEST_CASE("automation: a screen's scenarios, and a folder's, are the Lisp ones where both are there") {
	const affresco::test::TemporaryFolder folder;
	for(const char* name : {"a.scenarios.json", "a.scenario.lisp", "b.scenarios.json", "c.scenario.lisp", "d.json"})
		std::ofstream(folder.path() / name) << "{}";
	CHECK(automation::scenariosBeside(folder.path() / "a.screen.json") == folder.path() / "a.scenario.lisp");
	CHECK(automation::scenariosBeside(folder.path() / "b.screen.lisp") == folder.path() / "b.scenarios.json");
	CHECK_FALSE(automation::scenariosBeside(folder.path() / "d.screen.json"));
	CHECK_FALSE(automation::scenariosBeside(folder.path() / "a.json"));
	CHECK(automation::scenariosIn(folder.path()) ==
	      std::vector<std::filesystem::path>{folder.path() / "a.scenario.lisp", folder.path() / "b.scenarios.json",
	                                         folder.path() / "c.scenario.lisp"});
	CHECK(automation::scenariosIn(folder.path() / "none").empty());
}

TEST_CASE("automation: every scenarios file written in Lisp says what its JSON twin says") {
	std::size_t twins = 0;
	for(const auto& entry : std::filesystem::recursive_directory_iterator(AFFRESCOUI_EXAMPLES_DIRECTORY)) {
		const std::string file = entry.path().string();
		constexpr std::string_view ending = ".scenario.lisp";
		if(!file.ends_with(ending)) continue;
		const std::string twin = file.substr(0, file.size() - ending.size()) + ".scenarios.json";
		if(!std::filesystem::exists(twin)) continue;
		++twins;
		const automation::ScenarioFile lisp = automation::ScenarioFile::load(entry.path());
		const automation::ScenarioFile json = automation::ScenarioFile::load(twin);
		INFO(file);
		REQUIRE(lisp.scenarios.size() == json.scenarios.size());
		for(std::size_t i = 0; i < lisp.scenarios.size(); ++i) {
			INFO(lisp.scenarios[i].name);
			CHECK(sameScenario(lisp.scenarios[i], json.scenarios[i]));
		}
	}
	CHECK(twins > 0);
}

TEST_CASE("automation: a scenarios file that is wrong says where") {
	CHECK(errorOf(oneStep(R"({"clik": "#a"})")).starts_with("AffrescoUI scenarios: place.scenarios.json: "
	                                                        "scenarios[0].steps[0]: unknown step"));
	CHECK(errorOf(oneStep(R"({"click": "#a", "type": "x"})")).contains("one step does one thing: 'click' and 'type'"));
	CHECK(errorOf(oneStep(R"({"click": "a"})")).contains("steps[0].click: expected [x, y] in window units, \"#id\", or"));
	CHECK(errorOf(oneStep(R"({"click": {"name": "Save"}})")).contains("steps[0].click.role: expected a role"));
	CHECK(errorOf(oneStep(R"({"click": {"role": "button", "nme": "Save"}})")).contains("click.nme: unknown key here"));
	CHECK(errorOf(oneStep(R"({"key": "cmd+nope"})")).contains("steps[0].key: expected a key: enter,"));
	CHECK(errorOf(oneStep(R"({"wait": -1})")).contains("steps[0].wait: expected milliseconds"));
	CHECK(errorOf(oneStep(R"({"click": "#a", "colour": 1})")).contains("steps[0].colour: unknown key here"));
	CHECK(errorOf(oneStep(R"({"expect": {"state": "cards[x]", "is": 1}})")).contains("expect.state: expected a path"));
	CHECK(errorOf(oneStep(R"({"expect": {"state": "computed.total", "is": 1}})")).contains("computed values aren't read"));
	CHECK(errorOf(oneStep(R"({"expect": {"state": "a"}})")).contains("\"state\" needs \"is\""));
	CHECK(errorOf(oneStep(R"({"expect": {"node": "#a", "property": "colour", "is": 1}})"))
	          .contains("expect.property: expected one of text, textColor"));
	CHECK(errorOf(oneStep(R"({"expect": {"node": "#a", "text": "x", "exists": true}})")).contains("expected one of"));
	CHECK(errorOf(oneStep(R"({"expect": {"image": "../escape"}})")).contains("expect.image: expected a name"));
	CHECK(errorOf(oneStep(R"({"drag": "#a"})")).contains("\"drag\" needs \"to\""));
	CHECK(errorOf(oneStep(R"({"choose": "../deck.json"})")).contains("steps[0].choose: expected a file name"));
	CHECK(errorOf(oneStep(R"({"choose": 3})")).contains("steps[0].choose: expected a file name"));
	CHECK(errorOf(oneStep(R"({"choose": null})")).empty());
	CHECK(errorOf(oneStep(R"({"propose": "x"})")).contains("steps[0].propose: expected a revision"));
	CHECK(errorOf(R"({"version": 2, "screen": "a.json", "scenarios": [{"name": "a", "steps": []}, {"name": "a", "steps": []}]})")
	          .contains("scenarios[1].name: 'a' is the name of another scenario"));
	CHECK(errorOf(R"({"scenarios": [{"name": "a", "screen": "a.json"}]})").contains("version: expected 1"));
	CHECK(errorOf(R"({"version": 2, "scenarios": [{"name": "a"}]})").contains("scenarios[0]: no \"screen\""));
	CHECK(errorOf("{").contains("place.scenarios.json"));
	CHECK(errorOf(oneStep(R"({"note": "only a comment"}, {"click": [1, 2], "note": "and a click"})")).empty());
	CHECK(errorOf(oneStep(R"({"click": "#a", "error": ""})")).contains("steps[0].error: expected a part of the error"));
	CHECK(errorOf(oneStep(R"({"expect": {"state": "a", "is": 1}, "error": "x"})")).contains("not 'expect'"));
	CHECK(errorOf(oneStep(R"({"note": "a comment", "error": "x"})")).contains("a comment raises no error"));
	CHECK(errorOf(oneStep(R"({"action": "go", "error": "no sign-in"})")).empty());
}

TEST_CASE("automation: a scenario's scale is 1 to 4 in quarters, as displays at 125% and 150% are") {
	const std::array<std::pair<std::string_view, float>, 5> read = {
	    {{"1", 1.0f}, {"1.25", 1.25f}, {"1.5", 1.5f}, {"2", 2.0f}, {"4", 4.0f}}};
	for(const auto& [text, scale] : read) {
		CAPTURE(text);
		CHECK(automation::ScenarioFile::parse(atScale(text), "place.scenarios.json").scenarios.at(0).scale == scale);
	}
	CHECK(automation::ScenarioFile::parse(oneStep(R"({"wait": 0})"), "place.scenarios.json").scenarios.at(0).scale ==
	      1.0f);
	const std::array<std::string_view, 6> refused = {"0.75", "1.1", "4.25", "\"2\"", "null", "true"};
	for(const std::string_view text : refused) {
		CAPTURE(text);
		CHECK(errorOf(atScale(text)).ends_with("scenarios[0].scale: expected 1 to 4, in quarters (1, 1.25, 1.5, ...)"));
	}
}

TEST_CASE("automation: an error in a handler fails its step, unless the step names it or the handler handles it") {
	const Fixture fixture;
	automation::Options options;
	options.document = R"json({
		"format": "affrescoui-screen", "version": 2, "window": { "width": 200, "height": 100 },
		"state": { "a": 0, "b": 0 },
		"actions": {
			"inner": [{ "set": "state.a", "to": "{{x}}" }],
			"outer": [{ "run": "inner", "with": { "x": "{{nope}}" } }, { "set": "state.b", "to": 1 }],
			"fine": [{ "set": "state.b", "to": 2 }],
			"absent": [{ "call": "nothing", "onError": [{ "set": "state.b", "to": "{{error}}" }] }]
		},
		"root": { "type": "panel" }
	})json";
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "unknown", "steps": [{ "action": "outer" }, { "expect": { "state": "b", "is": 0 } }] },
		{ "name": "named", "steps": [{ "action": "outer", "error": "unknown variable 'nope'" },
			{ "expect": { "state": "b", "is": 0 } }] },
		{ "name": "another", "steps": [{ "action": "outer", "error": "no sign-in" }] },
		{ "name": "none", "steps": [{ "action": "fine", "error": "no sign-in" }] },
		{ "name": "handled", "steps": [{ "action": "absent" },
			{ "expect": { "state": "b", "is": "no native action 'nothing' registered" } }] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 5);
	// The action stopped: the step says why, and nothing after it runs
	REQUIRE(report.scenarios[0].failures.size() == 1);
	CHECK(report.scenarios[0].failures[0].step == 1);
	CHECK(report.scenarios[0].failures[0].problem.contains("actions.outer[0].with.x: unknown variable 'nope'"));
	CHECK(report.scenarios[1].passed());
	REQUIRE(report.scenarios[2].failures.size() == 1);
	CHECK(report.scenarios[2].failures[0].problem.contains("expected one with \"no sign-in\""));
	REQUIRE(report.scenarios[3].failures.size() == 1);
	CHECK(report.scenarios[3].failures[0].problem == "action: no error, expected one with \"no sign-in\"");
	CHECK(report.scenarios[4].passed()); // a host without a function is an error its "onError" handles
}

TEST_CASE("automation: keys, state paths and file names") {
	using automation::detail::parseKey;
	using automation::detail::parseStatePath;
	CHECK(key("enter").key == affresco::Key::Enter);
	CHECK(key("cmd+shift+z").key == affresco::Key::Z);
	CHECK(key("cmd+shift+z").mods.bits == 0x9);
	CHECK(key("f12").key == affresco::Key::F12);
	CHECK(key("7").key == affresco::Key::Num7);
#ifdef __APPLE__
	CHECK(key("mod+s").mods.bits == 0x8); // a screen's "mod+s": Cmd on macOS
#else
	CHECK(key("mod+s").mods.bits == 0x2); // and Ctrl elsewhere
#endif
	CHECK_FALSE(parseKey("f13"));
	CHECK_FALSE(parseKey("hyper+a"));
	CHECK_FALSE(parseKey("a+"));

	CHECK(parseStatePath("cards[0].title") == std::vector<std::string>{"cards", "0", "title"});
	CHECK(parseStatePath("board['my-list'].length") == std::vector<std::string>{"board", "my-list", "length"});
	CHECK_FALSE(parseStatePath("cards..title"));
	CHECK_FALSE(parseStatePath("cards[x]"));
	CHECK_FALSE(parseStatePath(""));

	CHECK(automation::detail::isSafeFileName("kanban-first_frame.2"));
	CHECK_FALSE(automation::detail::isSafeFileName("../golden"));
	CHECK_FALSE(automation::detail::isSafeFileName("a/b"));
	CHECK_FALSE(automation::detail::isSafeFileName(".hidden"));
}

TEST_CASE("automation: golden images decode to the pixels they were encoded from") {
	std::vector<std::uint8_t> rgb(std::size_t{37} * 23 * 3);
	for(std::size_t i = 0; i < rgb.size(); ++i) rgb[i] = static_cast<std::uint8_t>((i * 7) % 251);
	const std::string png = affresco::detail::encodePng(37, 23, rgb);
	const std::vector<std::uint8_t> bytes(png.begin(), png.end());
	std::string error;
	const auto decoded = automation::detail::decodePng(bytes, error);
	REQUIRE(decoded);
	const automation::detail::Pixels pixels = decoded.value_or(automation::detail::Pixels{});
	CHECK(pixels.width == 37);
	CHECK(pixels.height == 23);
	CHECK(pixels.rgb == rgb);

	SUBCASE("a stored deflate block") {
		// zlib header, one final stored block of 3 bytes, then their Adler-32
		const std::vector<std::uint8_t> stream = {0x78, 0x01, 0x01, 0x03, 0x00, 0xfc, 0xff, 'a', 'b', 'c',
		                                          0x02, 0x4d, 0x01, 0x27};
		const auto out = automation::detail::inflateZlib(stream, 3, error);
		REQUIRE(out);
		CHECK(out == std::optional(std::vector<std::uint8_t>{'a', 'b', 'c'}));
		CHECK_FALSE(automation::detail::inflateZlib(stream, 2, error));
		CHECK(error.contains("longer"));
	}
	SUBCASE("what isn't a golden image is refused, never trusted") {
		std::vector<std::uint8_t> damaged = bytes;
		damaged.resize(damaged.size() - 20);
		CHECK_FALSE(automation::detail::decodePng(damaged, error));
		damaged = bytes;
		damaged[damaged.size() - 20] ^= 0x55; // inside the compressed data or its checksum
		CHECK_FALSE(automation::detail::decodePng(damaged, error));
		CHECK_FALSE(automation::detail::decodePng(std::vector<std::uint8_t>{'P', 'N', 'G'}, error));
		CHECK(error == "not a PNG file");
		std::vector<std::uint8_t> huge = bytes;
		huge[16] = 0x7f; // a width of about two billion pixels
		CHECK_FALSE(automation::detail::decodePng(huge, error));
		CHECK(error.contains("more than"));
	}
}

TEST_CASE("automation: pictures of every kind decode to the pixels they were encoded from") {
	std::mt19937 random(7); // NOLINT(bugprone-random-generator-seed): the same pictures every run
	const auto roundTrip = [](int width, int height, const std::vector<std::uint8_t>& rgb) {
		const std::string png = affresco::detail::encodePng(width, height, rgb);
		std::string error;
		const auto decoded = automation::detail::decodePng(std::vector<std::uint8_t>(png.begin(), png.end()), error);
		REQUIRE_MESSAGE(decoded, error);
		CHECK(decoded->width == width);
		CHECK(decoded->height == height);
		CHECK(decoded->rgb == rgb);
	};
	const std::array<std::pair<int, int>, 5> sizes = {{{1, 1}, {3, 1}, {1, 9}, {255, 7}, {1600, 1200}}};
	for(const auto& [width, height] : sizes) {
		CAPTURE(width);
		CAPTURE(height);
		const std::size_t bytes = std::size_t{3} * static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
		std::vector<std::uint8_t> noise(bytes); // stored and literal blocks
		std::ranges::generate(noise, [&random] { return static_cast<std::uint8_t>(random() >> 24U); });
		roundTrip(width, height, noise);
		roundTrip(width, height, std::vector<std::uint8_t>(bytes, 0xd4)); // long runs, copied from one byte back
		std::vector<std::uint8_t> bands(bytes); // runs copied from further back, shorter than their distance
		for(std::size_t i = 0; i < bytes; ++i) bands[i] = static_cast<std::uint8_t>((i / 3 / 5) % 4 * 60);
		roundTrip(width, height, bands);
	}
}

TEST_CASE("automation: a picture whose pixel count wraps 32 bits is refused like any too big") {
	const std::string png = affresco::detail::encodePng(2, 2, std::vector<std::uint8_t>(12, 0));
	std::vector<std::uint8_t> bytes(png.begin(), png.end());
	const std::array<std::uint8_t, 8> sides = {0, 1, 0, 0, 0, 1, 0, 1}; // 65536 x 65537: 65536 pixels, mod 2^32
	std::ranges::copy(sides, bytes.begin() + 16);
	std::string error;
	CHECK_FALSE(automation::detail::decodePng(bytes, error));
	CHECK(error == "an image of 65536 x 65537 pixels, more than " + std::to_string(automation::detail::maxPicturePixels));
	std::string tooBig;
	bytes[16] = 0x7f; // a width of about two billion pixels: the same refusal
	CHECK_FALSE(automation::detail::decodePng(bytes, tooBig));
	CHECK(tooBig == "an image of 2130771968 x 65537 pixels, more than " +
	                    std::to_string(automation::detail::maxPicturePixels));
}

TEST_CASE("automation: a file read at its size gives exactly what reading it to the end gives") {
	const affresco::test::TemporaryFolder folder;
	std::mt19937 random(11); // NOLINT(bugprone-random-generator-seed): the same bytes every run
	const std::array<std::size_t, 4> sizes{0U, 1U, 4096U, 100003U};
	for(const std::size_t size : sizes) {
		std::string bytes(size, '\0');
		for(char& byte : bytes) byte = static_cast<char>(random() & 0xffU); // NULs and CRs included
		const std::filesystem::path path = folder.path() / ("file" + std::to_string(size));
		std::ofstream(path, std::ios::binary) << bytes;
		std::ifstream file(path, std::ios::binary);
		CHECK(automation::detail::readRest(file, path) == bytes);
	}
}

TEST_CASE("automation: a golden image is never written through a link, nor read when it is huge") {
	const affresco::test::TemporaryFolder folder;
	automation::Options options;
	options.goldens = folder.path() / "goldens";
	options.policy = automation::Goldens::RecordMissing;
	std::filesystem::create_directories(options.goldens);
	const affresco::detail::RgbImage frame{2, 2, std::vector<std::uint8_t>(12, 0x80)};
	const auto check = [&frame, &options](const std::string& name) {
		automation::Picture picture{name, automation::Picture::Outcome::Differs, 0, {}};
		automation::detail::checkGolden(frame, picture, options);
		return picture;
	};
	CHECK(check("a-plain").outcome == automation::Picture::Outcome::Recorded); // a missing one is recorded

#ifndef _WIN32 // a link needs a privilege there
	const std::filesystem::path elsewhere = folder.path() / "elsewhere.png";
	std::filesystem::create_symlink(elsewhere, options.goldens / "a-linked.png"); // dangling: it looks missing
	const automation::Picture linked = check("a-linked");
	CHECK(linked.outcome == automation::Picture::Outcome::Differs);
	CHECK(linked.problem == "could not write " + (options.goldens / "a-linked.png").string());
	CHECK_FALSE(std::filesystem::exists(elsewhere));

	// Recording over every golden image: a link to a file there is refused too, and the file is left as it was
	std::ofstream(elsewhere) << "kept";
	std::filesystem::create_symlink(elsewhere, options.goldens / "a-updated.png");
	options.policy = automation::Goldens::Update;
	CHECK(check("a-updated").problem == "could not write " + (options.goldens / "a-updated.png").string());
	CHECK(check("a-plain").outcome == automation::Picture::Outcome::Recorded); // a plain one is written over
	options.policy = automation::Goldens::RecordMissing;
	std::ifstream kept(elsewhere);
	CHECK(std::string(std::istreambuf_iterator<char>(kept), {}) == "kept");
#endif

	// Over 256 MiB, refused by its size (sparse: nothing is written to the disk)
	std::ofstream(options.goldens / "a-huge.png").put('x');
	std::filesystem::resize_file(options.goldens / "a-huge.png", (std::uintmax_t{256} << 20U) + 1);
	CHECK(check("a-huge").problem == "golden image " + (options.goldens / "a-huge.png").string() +
	                                     ": it is over 256 MiB");
}

namespace {

/// The scenarios of "scenarios play headless": two that pass, three that fail in different ways.
/// @return Their JSON.
std::string_view headlessScenarios() {
	return R"([
		{ "name": "count", "steps": [
			{ "click": "#count" },
			{ "click": "#count" },
			{ "expect": { "state": "clicks", "is": 2 } },
			{ "expect": { "node": "#count", "text": "2 clicks" } },
			{ "expect": { "state": "message", "is": "" } },
			{ "wait": 499 },
			{ "expect": { "state": "message", "is": "" } },
			{ "wait": 1 },
			{ "expect": { "state": "message", "is": "later" } }
		] },
		{ "name": "type", "steps": [
			{ "click": "#field" },
			{ "type": "héllo" },
			{ "expect": { "node": "#field", "property": "focused", "is": true } },
			{ "key": "enter" },
			{ "expect": { "state": "items.length", "is": 1 } },
			{ "expect": { "state": "items[0]", "is": "héllo" } },
			{ "expect": { "node": "#item", "text": "héllo" } },
			{ "expect": { "node": "#item", "nth": 1, "exists": false } },
			{ "expect": { "node": "#hidden", "property": "shown", "is": false } },
			{ "expect": { "node": "#count", "property": "width", "is": 200 } }
		] },
		{ "name": "fails", "steps": [
			{ "expect": { "state": "clicks", "is": 5 } },
			{ "expect": { "node": "#nothing", "exists": true } },
			{ "click": "#nothing" },
			{ "click": "#count" }
		] },
		{ "name": "draws", "steps": [{ "expect": { "image": "first-frame" } }] },
		{ "name": "by-role", "steps": [
			{ "click": { "role": "text", "name": "0 clicks" } },
			{ "expect": { "node": { "role": "text", "name": "1 clicks" }, "exists": true } },
			{ "expect": { "node": "#field", "property": "role", "is": "textbox" } },
			{ "expect": { "node": { "role": "textbox" }, "property": "focused", "is": false } },
			{ "click": { "role": "button", "name": "Nothing" } }
		] }
	])";
}

} // namespace

TEST_CASE("automation: scenarios play headless, on a clock that moves only when they wait") {
	const Fixture fixture;
	automation::Options options;
	options.pictures = false; // no OpenGL here: a scenario that draws must say so, not crash

	const automation::Report report = automation::run(fixture.scenarios(headlessScenarios()), options);

	REQUIRE(report.scenarios.size() == 5);
	CHECK(report.scenarios[0].passed());
	CHECK(report.scenarios[1].passed());
	for(const automation::Failure& failure : report.scenarios[1].failures) INFO(failure.problem);
	CHECK(report.passed() == 2);
	CHECK(report.failed() == 3);

	// Failed expectations are recorded and the scenario goes on; a step that can't be played ends it
	const automation::ScenarioResult& fails = report.scenarios[2];
	REQUIRE(fails.failures.size() == 3);
	CHECK(fails.failures[0].problem == "state clicks is 0, expected 5");
	CHECK(fails.failures[1].problem == "#nothing doesn't exist, expected it to");
	CHECK(fails.failures[2].step == 3);
	CHECK(fails.failures[2].problem == "click: no shown node '#nothing'");
	CHECK(fails.stepsPlayed == 2);

	CHECK(report.scenarios[3].failures.at(0).problem.contains("this run has no OpenGL"));
	const automation::ScenarioResult& byRole = report.scenarios[4];
	REQUIRE(byRole.failures.size() == 1);
	CHECK(byRole.failures[0].problem == "click: no shown node button 'Nothing'");
	CHECK(byRole.stepsPlayed == 4);

	CHECK(report.text() == "counter.scenarios.json: 2 passed, 3 failed\n"
	                       "FAILED fails, step 1: state clicks is 0, expected 5\n"
	                       "FAILED fails, step 2: #nothing doesn't exist, expected it to\n"
	                       "FAILED fails, step 3: click: no shown node '#nothing'\n"
	                       "FAILED draws: could not start: it draws pictures, and this run has no OpenGL\n"
	                       "FAILED by-role, step 5: click: no shown node button 'Nothing'\n");
	const json summary = report.toJson();
	CHECK(summary["passed"] == 2);
	CHECK(summary["failures"].size() == 5);
	CHECK(summary["failures"][0] == json{{"scenario", "fails"}, {"step", 1}, {"problem", "state clicks is 0, expected 5"}});
}

TEST_CASE("automation: a scenario reads a node's backdrop and momentum, null without one") {
	const Fixture fixture;
	automation::Options options;
	options.pictures = false;
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "none", "steps": [
			{ "expect": { "node": "#count", "property": "backdrop", "is": null } },
			{ "expect": { "node": "#count", "property": "momentum", "is": null } }
		] },
		{ "name": "gentle", "steps": [{ "expect": { "node": "#count", "property": "momentum", "is": "gentle" } }] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 2);
	CHECK(report.scenarios[0].passed());
	REQUIRE(report.scenarios[1].failures.size() == 1);
	CHECK(report.scenarios[1].failures[0].problem.contains("expected \"gentle\""));
	CHECK(errorOf(oneStep(R"({"expect": {"node": "#a", "property": "backdrop", "is": {"blur": 20}}})")).empty());
}

TEST_CASE("automation: a right click opens the context menu, and counts no click") {
	const Fixture fixture;
	automation::Options options;
	options.pictures = false;
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "right", "steps": [
			{ "rightClick": "#count" },
			{ "expect": { "state": "message", "is": "menu" } },
			{ "expect": { "state": "clicks", "is": 0 } }
		] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 1);
	for(const automation::Failure& failure : report.scenarios[0].failures) INFO(failure.problem);
	CHECK(report.scenarios[0].passed());
	CHECK(errorOf(oneStep(R"({"rightClick": "#a", "click": "#a"})")).contains("one step does one thing"));
}

TEST_CASE("automation: a stroke presses at its first point, moves through the others and releases at its last") {
	const Fixture fixture;
	automation::Options options;
	options.pictures = false;
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "stroke", "steps": [
			{ "stroke": [[10, 10], [100, 20], [190, 30]], "note": "begun and ended on #count: a click" },
			{ "expect": { "state": "clicks", "is": 1 } },
			{ "stroke": [[10, 10], [300.5, 250.25]], "mods": "shift", "note": "ended off it: no click" },
			{ "expect": { "state": "clicks", "is": 1 } }
		] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 1);
	for(const automation::Failure& failure : report.scenarios[0].failures) INFO(failure.problem);
	CHECK(report.scenarios[0].passed());
	CHECK(report.scenarios[0].stepsPlayed == 4);

	// 2 to 512 points, each [x, y], finite numbers within a window's largest side
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3, 4]]})")).empty());
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2]]})")).contains("steps[0].stroke: expected 2 to 512 points"));
	CHECK(errorOf(oneStep(R"({"stroke": []})")).contains("steps[0].stroke: expected 2 to 512 points"));
	CHECK(errorOf(oneStep(R"({"stroke": "#a"})")).contains("steps[0].stroke: expected 2 to 512 points"));
	std::string many = "[0, 0]";
	for(int i = 1; i < 513; ++i) many += ", [" + std::to_string(i) + ", 0]";
	CHECK(errorOf(oneStep(R"({"stroke": [)" + many + "]}")).contains("steps[0].stroke: expected 2 to 512 points"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3, "4"]]})")).contains("steps[0].stroke[1]: expected [x, y], num"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3]]})")).contains("steps[0].stroke[1]: expected [x, y]"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2, 3], [3, 4]]})")).contains("steps[0].stroke[0]: expected [x, y]"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3, 1e300]]})")).contains("steps[0].stroke[1]: expected [x, y]"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [true, 4]]})")).contains("steps[0].stroke[1]: expected [x, y]"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3, 4]], "mods": "hyper"})")).contains("steps[0].mods: expected"));
	CHECK(errorOf(oneStep(R"({"stroke": [[1, 2], [3, 4]], "nth": 1})")).contains("steps[0].nth: unknown key here"));
}

// index.scenarios.json's checks of the keys that take the platform's modifier, which each platform writes its own way
TEST_CASE("automation: the sign-in template writes its keys as the platform does") {
#ifdef __APPLE__
	const std::string j = "Cmd+J", h = "Shift+Cmd+H", q = "Shift+Cmd+Q";
#else
	const std::string j = "Ctrl+J", h = "Ctrl+Shift+H", q = "Ctrl+Shift+Q";
#endif
	const json scenarios = {
	    {"version", 2},
	    {"screen", "index.screen.json"},
	    {"scenarios",
	     {{{"name", "theme-key"},
	       {"steps",
	        {{{"expect", {{"node", "#themeToggle"}, {"property", "name"}, {"is", "Switch to dark (" + j + ")"}}}},
	         {{"click", "#themeToggle"}},
	         {{"expect", {{"node", "#themeToggle"}, {"property", "name"}, {"is", "Switch to light (" + j + ")"}}}}}}},
	      {{"name", "shortcut-keys"},
	       {"steps",
	        {{{"key", "f1"}},
	         {{"wait", 50}},
	         {{"expect", {{"node", "#shortcut-key"}, {"nth", 0}, {"text", h}}}},
	         {{"expect", {{"node", "#shortcut-key"}, {"nth", 1}, {"text", q}}}},
	         {{"expect",
	           {{"node", "#shortcut"},
	            {"nth", 0},
	            {"property", "name"},
	            {"is", "Show or hide the password, " + h}}}}}}}}}};
	automation::Options options;
	options.pictures = false;
	const automation::Report report = automation::run(
	    automation::ScenarioFile::parse(scenarios.dump(), std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) /
	                                                          "sign-in" / "json" / "keys.scenarios.json"),
	    options);
	INFO(report.text());
	REQUIRE(report.scenarios.size() == 2);
	for(const automation::ScenarioResult& scenario : report.scenarios) CHECK(scenario.passed());
}

TEST_CASE("automation: only the scenarios asked for, and on another document") {
	const Fixture fixture;
	automation::Options options;
	options.only = {"second"};
	options.document = std::string(counterScreen).replace(std::string(counterScreen).find("\"clicks\": 0"), 11,
	                                                       "\"clicks\": 7");
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "first", "steps": [{ "expect": { "state": "clicks", "is": 0 } }] },
		{ "name": "second", "steps": [{ "expect": { "state": "clicks", "is": 7 } }] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 1);
	CHECK(report.scenarios[0].name == "second");
	CHECK(report.scenarios[0].passed());
}

TEST_CASE("automation: choose answers the file dialogs with a file in the run's own folder, or cancels them") {
	const Fixture fixture;
	automation::Options options;
	options.document = R"json({
		"format": "affrescoui-screen", "version": 2, "window": { "width": 200, "height": 100 },
		"state": { "deck": { "title": "Plan" }, "opened": null, "saved": "" },
		"actions": {
			"save": [{ "saveFile": "{{state.deck}}", "onDone": [{ "set": "state.saved", "to": "{{result.name}}" }] }],
			"open": [{ "openFile": "state.opened" }]
		},
		"root": { "type": "panel" }
	})json";
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "round-trip", "steps": [
			{ "choose": null }, { "action": "save" }, { "wait": 0 }, { "expect": { "state": "saved", "is": "" } },
			{ "choose": "deck.json" }, { "action": "save" }, { "wait": 0 },
			{ "expect": { "state": "saved", "is": "deck.json" } },
			{ "action": "open" }, { "wait": 0 }, { "expect": { "state": "opened.title", "is": "Plan" } }
		] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 1);
	CHECK(report.scenarios[0].passed());
}

TEST_CASE("automation: propose submits a revision through the screen's permissions, so an agent's waits for review") {
	const Fixture fixture;
	automation::Options options;
	options.pictures = false;
	options.document = R"json({
		"format": "affrescoui-screen", "version": 2, "window": { "width": 200, "height": 100 },
		"permissions": { "allow": ["studio"], "ask": ["agent"], "reviewers": ["studio"], "deny": ["stranger"] },
		"state": { "title": "Plan" },
		"root": { "type": "panel" }
	})json";
	const automation::Report report = automation::run(fixture.scenarios(R"([
		{ "name": "reviewed", "steps": [
			{ "propose": { "author": "agent", "message": "Rename", "set": { "/state/title": "Agent's" } } },
			{ "expect": { "state": "title", "is": "Plan" } },
			{ "propose": { "author": "studio", "message": "Rename", "set": { "/state/title": "Studio's" } } },
			{ "expect": { "state": "title", "is": "Studio's" } }
		] },
		{ "name": "refused", "steps": [
			{ "propose": { "author": "stranger", "message": "Rename", "set": { "/state/title": "Theirs" } } }
		] }
	])"),
	                                                  options);
	REQUIRE(report.scenarios.size() == 2);
	CHECK(report.scenarios[0].passed());
	REQUIRE(report.scenarios[1].failures.size() == 1);
	CHECK(report.scenarios[1].failures[0].problem.starts_with("propose: refused"));
}

TEST_CASE("automation: a scenario's channels reach no host, by an absolute path either") {
	// A document played (an agent's proposal, with run_scenarios) can name a running host's socket by its full path:
	// were it to connect, its "open" handler could send that host what a reviewer would
	const std::filesystem::path socket =
	    std::filesystem::temp_directory_path() / ("aui-" + std::to_string(std::random_device{}()) + ".sock");
	Dropping executor;
	{
		const affresco::channel::SocketServer host(executor, socket, [](std::unique_ptr<affresco::Channel>) {});
		const Fixture fixture;
		automation::Options options;
		options.pictures = false;
		json document = json::parse(counterScreen);
		document["state"]["opened"] = false;
		document["channels"] = {{"peer", {{"socket", socket.string()}}}};
		document["actions"] = {{"peer:open", json::array({{{"set", "state.opened"}, {"to", true}}})}};
		options.document = document.dump();
		const automation::Report report = automation::run(
		    fixture.scenarios(R"([{ "name": "alone", "steps": [{ "expect": { "state": "opened", "is": false } }] }])"),
		    options);
		REQUIRE(report.scenarios.size() == 1);
		for(const automation::Failure& failure : report.scenarios[0].failures) INFO(failure.problem);
		CHECK(report.scenarios[0].passed());
	}
	std::error_code ignored;
	std::filesystem::remove(socket, ignored);
}

TEST_CASE("automation: an app's entry screen plays with its app's models and seed records, as the host opens it") {
	const Fixture fixture;
	std::ofstream(fixture.folder() / "models.json")
	    << R"({"models": {"notes": {"fields": {"title": {"type": "string", "required": true}}}}})";
	std::ofstream(fixture.folder() / "notes.json") << R"([{"id": "n1", "title": "From the seed"}])";
	const auto manifest = [&](std::string_view entry) {
		std::ofstream(fixture.folder() / "app.json")
		    << R"({"format": "affrescoui-app", "version": 1, "id": "counter", "name": "Counter", "entry": ")" << entry
		    << R"(", "data": {"models": "models.json", "seed": {"notes": "notes.json"}}})";
	};
	const auto played = [&](std::string_view expect) {
		automation::Options options;
		options.pictures = false;
		const automation::Report report = automation::run(
		    fixture.scenarios(std::string(R"([{ "name": "seeded", "steps": [{ "expect": )") + std::string(expect) +
		                      " }] }]"),
		    options);
		REQUIRE(report.scenarios.size() == 1);
		for(const automation::Failure& failure : report.scenarios[0].failures) INFO(failure.problem);
		return report.scenarios[0].passed();
	};
	manifest("counter.screen.json");
	CHECK(played(R"({ "data": "notes[0].title", "is": "From the seed" })"));
	CHECK(played(R"({ "state": "clicks", "is": 0 })"));
	manifest("other.screen.json"); // the counter isn't the app's entry: it plays as written, with no models
	CHECK_FALSE(played(R"({ "data": "notes[0].title", "is": "From the seed" })"));
	CHECK(played(R"({ "state": "clicks", "is": 0 })"));
}
