/// @file
/// The Console (examples/console) against a server that runs: the app's own document with no window, signed in over the
/// live binding. What its pages would show is read from it, and nothing in it knows the restaurant that is served.

#include "Changed.hpp"
#include "Served.hpp"

#include <affresco/core/Executor.hpp>
#include <affresco/core/Loop.hpp>
#include <affresco/core/ProgramConsole.hpp>
#include <affresco/document/DocumentRuntime.hpp>
#include <affresco/document/Rules.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/vcs/Repository.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

using test::Evening;

/// Runs what the network's thread posts when the test asks.
class Posted final : public Executor {
public:
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
	}
	/// Runs what was posted.
	void run() {
		std::vector<std::function<void()>> tasks;
		{
			const std::scoped_lock lock(mutex_);
			tasks.swap(tasks_);
		}
		for(const std::function<void()>& task : tasks) task();
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::vector<std::function<void()>> tasks_; ///< What waits.
};

/// A clock that goes.
class RealClock final : public Clock {
public:
	[[nodiscard]] double seconds() const noexcept override {
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}
};

/// A file of the Console. @param name Its name. @return Its text.
std::string fileOf(const std::string& name) {
	std::ifstream file(std::string(AFFRESCOUI_EXAMPLES) + "/console/" + name, std::ios::binary);
	REQUIRE(file);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/// Puts a part of the Console into its screen, as a host does with what an app names. @param document The screen.
/// @param name The part's file.
void include(json& document, const std::string& name) {
	const std::string file = std::string(AFFRESCOUI_EXAMPLES) + "/console/" + name;
	const json part = lisp::readDocument(fileOf(name), file, name);
	for(const char* section : {"program", "strings", "connections", "queries"})
		if(part.contains(section)) document[section].update(part[section]);
}

/// The Console's screen with all its parts. @return It.
json screen() {
	const std::string folder = std::string(AFFRESCOUI_EXAMPLES) + "/console/";
	json document = lisp::readDocument(fileOf("index.screen.lisp"), folder + "index.screen.lisp");
	document.erase("include");
	for(const char* name : {"look.lisp", "pages.lisp", "detail.lisp", "door.lisp", "locales/en.lisp", "data.lisp"})
		include(document, name);
	document["connections"]["server"]["contract"] =
	    notation::readDocument(fileOf("console.contract.lisp"), folder + "console.contract.lisp");
	return document;
}

/// The Console of somebody, open, with no window.
class Opened {
public:
	/// Opens it on a server. @param port The server's.
	explicit Opened(int port) {
		const std::string address = "http://127.0.0.1:" + std::to_string(port);
		runtime_.onError.connect([this](const std::string& error) { errors.push_back(error); });
		runtime_.setExecutor(&posted_);
		REQUIRE_FALSE(network_.allow(address));
		runtime_.setNetwork(&network_);
		runtime_.setServerAddress(address);
		runtime_.start(loop_);
	}
	/// What an expression of the program gives now. @param text It, in Lisp. @return Its value, printed.
	std::string value(const std::string& text) {
		const ConsoleResult result = runtime_.console().evaluate(
		    {.text = text, .file = {}, .space = {}, .origin = {}, .line = 1, .column = 1, .wholeFile = false});
		CHECK_MESSAGE(!result.error, text << ": " << result.error.value_or(""));
		return result.values.empty() ? "" : result.values.back();
	}
	/// Waits until an expression gives something that holds a text. @param text The expression. @param holds The text.
	/// @return What it gave last.
	std::string await(const std::string& text, const std::string& holds) {
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
		std::string last;
		do {
			posted_.run();
			loop_.turn();
			last = value(text);
			if(last.contains(holds)) return last;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		} while(std::chrono::steady_clock::now() < until);
		FAIL_CHECK(text << " never held " << holds << ": " << last);
		return last;
	}
	/// Puts something in the state, as the person does. @param name Its name. @param is It.
	void set(const std::string& name, const json& is) {
		const json change = {{"op", "replace"}, {"path", "/state/" + name}, {"value", is}};
		const RevisionResult done = versions_.submit({{"author", "user"}, {"patch", json::array({change})}});
		CHECK_MESSAGE(done.status == RevisionStatus::Applied, done.error);
	}
	/// Comes in with a token, at its door. @param token The token.
	void enter(const std::string& token) {
		(void)await("connection.server.signedOut", "true");
		set("token", token);
		runtime_.runAction("enter", nullptr);
	}

	std::vector<std::string> errors; ///< What went wrong in it.

private:
	RealClock clock_;                            ///< The time.
	TaskLoop loop_{clock_};                      ///< What runs later.
	Posted posted_;                              ///< What the network says.
	net::Client network_{posted_};               ///< The way out.
	format::Rules rules_;                        ///< The format's rules.
	vcs::Repository versions_{rules_, screen()}; ///< Its history.
	format::DocumentRuntime runtime_{versions_, std::string(AFFRESCOUI_EXAMPLES) + "/console"}; ///< What runs it.
};

} // namespace

TEST_CASE("the Console, served: whoever keeps the server reads its pages, made from what the server says") {
	const Evening evening({}, test::usualDishes(), true);
	const auto guest = evening.guest();
	guest->say(test::call("run", 1, {{"command", "placeOrder"}, {"key", "k1"}, {"with", server::test::carbonara()}}));
	(void)guest->hear("done");

	Opened console(evening.serving->port());
	console.enter(evening.owner);
	(void)console.await("data.contract.server", "osteria");
	CHECK(console.value("state.token") == "\"\"");

	// Records: the first model at once, then the one chosen
	(void)console.await("computed.model", "days");
	console.set("model", "dishes");
	(void)console.await("computed.rows", "Carbonara");
	CHECK(console.value("computed.headings").contains("price"));
	console.set("model", "orders");
	(void)console.await("computed.rows", "open");

	console.set("page", "runs");
	CHECK(console.await("computed.rows", "placeOrder").contains("table-7"));
	CHECK(console.value("computed.headings").contains("Command"));
	console.set("page", "measurements");
	(void)console.await("computed.rows", R"("placeOrder" "1")");
	console.set("page", "logs");
	(void)console.await("computed.columns", "level");
	CHECK(console.value("(written :time \"2027-01-01T22:52:44Z\")") == "\"2027-01-01 22:52:44 UTC\"");
	CHECK(console.value("(name-of \"at\" false)") == "\"When\"");
	console.set("page", "commands");
	(void)console.await("computed.rows", "markSoldOut");
	console.set("page", "rules");
	(void)console.await("computed.rows", "neverOversell");

	// A call, in sentences
	console.set("page", "traces");
	(void)console.await("computed.rows", "placeOrder");
	(void)console.value("(choose (:id (first computed.found)))");
	(void)console.await("state.trace", "\"");
	(void)console.await("data.trace", "text");
	for(const std::string& error : console.errors) FAIL_CHECK(error);
}

TEST_CASE("the Console, served: a change that waits is read with its evidence") {
	const Evening evening({}, test::usualDishes(), true);
	const auto agent = evening.welcomed(
	    {{"token", evening.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"})}});
	const std::string text =
	    server::test::Edited()
	        .replace("menu", "models.lisp", "dishes", ":left (", ":spicy (boolean :default false)\n           :left (")
	        .text("menu", "models.lisp", "dishes");
	agent->say(test::call("propose", 1,
	                      {{"message", "Dishes say whether they are spicy."},
	                       {"revision", {{"set", {{"/server/program/menu/models.lisp/dishes", text}}}}}}));
	(void)agent->hear("proposed");

	Opened console(evening.serving->port());
	console.enter(evening.owner);
	console.set("page", "proposals");
	(void)console.await("computed.rows", "spicy");
	(void)console.value("(choose (:id (first computed.found)))");
	(void)console.await("computed.evidence", "cases");
	CHECK(console.value("computed.facts").contains("agent/assistant"));
	CHECK_FALSE(console.value("computed.facts").contains(":key \"review\""));
	for(const std::string& error : console.errors) FAIL_CHECK(error);
}

TEST_CASE("the Console, served: whoever doesn't keep the server is told nothing of it") {
	const Evening evening({}, test::usualDishes(), true);
	Opened console(evening.serving->port());
	console.enter(evening.token); // the kitchen's
	(void)console.await("computed.is-not-theirs", "true");
	CHECK(console.value("computed.models") == "{}");
	console.set("page", "runs");
	CHECK(console.await("computed.rows", "[]") == "[]");
}

} // namespace affresco::serving
