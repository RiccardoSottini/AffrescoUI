/// @file
/// A screen that is a client of a server (RFC 0009): its queries read as `data`, its commands, its topics, what it says
/// of the connection, and what it may do, against a server the test plays.

#include "Headless.hpp"
#include "RemoteWire.hpp"

#include <affresco/core/Executor.hpp>
#include <affresco/core/Identity.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/render/Label.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::testing::Wire;
using affresco::testing::WireNetwork;

namespace {

/// What a library offers its readers.
/// @return The contract.
json library() {
	return json::parse(R"({
		"format": "affrescoui-contract", "version": 1, "server": "library", "role": "reader", "commit": "c1",
		"models": {"books": {"one": "book", "fields": {"title": {"type": "string"}, "pages": {"type": "integer"}}}},
		"queries": {
			"shelf": {"returns": {"type": "list", "of": "book"}, "arguments": {"kind": {"type": "string"}}},
			"book": {"returns": "book", "arguments": {"id": {"type": "string", "required": true}}}},
		"commands": {"borrow": {"about": "Lends a book.", "returns": "book", "arguments": {
			"book": {"type": "string", "required": true}, "weeks": {"type": "integer"}}}},
		"topics": {"returned": {"fields": {"title": {"type": "string"}}}},
		"rules": {"oneAtATime": "A reader has one book at a time."}})");
}

/// A client of the library: a shelf, one book, and a button that borrows.
/// @return The document.
json reader() {
	json document = json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": {"kind": "novel", "chosen": null, "back": "", "error": null, "signed": "", "code": "", "seen": null},
		"queries": {"shelf": {"from": "library/shelf", "with": {"kind": "{{state.kind}}"}, "pull": ["title"]},
		            "chosen": {"from": "library/book", "with": {"id": "{{state.chosen}}"}}},
		"topics": {"back": {"from": "library/returned", "run": "isBack", "with": {"title": "{{event.title}}"}}},
		"actions": {
			"isBack": [{"set": "state.back", "to": "{{title}}"}],
			"poetry": [{"set": "state.kind", "to": "poetry"}],
			"choose": [{"set": "state.chosen", "to": "b1"}],
			"borrow": [{"request": "library.borrow", "with": {"book": "b1", "weeks": null},
			            "onError": [{"set": "state.error", "to": "{{error}}"}]}],
			"borrowQuietly": [{"request": "library.borrow", "with": {"book": "b1"}}],
			"undo": [{"request": "library.undo"}],
			"in": [{"signIn": "library", "code": "{{state.code}}", "onDone": [{"set": "state.signed", "to": "yes"}],
			        "onError": [{"set": "state.signed", "to": "{{error.message}}"}]}],
			"look": [{"set": "state.seen", "to": "{{connection.library}}"}],
			"out": [{"signOut": "library"}]},
		"root": {"type": "column", "children": [
			{"type": "label", "id": "state", "text": "{{connection.library.state}}"},
			{"type": "label", "id": "may", "text": "{{connection.library.may.borrow}} {{connection.library.may.burn}}"},
			{"type": "label", "id": "count", "text": "{{length(data.shelf)}}"},
			{"type": "label", "id": "book", "text": "{{book.title}}",
			 "repeat": {"for": "book", "in": "data.shelf"}}]}
	})");
	document["connections"] = {{"library", {{"server", "https://library.example"}, {"contract", library()}}}};
	return document;
}

/// Runs what is posted when the test says so.
class Turns final : public affresco::Executor {
public:
	/// Keeps something to do. @param task It.
	void post(std::function<void()> task) override { tasks_.push_back(std::move(task)); }
	/// Runs what waits, and what that posts.
	void run() {
		while(!tasks_.empty()) {
			const std::function<void()> task = std::move(tasks_.front());
			tasks_.pop_front();
			task();
		}
	}

private:
	std::deque<std::function<void()>> tasks_; ///< In order.
};

/// Keeps the servers' sessions, and nothing else.
class Sessions final : public affresco::identity::Identity {
public:
	std::map<std::string, std::string> held; ///< By address.
	/// No providers are declared here.
	void declare(const std::vector<std::pair<std::string, affresco::identity::Provider>>& /*providers*/) override {}
	/// Nor signed in to.
	void signIn(const std::string& /*name*/, std::function<void(std::optional<std::string>)> /*done*/) override {}
	/// Nor signed out of.
	void signOut(const std::string& /*name*/) override {}
	/// No token is held. @return None.
	[[nodiscard]] std::optional<std::string> bearer(const std::string& /*name*/) const override { return std::nullopt; }
	/// So none is refused.
	void refused(const std::string& /*name*/) override {}
	/// Nothing to say of providers. @return {}.
	[[nodiscard]] json status() const override { return json::object(); }
	/// Which never changes.
	void onStatus(std::function<void()> /*callback*/) override {}
	/// Keeps a server's session. @param server Its address. @param session It.
	void keep(const std::string& server, const std::string& session) override { held[server] = session; }
	/// The session kept. @param server The server's address. @return It, or none.
	[[nodiscard]] std::optional<std::string> kept(const std::string& server) const override {
		const auto found = held.find(server);
		return found == held.end() || found->second.empty() ? std::nullopt : std::optional(found->second);
	}
};

/// The client, running in a window nobody sees.
struct Client {
	WireNetwork network;                 ///< Its network.
	Sessions sessions;                   ///< The sessions kept.
	Turns turns;                         ///< Its main thread's work.
	affresco::detail::ManualClock clock; ///< The window's time.
	std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(400, 300, clock); ///< The window.
	affresco::format::Rules rules;                      ///< The format's rules.
	affresco::vcs::Repository repository;               ///< The document.
	affresco::format::Runtime runtime{repository, "."}; ///< The screen.
	std::vector<std::string> errors;                    ///< What it reported.
	affresco::Connection listening =
	    runtime.onError.connect([this](const std::string& message) { errors.push_back(message); }); ///< For errors.

	/// Opens it. @param document The client's. @param session A session kept from last time, or "".
	explicit Client(const json& document = reader(), const std::string& session = "") : repository(rules, document) {
		if(!session.empty()) sessions.held["https://library.example"] = session;
		runtime.setExecutor(&turns);
		runtime.setNetwork(&network);
		runtime.setIdentity(&sessions);
		runtime.build(*window);
		settle();
	}
	Client(const Client&) = delete;
	Client& operator=(const Client&) = delete;
	Client(Client&&) = delete;
	Client& operator=(Client&&) = delete;
	~Client() { runtime.onError.disconnect(listening); }

	/// Lets what waits happen, and draws.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			window->render();
			turns.run();
		}
	}
	/// Lets time pass. @param milliseconds How much.
	void pass(double milliseconds) {
		clock.advance(milliseconds);
		settle();
	}
	/// Runs an action. @param name It.
	void run(const char* name) {
		runtime.runAction(name, window->root(), json());
		settle();
	}
	/// The newest wire. @return It.
	Wire& wire() { return *network.wires.back(); }
	/// The server lets it in. @param roles The viewer's.
	/// @param more What the welcome says besides.
	void welcome(const json& roles = json::array({"reader"}), const json& more = json::object()) {
		wire().handlers.opened();
		json message = {
		    {"type", "welcome"}, {"viewer", {{"id", "ada"}, {"roles", roles}}}, {"version", 1}, {"session", "s-1"}};
		message.update(more);
		say(message);
	}
	/// The server gives the contract it was asked for. @param contract It.
	void offer(const json& contract) {
		say({{"type", "contract"},
		     {"id", wire().heard("contract")["id"]},
		     {"role", "reader"},
		     {"commit", contract.value("commit", "")},
		     {"contract", contract}});
	}
	/// The server says something. @param message It.
	void say(const json& message) {
		wire().say(message);
		settle();
	}
	/// The number of the newest call of a type that names something. @param type `watch` or `run`. @param key `query`,
	/// `topic` or `command`. @param name What it names. @return It, or 0.
	std::uint64_t call(const char* type, const char* key, const char* name) {
		std::uint64_t id = 0;
		for(const json& one : wire().said)
			if(one.value("type", "") == type && one.value(key, "") == name) id = one["id"].get<std::uint64_t>();
		return id;
	}
	/// The newest watch of a query. @param query Its name. @return The message, or null.
	json asked(const char* query) {
		json found;
		for(const json& one : wire().said)
			if(one.value("type", "") == "watch" && one.value("query", "") == query) found = one;
		return found;
	}
	/// The shelf answers. @param titles The books' titles. @param version The records' version.
	void shelf(const std::vector<std::string>& titles, int version = 1) {
		json books = json::array();
		for(const std::string& title : titles) books.push_back({{"id", title}, {"title", title}});
		say({{"type", "result"}, {"id", call("watch", "query", "shelf")}, {"version", version}, {"value", books}});
	}
	/// What the screen reads. @param pointer The place in `data`. @return It.
	json data(const char* pointer) { return runtime.dataValue().at(json::json_pointer(pointer)); }
	/// The state. @param key Its key. @return Its value.
	json state(const char* key) { return repository.state()[key]; }
	/// What the screen knows of its connection. @return `connection.library`.
	json seen() {
		run("look");
		return state("seen");
	}
	/// The text of a label. @param id The label. @return It.
	std::string text(const char* id) {
		const auto* label = dynamic_cast<const affresco::Label*>(runtime.find(id));
		return label ? label->text() : "(no label)";
	}
};

} // namespace

TEST_CASE("remote screen: a query of a server is read as data, and follows what changes") {
	Client client;
	CHECK(client.errors == std::vector<std::string>{});
	CHECK(client.text("state") == "behind");
	CHECK(client.data("/shelf") == json::array()); // before the first answer: an empty list
	CHECK(client.data("/chosen").is_null());
	client.welcome();
	const json asked = client.asked("shelf");
	CHECK(asked["with"] == json({{"kind", "novel"}}));
	CHECK(asked["pull"] == json::array({"title"}));
	CHECK(client.call("watch", "query", "book") == 0); // its argument is null: it waits
	client.shelf({"Emma", "Dune"});
	CHECK(client.text("state") == "live");
	CHECK(client.text("count") == "2");
	client.say({{"type", "change"},
	            {"id", client.call("watch", "query", "shelf")},
	            {"version", 2},
	            {"patch", json::array({{{"op", "remove"}, {"path", "/0"}}})}});
	CHECK(client.text("count") == "1");
	CHECK(client.text("book") == "Dune");
	client.run("choose");
	CHECK(client.call("watch", "query", "book") != 0);
	CHECK(client.text("state") == "live"); // a new question isn't being behind
	CHECK(client.errors == std::vector<std::string>{});
}

TEST_CASE("remote screen: another argument asks another question, and what was shown stays until its answer") {
	Client client;
	client.welcome();
	client.shelf({"Emma"});
	client.run("poetry");
	CHECK(client.wire().count("unwatch") == 1);
	CHECK(client.text("book") == "Emma");
	client.shelf({"Odes", "Sonnets"});
	CHECK(client.text("count") == "2");
}

TEST_CASE("remote screen: the wire is lost, the last answers stay, and commands wait for it in order") {
	Client client;
	client.welcome();
	client.shelf({"Emma"}, 7);
	client.wire().cut();
	client.settle();
	CHECK(client.text("state") == "behind");
	CHECK(client.text("book") == "Emma");
	client.run("borrow");
	client.pass(600);
	REQUIRE(client.network.wires.size() == 2);
	client.wire().cut();
	client.settle();
	CHECK(client.text("state") == "offline");
	client.pass(2000);
	REQUIRE(client.network.wires.size() == 3);
	client.welcome();
	CHECK(client.wire().heard("hello")["session"] == "s-1");
	CHECK(client.asked("shelf")["since"] == 7);
	CHECK(client.wire().heard("run")["with"] == json({{"book", "b1"}})); // what is null isn't sent
	CHECK(client.wire().heard("run")["key"].get<std::string>().size() == 32);
}

TEST_CASE("remote screen: a refusal is the server's own sentence, and a command can be taken back") {
	Client client;
	client.welcome();
	client.run("borrow");
	client.say({{"type", "refused"},
	            {"id", client.call("run", "command", "borrow")},
	            {"kind", "rule"},
	            {"rule", "oneAtATime"},
	            {"message", "A reader has one book at a time."}});
	CHECK(client.state("error")["message"] == "A reader has one book at a time.");
	CHECK(client.state("error")["code"] == "rule");
	CHECK(client.seen()["refusal"]["rule"] == "oneAtATime");
	CHECK(client.errors == std::vector<std::string>{});
	client.run("borrowQuietly");
	CHECK(client.seen()["refusal"].is_null());
	client.say({{"type", "done"},
	            {"id", client.call("run", "command", "borrow")},
	            {"version", 3},
	            {"value", {{"id", "b1"}}},
	            {"undo", "u1"}});
	CHECK(client.seen()["undo"] == "borrow");
	client.run("undo");
	CHECK(client.wire().heard("undo")["undo"] == "u1");
}

TEST_CASE("remote screen: a topic runs a command of the client's own") {
	Client client;
	client.welcome();
	client.say(
	    {{"type", "event"}, {"id", client.call("watch", "topic", "returned")}, {"value", {{"title", "{{state}}"}}}});
	CHECK(client.state("back") == "{{state}}"); // what a server says is data: it is never worked out
}

TEST_CASE("remote screen: what the viewer may do is what the contract offers their role") {
	Client client;
	CHECK(client.text("may") == "true ");
	client.welcome(json::array({"visitor"}));
	CHECK(client.text("may") == "false ");
}

TEST_CASE("remote screen: signing in with a code, coming back with the session, and signing out") {
	Client client;
	client.wire().handlers.opened();
	client.say({{"type", "refused"}, {"kind", "signIn"}, {"message", "Sign in first."}});
	CHECK(client.seen()["signedOut"] == true);
	CHECK(client.text("state") == "offline");
	client.repository.state()["code"] = "table-7";
	client.run("in");
	client.wire().handlers.opened();
	CHECK(client.wire().heard("hello")["code"] == "table-7");
	client.say({{"type", "refused"}, {"kind", "signIn"}, {"message", "No such code."}});
	CHECK(client.state("signed") == "No such code.");
	client.run("in");
	client.welcome();
	CHECK(client.state("signed") == "yes");
	CHECK(client.sessions.held["https://library.example"] == "s-1");
	client.shelf({"Emma"});
	client.run("out");
	CHECK(client.sessions.held["https://library.example"].empty());
	CHECK(client.data("/shelf") == json::array());

	Client again(reader(), "s-9");
	again.wire().handlers.opened();
	CHECK(again.wire().heard("hello")["session"] == "s-9");
}

TEST_CASE(
    "remote screen: a server that changes while the screen runs: what still fits goes on, with its new contract") {
	Client client;
	client.welcome(json::array({"reader"}), {{"contract", "c1"}});
	client.shelf({"Emma"});
	client.run("borrowQuietly"); // not answered yet
	json next = library();
	next["commit"] = "c2";
	next["commands"]["burn"] = {{"returns", "book"}};
	next["models"]["books"]["fields"]["isbn"] = {{"type", "string"}};
	client.say({{"type", "contract"}, {"role", "reader"}, {"commit", "c2"}, {"kind", "additive"}});
	CHECK(client.text("may") == "true ");
	client.offer(next);
	CHECK(client.text("may") == "true true"); // the new contract's
	CHECK(client.text("state") == "live");
	CHECK(client.text("book") == "Emma");
	CHECK(client.seen()["waiting"] == 1);
	CHECK(client.seen()["outdated"].is_null());
	CHECK(client.wire().count("hello") == 2);
	client.say({{"type", "done"}, {"id", client.call("run", "command", "borrow")}, {"version", 2}, {"undo", "u1"}});
	CHECK(client.seen()["undo"] == "borrow");
	client.shelf({"Emma", "Dune"}, 2);
	CHECK(client.text("count") == "2");
	CHECK(client.errors == std::vector<std::string>{});
}

TEST_CASE("remote screen: what no longer fits is said, and goes on while the server answers it as before") {
	Client client;
	client.welcome(json::array({"reader"}), {{"contract", "c1"}});
	client.shelf({"Emma"});
	json next = library();
	next["commit"] = "c2";
	next["models"]["books"]["fields"]["title"] = {{"type", "object"}};
	client.say({{"type", "contract"}, {"role", "reader"}, {"commit", "c2"}, {"kind", "bridged"}});
	client.offer(next);
	CHECK(client.wire().count("hello") == 1); // it keeps the contract the server still answers it by
	CHECK(client.text("book") == "Emma");
	const json said = client.seen()["outdated"];
	CHECK(said["message"] ==
	      R"(library has changed since this app was made. What no longer fits: "chosen" and "shelf". )"
	      "They go on as before for as long as the server can answer them so.");
	CHECK(said["parts"]["queries.shelf"] ==
	      R"(library answers "shelf" otherwise now: "title" was a text, and is a map.)");

	// The next change puts it right
	next["commit"] = "c3";
	next["models"] = library()["models"];
	client.say({{"type", "contract"}, {"role", "reader"}, {"commit", "c3"}, {"kind", "bridged"}});
	client.say({{"type", "contract"},
	            {"id", client.wire().said.back()["id"]},
	            {"role", "reader"},
	            {"commit", "c3"},
	            {"contract", next}});
	CHECK(client.seen()["outdated"].is_null());
	CHECK(client.wire().count("hello") == 2);
}

TEST_CASE("remote screen: what doesn't fit a server that no longer knows its contract isn't asked, and says why") {
	Client client;
	json next = library();
	next["commit"] = "c2";
	next["queries"]["shelf"]["returns"] = "book";
	next["commands"].erase("borrow");
	client.welcome(json::array({"reader"}), {{"contract", "c2"}, {"behind", true}});
	CHECK(client.call("watch", "query", "shelf") == 0);
	client.offer(next);
	CHECK(client.call("watch", "query", "shelf") == 0);
	CHECK(client.call("watch", "topic", "returned") != 0); // that one fits
	CHECK(client.data("/shelf") == json::array());
	CHECK(client.text("may") == " ");
	CHECK(client.seen()["refused"]["shelf"]["kind"] == "behind");
	CHECK(client.seen()["refused"]["shelf"]["message"].get<std::string>().contains("gives one, where it gave several"));
	client.run("borrow");
	CHECK(client.wire().count("run") == 0);
	CHECK(client.state("error")["code"] == "behind");
	CHECK(client.state("error")["message"] == R"(library no longer does "borrow".)");
	CHECK(client.seen()["outdated"]["message"].get<std::string>().ends_with(
	    "They are left out until this app is brought up to date."));
	CHECK(client.text("state") == "live");
	CHECK(client.errors == std::vector<std::string>{});
}

TEST_CASE("remote screen: a contract it can't read is said, and nothing else changes") {
	Client client;
	client.welcome(json::array({"reader"}), {{"contract", "c1"}});
	client.shelf({"Emma"});
	client.say({{"type", "contract"}, {"role", "reader"}, {"commit", "c2"}});
	client.offer({{"format", "another"}, {"commit", "c2"}});
	CHECK(client.seen()["outdated"]["message"].get<std::string>().contains("can't read"));
	CHECK(client.text("book") == "Emma");
	CHECK(client.wire().count("hello") == 1);
	CHECK(client.errors == std::vector<std::string>{});
}
