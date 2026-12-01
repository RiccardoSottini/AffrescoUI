/// @file
/// @brief A runtime that goes while its openUrl question is shown takes the question away: the window, which outlives
/// it, asks the next question, and a key the person presses then never answers into the runtime gone.

#include "Headless.hpp"

#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;

TEST_CASE("format: a runtime gone takes its openUrl question away from the window") {
	const affresco::detail::ManualClock clock;
	const auto window = affresco::detail::createHeadlessWindow(400, 300, clock);
	const json document = {{"format", "affrescoui-screen"},
	                       {"version", 2},
	                       {"actions", {{"visit", json::array({{{"openUrl", "https://example.com/"}}})}}},
	                       {"root", {{"type", "column"}, {"id", "root"}}}};
	int opened = 0;
	{
		const affresco::format::Rules rules;
		affresco::vcs::Repository repository(rules, document);
		affresco::format::Runtime runtime(repository, "");
		runtime.setWebOpener([&opened](const std::string&) { return ++opened > 0; });
		runtime.build(*window);
		window->render();
		runtime.runAction("visit", window->root(), json::object());
		window->render();
		// Asked: the window shows one question at a time
		affresco::Confirmation another;
		another.title = "Another";
		CHECK(window->confirm(another, [](bool) {}) == 0);
	}
	// The person answers after the runtime went: nothing reaches it
	window->routeKey({affresco::Key::Escape, 0, affresco::Action::Press, {}});
	window->routeKey({affresco::Key::Escape, 0, affresco::Action::Release, {}});
	window->render();
	CHECK(opened == 0);
	// The question was taken away with it: the window asks the next one
	bool answered = false;
	affresco::Confirmation next;
	next.title = "Next";
	CHECK(window->confirm(next, [&answered](bool) { answered = true; }) != 0);
	CHECK_FALSE(answered);
}
