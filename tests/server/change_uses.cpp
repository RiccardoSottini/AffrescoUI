/// @file
/// Who uses what, from the client's library to what a review says: the live connection that clients have
/// (affresco::remote), over a real network, to a server that is changed while it runs (RFC 0009 sections 5 and 10.2).

#include "Asked.hpp"
#include "Served.hpp"

#include <affresco/change/Uses.hpp>
#include <affresco/contract/Contract.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/remote/Connection.hpp>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace affresco::serving {

namespace {

using test::call;
using test::Evening;

/// The main thread of a client, which is the test's.
class Main final : public Executor {
public:
	void post(std::function<void()> task) override {
		{
			const std::scoped_lock lock(mutex_);
			tasks_.push_back(std::move(task));
		}
		woken_.notify_all();
	}
	/// Runs what comes until something is so. @param so It. @return Whether it came to be, in ten seconds.
	bool until(const std::function<bool()>& so) {
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while(!so()) {
			std::vector<std::function<void()>> now;
			{
				std::unique_lock lock(mutex_);
				if(!woken_.wait_until(lock, end, [this] { return !tasks_.empty(); })) return false;
				now.swap(tasks_);
			}
			runTasks(now);
		}
		return true;
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::condition_variable woken_;            ///< There is one.
	std::vector<std::function<void()>> tasks_; ///< In order.
};

/// The kitchen's client, as the library makes it.
struct Tablet {
	/// Connects. @param evening Where. @param name What it is called. @param uses What it uses.
	Tablet(const Evening& evening, const std::string& name, const remote::Uses& uses) {
		const std::string address = "http://127.0.0.1:" + std::to_string(evening.serving->port());
		(void)network.allow(address);
		remote::Options options;
		options.address = remote::liveAddress(address);
		options.client = name;
		options.uses = [uses = uses] { return uses; };
		options.later = [](int, const std::function<void()>&) {}; // it loses nothing here
		options.chance = [] { return 0.5; };
		options.key = [] { return std::string("a key"); };
		connection = std::make_unique<remote::Connection>(network, std::move(options), remote::Told{});
		connection->signIn("token", evening.token);
		connection->open();
	}
	/// Reads the board, which the server answers after all that was sent before. @return Whether it did.
	bool reads() {
		const std::uint64_t board =
		    connection->watch({.query = "kitchenBoard", .with = nullptr, .pull = nullptr}, [] {});
		return main.until([&] { return connection->answer(board) != nullptr; });
	}

	Main main;                                      ///< Its main thread.
	net::Client network{main, {.proxy = ""}};       ///< Its network.
	std::unique_ptr<remote::Connection> connection; ///< It.
};

} // namespace

TEST_CASE("uses: a client of the library says what it uses, and a change that takes it away names the client") {
	const Evening evening({}, test::usualDishes(), true);
	remote::Uses uses;
	uses.read("kitchenBoard", {"count", {{"dish", {"name"}}}});

	// Nobody has sent the list yet: the welcome wants it. Then it is known, for whoever has that role
	const auto wants = [&](const json& hello) {
		test::Someone someone(evening.serving->port(), hello);
		return someone.hear("welcome").contains("wants");
	};
	const json another = {{"token", evening.token}, {"client", "another"}, {"uses", uses.hash()}};
	CHECK(wants(another));
	Tablet tablet(evening, "Board", uses);
	REQUIRE(tablet.reads());
	CHECK_FALSE(wants(another));
	CHECK(wants({{"code", evening.code}, {"client", "guest"}, {"uses", uses.hash()}})); // no guest has sent it
	CHECK_FALSE(wants({{"code", evening.code}, {"client", "silent"}}));                 // nothing to ask for

	const auto owner = evening.welcomed({{"token", evening.owner}, {"client", "console"}});
	const auto proposed = [&](const json& revision) {
		owner->say(call("propose", 2, {{"message", "Less"}, {"revision", revision}}));
		const json shown = owner->hear("checked");
		return shown["impact"]["contract"]["roles"]["kitchen"]["uses"]["clients"];
	};
	const json clients = proposed({{"remove", json::array({"/server/program/kitchen/controller.lisp/kitchenBoard"})}});
	CHECK_MESSAGE(clients["break"] == 2, clients.dump(1)); // the tablet, and the one that only named the list
	CHECK_MESSAGE(clients["who"][0] == json({{"name", "Board"}, {"at", "queries.kitchenBoard"}}), clients.dump(1));
}

TEST_CASE("uses: a list is kept under its own hash only, and bounded") {
	change::Uses uses;
	remote::Uses list;
	list.read("menu", {"price"});
	const json sent = list.toJson();
	constexpr std::int64_t now = 86'400'000LL * 20'000;
	CHECK(uses.said("ada", "kitchen", "guest", "0000000000000000", sent, now).value_or("").contains("hash"));
	CHECK(uses.said("ada", "kitchen", "guest", list.hash(), json::array(), now));
	CHECK(uses.said("ada", "kitchen", "guest", list.hash(), {{"queries", {{"menu", {1}}}}}, now));
	CHECK_FALSE(uses.has("ada", "kitchen", "guest", list.hash(), now));
	remote::Uses large;
	for(int i = 0; i < 400; ++i) large.commands.insert(std::string(60, 'c') + std::to_string(i));
	CHECK(uses.said("ada", "kitchen", "guest", large.hash(), large.toJson(), now));
	CHECK(uses.toJson()["lists"].empty());

	// Whoever changes its list leaves none behind, and one person is a few callers, whatever they call themselves
	CHECK_FALSE(uses.said("ada", "kitchen", "guest", list.hash(), sent, now));
	CHECK_FALSE(uses.has("bo", "kitchen", "owner", list.hash(), now)); // another role hasn't sent it
	for(int i = 0; i < 100; ++i) {
		remote::Uses another;
		another.commands = {"command" + std::to_string(i)};
		CHECK_FALSE(uses.said("mallory", "client" + std::to_string(i), "guest", another.hash(), another.toJson(), now));
	}
	CHECK(uses.toJson()["callers"].size() == change::Uses::mostOfOne + 1);
	CHECK(uses.toJson()["lists"].size() == change::Uses::mostOfOne + 1);
	CHECK(uses.has("ada", "kitchen", "guest", list.hash(), now));
}

TEST_CASE("uses: the places of a list are the query's and the records' it leads to") {
	const contract::Contract guest = contract::contractOf(*server::test::osteria(), "guest");
	remote::Uses uses;
	uses.read("tableOrder", {"state", {{"lines", {{{"dish", {"name"}}}}}}});
	uses.topics = {"lineReady"};
	const std::set<std::string> places = change::placesOf(uses, guest);
	for(const char* place : {"queries.tableOrder.pull.lines.dish.name", "models.orders.fields.state",
	                         "models.lines.fields.dish", "models.dishes.fields.name", "topics.lineReady"})
		CHECK_MESSAGE(places.contains(place), place);
	CHECK_FALSE(places.contains("models.dishes.fields.price"));
	uses = {};
	uses.read("menu", nullptr); // all of it
	CHECK(change::placesOf(uses, guest).contains("models.dishes.fields.price"));
}

} // namespace affresco::serving
