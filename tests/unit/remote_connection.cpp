/// @file
/// A client's live connection (affresco::remote::Connection) against a wire of the test's own: what it says, what it
/// keeps when the wire is lost, and how it comes back.

#include "RemoteWire.hpp"

#include "affresco/remote/Uses.hpp"

using namespace affresco;
using remote::Outcome;
using testing::Hours;
using testing::Wire;
using testing::WireNetwork;

namespace {

/// A client connected to a server that the test plays.
struct Client {
	WireNetwork network;                            ///< Its network.
	Hours hours;                                    ///< Its time.
	remote::Uses uses;                              ///< What it says it uses.
	int keys = 0;                                   ///< Keys given.
	std::vector<std::string> sessions;              ///< The sessions it was told to keep.
	std::unique_ptr<remote::Connection> connection; ///< It.

	Client() {
		remote::Options options;
		options.address = remote::liveAddress("https://osteria.example/");
		options.client = "guest";
		options.contract = "9f2c";
		options.uses = [this] { return uses; };
		options.later = [this](int wait, std::function<void()> task) { hours.later(wait, std::move(task)); };
		options.chance = [] { return 1.0; };
		options.key = [this] { return "key-" + std::to_string(++keys); };
		connection = std::make_unique<remote::Connection>(
		    network, options, remote::Told{.changed = {}, .session = [this](const std::string& session) {
			                                   sessions.push_back(session);
		                                   }});
	}
	/// The newest wire. @return It.
	Wire& wire() { return *network.wires.back(); }
	/// The server lets it in. @param more What the welcome says besides.
	void welcome(const json& more = json::object()) {
		wire().handlers.opened();
		json message = {{"type", "welcome"}, {"viewer", {{"id", "table-7"}, {"roles", {"guest"}}}}, {"version", 10}};
		message.update(more);
		wire().say(message);
	}
};

} // namespace

TEST_CASE("remote: a connection says who it is, and is told who it speaks for") {
	Client client;
	client.connection->signIn("code", "table-7");
	CHECK(client.network.wires.empty()); // nothing before it is opened
	client.connection->open();
	CHECK(client.wire().url == "wss://osteria.example/live");
	client.welcome({{"session", "s-1"}, {"contract", "9f2c"}});
	json hello = client.wire().said.front();
	CHECK(hello.value("uses", "") == client.uses.hash());
	hello.erase("uses");
	CHECK(hello ==
	      json({{"type", "hello"}, {"protocol", 1}, {"client", "guest"}, {"contract", "9f2c"}, {"code", "table-7"}}));
	CHECK(client.connection->state() == remote::State::Live);
	CHECK(client.connection->viewer()["id"] == "table-7");
	CHECK(client.sessions == std::vector<std::string>{"s-1"});
}

TEST_CASE("remote: an answer is kept up to date by patches, and outlives the wire") {
	Client client;
	client.connection->open();
	int told = 0;
	const auto id = client.connection->watch({"tableOrder", nullptr, {"state"}}, [&] { ++told; });
	client.welcome();
	CHECK(client.wire().heard("watch") ==
	      json({{"type", "watch"}, {"id", id}, {"query", "tableOrder"}, {"pull", {"state"}}}));
	CHECK(client.connection->state() == remote::State::Behind); // it waits for the first answer
	client.wire().say({{"type", "result"}, {"id", id}, {"version", 10}, {"value", {{"state", "open"}}}});
	CHECK(client.connection->state() == remote::State::Live);
	client.wire().say({{"type", "change"},
	                   {"id", id},
	                   {"version", 12},
	                   {"patch", json::array({{{"op", "replace"}, {"path", "/state"}, {"value", "paid"}}})}});
	CHECK((*client.connection->answer(id))["state"] == "paid");
	CHECK(told == 2);

	client.wire().cut();
	CHECK(client.connection->state() == remote::State::Behind);
	CHECK((*client.connection->answer(id))["state"] == "paid");
	client.hours.pass(500);
	REQUIRE(client.network.wires.size() == 2);
	client.wire().cut(); // nobody answers this time
	CHECK(client.connection->state() == remote::State::Offline);
	client.hours.pass(999); // the second wait is longer
	CHECK(client.network.wires.size() == 2);
	client.hours.pass(1);
	REQUIRE(client.network.wires.size() == 3);
	client.welcome();
	CHECK(client.wire().heard("watch")["since"] == 12);
	client.wire().say({{"type", "change"}, {"id", id}, {"version", 12}, {"patch", json::array()}});
	CHECK(client.connection->state() == remote::State::Live);
	CHECK(told == 2); // nothing changed, so nothing is drawn
}

TEST_CASE("remote: the first version of a server's records is 0, and an answer of it is followed") {
	Client client;
	client.connection->open();
	client.welcome();
	const auto id = client.connection->watch({"tableOrder", nullptr, nullptr}, {});
	client.wire().say({{"type", "result"}, {"id", id}, {"version", 0}, {"value", nullptr}});
	client.wire().say({{"type", "change"},
	                   {"id", id},
	                   {"version", 1},
	                   {"patch", json::array({{{"op", "replace"}, {"path", ""}, {"value", {{"state", "open"}}}}})}});
	CHECK(*client.connection->answer(id) == json({{"state", "open"}}));
	CHECK(client.wire().count("watch") == 1); // it wasn't asked again
}

TEST_CASE("remote: a patch that doesn't fit, or could grow without end, has the answer asked afresh") {
	Client client;
	client.connection->open();
	client.welcome();
	const auto id = client.connection->watch({"menu", nullptr, nullptr}, {});
	client.wire().say({{"type", "result"}, {"id", id}, {"version", 1}, {"value", json::array({1})}});
	const json patches = json::array({json::array({{{"op", "replace"}, {"path", "/9/x"}, {"value", 1}}}),
	                                  json::array({{{"op", "copy"}, {"from", ""}, {"path", "/0"}}}), json("no patch")});
	for(std::size_t i = 0; i < patches.size(); ++i) {
		client.wire().say({{"type", "change"}, {"id", id}, {"version", 2}, {"patch", patches[i]}});
		CHECK(client.wire().count("watch") == i + 2);
		CHECK_FALSE(client.wire().said.back().contains("since"));
		CHECK(*client.connection->answer(id) == json::array({1})); // the last answer stays until then
		client.wire().say({{"type", "result"}, {"id", id}, {"version", 3}, {"value", json::array({1})}});
	}
}

TEST_CASE("remote: commands wait for the wire in order, and are sent again with their keys") {
	Client client;
	client.connection->open();
	std::vector<std::string> done;
	const auto note = [&](const char* name) {
		return [&done, name](const Outcome& outcome) {
			done.push_back(std::holds_alternative<remote::Result>(outcome) ? name : std::string(name) + " refused");
		};
	};
	client.connection->run("placeOrder", {{"count", 1}}, note("first"));
	client.connection->run("payBill", nullptr, note("second"));
	CHECK(client.connection->waiting() == 2);
	client.welcome();
	REQUIRE(client.wire().count("run") == 2);
	const json first = client.wire().heard("run");
	CHECK(first["key"] == "key-1");
	client.wire().cut();
	client.hours.pass(500);
	client.welcome();
	CHECK(client.wire().heard("run") == first); // the same call, the same key
	client.wire().say({{"type", "done"}, {"id", first["id"]}, {"version", 11}, {"value", nullptr}});
	client.wire().say(
	    {{"type", "refused"}, {"id", client.wire().said.back()["id"]}, {"kind", "rule"}, {"message", "No."}});
	CHECK(done == std::vector<std::string>{"first", "second refused"});
	CHECK(client.connection->waiting() == 0);
}

TEST_CASE("remote: a server that stops answering is taken for dead, and one that moves is found again at once") {
	Client client;
	client.connection->open();
	client.welcome();
	client.connection->run("payBill", nullptr, {});
	client.hours.pass(20000);
	CHECK_FALSE(client.network.wires[0]->open);
	client.hours.pass(500);
	REQUIRE(client.network.wires.size() == 2);
	client.welcome();
	client.wire().say({{"type", "moving"}});
	client.hours.pass(500);
	CHECK(client.network.wires.size() == 3);
}

TEST_CASE("remote: a session that ended gives way to the token, then nobody is signed in") {
	Client client;
	client.connection->signIn("token", "t-1");
	client.connection->signIn("session", "old");
	client.connection->open();
	const json no = {{"type", "refused"}, {"kind", "signIn"}, {"message", "Sign in first."}};
	client.wire().handlers.opened();
	CHECK(client.wire().said.back()["session"] == "old");
	client.wire().say(no);
	CHECK(client.sessions == std::vector<std::string>{""});
	client.hours.pass(500);
	client.wire().handlers.opened();
	CHECK(client.wire().said.back()["token"] == "t-1");
	client.wire().say(no);
	CHECK(client.connection->signedOut());
	CHECK(client.connection->state() == remote::State::Offline);
	CHECK(client.connection->refused().value_or(remote::Refusal{}).message == "Sign in first.");
	client.hours.pass(100000);
	CHECK(client.network.wires.size() == 2); // it doesn't knock again with what was refused
}

TEST_CASE("remote: signing out forgets every answer, and the commands that waited") {
	Client client;
	client.connection->open();
	client.welcome({{"session", "s-1"}});
	const auto id = client.connection->watch({"menu", nullptr, nullptr}, {});
	client.wire().say({{"type", "result"}, {"id", id}, {"version", 1}, {"value", 5}});
	std::string kind;
	client.connection->run("payBill", nullptr,
	                       [&](const Outcome& outcome) { kind = std::get<remote::Refusal>(outcome).kind; });
	client.connection->signOut();
	CHECK(client.wire().heard("signOut").is_object());
	CHECK(client.connection->answer(id) == nullptr);
	CHECK(client.connection->viewer().is_null());
	CHECK(kind == "signIn");
	CHECK(client.sessions == std::vector<std::string>{"s-1", ""});
	client.hours.pass(100000);
	CHECK(client.network.wires.size() == 1);
}

TEST_CASE("remote: nothing of one person is shown to the next, or done as them") {
	Client client;
	client.connection->signIn("token", "ada");
	client.connection->open();
	client.welcome();
	const auto id = client.connection->watch({"tableOrder", nullptr, nullptr}, {});
	client.wire().say({{"type", "result"}, {"id", id}, {"version", 10}, {"value", "ada's"}});
	client.wire().cut();
	std::string kind;
	client.connection->run("payBill", nullptr,
	                       [&](const Outcome& outcome) { kind = std::get<remote::Refusal>(outcome).kind; });
	client.connection->signIn("token", "rosa");
	client.welcome({{"viewer", {{"id", "rosa"}, {"roles", {"guest"}}}}});
	CHECK(client.connection->answer(id) == nullptr);
	CHECK_FALSE(client.wire().heard("watch").contains("since"));
	CHECK(kind == "signIn");
	CHECK(client.wire().count("run") == 0);
	CHECK(client.connection->viewer()["id"] == "rosa");
}

TEST_CASE("remote: an answer already seen is shown at once when its query comes back") {
	Client client;
	client.connection->open();
	client.welcome();
	const auto mains = client.connection->watch({"menu", {{"course", "main"}}, nullptr}, {});
	client.wire().say({{"type", "result"}, {"id", mains}, {"version", 4}, {"value", json::array({"carbonara"})}});
	client.connection->stop(mains);
	CHECK(client.wire().said.back() == json({{"type", "unwatch"}, {"id", mains}}));
	const auto drinks = client.connection->watch({"menu", {{"course", "drink"}}, nullptr}, {});
	CHECK(client.connection->answer(drinks) == nullptr);
	const auto again = client.connection->watch({"menu", {{"course", "main"}}, nullptr}, {});
	REQUIRE(client.connection->answer(again) != nullptr);
	CHECK(client.wire().said.back()["since"] == 4);
}

TEST_CASE("remote: what a server sends that is no message is passed over") {
	Client client;
	client.connection->open();
	client.welcome();
	for(const std::string& text : {std::string("not json"), std::string("[]"), std::string(R"({"type":"result"})"),
	                               std::string(R"({"type":"result","id":99,"value":1})"), std::string(2000, '[')})
		client.wire().handlers.message(text);
	CHECK(client.connection->state() == remote::State::Live);
}

TEST_CASE("remote: the list of what a client uses is sent to a server that hasn't seen its hash") {
	remote::Uses uses;
	uses.read("tableOrder", {"state", {{"lines", {"count"}}}});
	uses.commands = {"placeOrder"};
	CHECK(uses.toJson() == json({{"commands", {"placeOrder"}},
	                             {"queries", {{"tableOrder", {"lines.count", "state"}}}},
	                             {"topics", json::array()}}));
	CHECK(uses.hash().size() == 16);
	Client client;
	client.connection->open();
	client.welcome({{"wants", {"uses"}}});
	CHECK(client.wire().heard("uses").is_object());
}
