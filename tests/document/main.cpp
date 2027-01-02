/// @file
/// A program that holds a document and nothing that draws: it links affrescoui::document and the version control, no
/// renderer, no window library and no font engine. It loads an app's Lisp, checks it, evaluates expressions, takes or
/// refuses revisions, and runs the app: its commands, its records, its timers.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <affresco/core/Commands.hpp>
#include <affresco/core/Loop.hpp>
#include <affresco/core/VersionControl.hpp>
#include <affresco/document/App.hpp>
#include <affresco/document/DocumentRuntime.hpp>
#include <affresco/document/Evaluate.hpp>
#include <affresco/document/NodeIds.hpp>
#include <affresco/document/Rules.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using affresco::json;
using affresco::RevisionResult;
using affresco::RevisionStatus;
using affresco::format::Rules;
using affresco::vcs::Repository;

namespace {

/// An app's file, read as a host reads it.
/// @param name The file, in this folder.
/// @return The document, its program as written.
json appNamed(const std::string& name) {
	const std::string path = std::string(AFFRESCOUI_DOCUMENT_TESTS) + "/" + name;
	std::ifstream file(path, std::ios::binary);
	REQUIRE(file);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	return affresco::lisp::readDocument(text, path);
}

/// A clock a test moves.
class TestClock final : public affresco::Clock {
public:
	[[nodiscard]] double seconds() const noexcept override { return now; }
	double now = 100.0; ///< What it shows.
};

/// Whether a command ran, with no error.
/// @param outcome What happened.
/// @return true if it did.
bool ran(const affresco::CommandOutcome& outcome) {
	return outcome.started && !outcome.failed && outcome.errors.empty();
}

/// The app of tasks, running with no window: what a server holds of an app.
class Running {
public:
	Running() {
		runtime.onError.connect([this](const std::string& error) { errors.push_back(error); });
		runtime.start(loop);
		loop.turn();
	}

	/// Runs a command as an agent, and what it defers.
	/// @param name The command.
	/// @param arguments Its arguments.
	/// @return What happened.
	affresco::CommandOutcome run(const std::string& name, json arguments = json::object()) {
		REQUIRE_FALSE(runtime.checkCommandArguments(name, arguments));
		affresco::CommandRun wanted;
		wanted.command = name;
		wanted.arguments = std::move(arguments);
		wanted.author = "agent";
		wanted.run = ++runs;
		const affresco::CommandOutcome outcome = runtime.runCommandAs(wanted);
		loop.turn();
		return outcome;
	}

	/// The app's state.
	/// @return It.
	[[nodiscard]] const json& state() const { return versions.state(); }

	TestClock clock;                                                                ///< The loop's clock.
	affresco::TaskLoop loop{clock};                                                 ///< What runs later.
	Rules rules;                                                                    ///< The format's rules.
	Repository versions{rules, appNamed("tasks.lisp")};                             ///< The app's history.
	affresco::format::DocumentRuntime runtime{versions, AFFRESCOUI_DOCUMENT_TESTS}; ///< What runs it.
	std::vector<std::string> errors;                                                ///< What onError said.
	int runs = 0;                                                                   ///< The commands run.
};

} // namespace

TEST_CASE("document: an app in Lisp loads, is checked and has no finding, with nothing that draws") {
	const Rules rules;
	const Repository versions(rules, appNamed("counter.lisp"));
	const json& document = versions.document();
	CHECK(document["root"]["id"] == "root");
	CHECK(versions.state()["count"] == 2);
	CHECK(rules.findings(document, versions.state()).empty());
	const std::vector<std::string> ids = affresco::format::nodeIds(document);
	CHECK(std::ranges::find(ids, "shown") != ids.end());
}

TEST_CASE("document: expressions and functions give their values") {
	CHECK(affresco::format::evaluateExpression("{{count * step + 1}}", {{"count", 2}, {"step", 3}}) == 7);
	CHECK(affresco::format::evaluateExpression("{{upper(name)}}", {{"name", "ada"}}) == "ADA");
}

TEST_CASE("document: a function whose work is the interface's is refused by name") {
	CHECK_THROWS_WITH_AS(
	    (void)affresco::format::evaluateExpression("{{curve(points, 0.5)}}", {{"points", json::array()}}),
	    doctest::Contains("curve"), affresco::DocumentError);
}

TEST_CASE("document: a revision is judged and applied") {
	const Rules rules;
	Repository versions(rules, appNamed("counter.lisp"));
	const json change = {{"op", "replace"}, {"path", "/state/count"}, {"value", 5}};
	const RevisionResult done = versions.submit({{"author", "user"}, {"patch", json::array({change})}});
	CHECK_MESSAGE(done.status == RevisionStatus::Applied, done.error);
	CHECK(versions.state()["count"] == 5);

	const json wrong = {{"op", "replace"}, {"path", "/root/children/0/text"}, {"value", {{"$nothing", 1}}}};
	const RevisionResult refused = versions.submit({{"author", "user"}, {"patch", json::array({wrong})}});
	CHECK(refused.status == RevisionStatus::Rejected);
}

TEST_CASE("document: an app runs with no window: its start, its commands, its records") {
	Running app;
	CHECK(app.errors == std::vector<std::string>{});
	CHECK(app.state()["message"] == "Ready"); // "onLoad"
	CHECK(app.runtime.dataValue()["tasks"].size() == 2);
	CHECK(app.runtime.commandList().size() == 2);

	const affresco::CommandOutcome added = app.run("add", {{"title", "Rest"}});
	CHECK_MESSAGE(ran(added), added.refusal.value_or(""));
	CHECK(app.runtime.dataValue()["tasks"].size() == 3);
	CHECK(app.state()["last"] == "Rest");

	CHECK(ran(app.run("finish")));
	for(const json& task : app.runtime.dataValue()["tasks"]) CHECK(task["done"] == true);
	CHECK(app.errors == std::vector<std::string>{});
}

TEST_CASE("document: a timer runs when the loop turns after it is due, never before") {
	Running app;
	app.runtime.runAction("remind", nullptr);
	app.loop.turn();
	CHECK(app.state()["message"] == "Ready");
	CHECK(app.loop.secondsToNext().value_or(-1) == doctest::Approx(0.5));
	app.clock.now += 0.6;
	app.loop.turn();
	CHECK(app.state()["message"] == "Time is up");
}

TEST_CASE("document: a revision of a running app is followed, and one that can't run is refused") {
	Running app;
	const json change = {{"op", "replace"}, {"path", "/state/last"}, {"value", "Changed"}};
	CHECK(app.versions.submit({{"author", "user"}, {"patch", json::array({change})}}).status ==
	      RevisionStatus::Applied);
	app.loop.turn();
	const json broken = {
	    {"op", "add"}, {"path", "/root/children/-"}, {"value", {{"type", "label"}, {"text", "{{1 +}}"}}}};
	CHECK(app.versions.submit({{"author", "user"}, {"patch", json::array({broken})}}).status ==
	      RevisionStatus::Rejected);
	app.loop.turn();
	CHECK(app.state()["last"] == "Changed");
	CHECK(ran(app.run("add", {{"title", "After"}})));
	CHECK(app.runtime.dataValue()["tasks"].size() == 3);
	CHECK(app.errors == std::vector<std::string>{});
}

TEST_CASE("document: a step only a window runs is refused by name, and the app goes on") {
	Running app;
	app.runtime.runAction("look", nullptr);
	REQUIRE(app.errors.size() == 1);
	CHECK(app.errors.front().find("focus") != std::string::npos);
	CHECK(ran(app.run("add", {{"title", "Still here"}})));
}
