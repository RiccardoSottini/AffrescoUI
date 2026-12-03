/// @file
/// @brief What a document's "window.menuBar" refuses, each with its place and the same words: the messages of the
/// menu bar read in a function of its own, kept as they were.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief What building a screen with a given menu bar reports.
/// @param menuBar The document's "window.menuBar".
/// @return Each error reported, joined by newlines.
std::string reportedWith(const json& menuBar) {
	json document = {{"format", "affrescoui-screen"},
	                 {"version", 2},
	                 {"window", {{"menuBar", menuBar}}},
	                 {"actions", {{"save", json::array()}}},
	                 {"menus", {{"file", {{"save", {{"run", "save"}, {"title", "Save"}}}}}}},
	                 {"root", {{"id", "root"}}}};
	ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(rules, document);
	affresco::format::Runtime runtime(repository, "");
	std::vector<std::string> errors;
	runtime.onError.connect([&errors](const std::string& message) { errors.push_back(message); });
	runtime.build(*window);
	window->render();
	std::string found;
	for(const std::string& error : errors) found += error + "\n";
	return found;
}

} // namespace

TEST_CASE("composition menu bar: a malformed bar is reported with its place and the same words") {
	CHECK(reportedWith(json::array({{{"menu", "file"}, {"title", "File"}}})).empty());
	CHECK(reportedWith(json::object()).find("window.menuBar: expected a list of menus") != std::string::npos);
	CHECK(reportedWith(json::array({"file"})).find("window.menuBar[0]") != std::string::npos);
	CHECK(reportedWith(json::array({json::object()})).find("window.menuBar[0].menu") != std::string::npos);
	CHECK(reportedWith(json::array({{{"menu", "edit"}}}))
	          .find("window.menuBar[0].menu: there is no menu 'edit' in \"menus\"") != std::string::npos);
	CHECK(reportedWith(json::array({{{"menu", "file"}, {"title", 3}}})).find("window.menuBar[0].title") !=
	      std::string::npos);
}
