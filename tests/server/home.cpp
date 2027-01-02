/// @file
/// A server on a thread of its own (Home), and a server served by its command's parts (apps/server/serve).

#include "Osteria.hpp"
#include "Serving.hpp"
#include "http_client.hpp"

#include <affresco/server/Home.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>

namespace affresco::server {

namespace {

/// A home with the example's server, on a store of its own.
struct House {
	/// Makes them. @param options The home's bounds.
	explicit House(HomeOptions options = {})
	    : home(
	          [this] {
		          room = std::make_unique<test::Room>();
		          return std::make_unique<Server>(test::osteria(), room->environment());
	          },
	          options) {}
	std::unique_ptr<test::Room> room; ///< What the server is handed.
	Home home;                        ///< It.
};

} // namespace

TEST_CASE("home: a question waits for its turn, and no longer than it may") {
	House house({.patience = std::chrono::milliseconds(50)});
	const auto ask = [&] {
		return house.home.ask([](Server& server) {
			Request request;
			request.name = "menu";
			return server.call(test::Room::guest(7), request);
		});
	};
	CHECK(test::done(ask()).value.size() == 2);
	std::promise<void> go;
	REQUIRE(house.home.post([went = go.get_future().share()](Server&) { went.wait(); }));
	CHECK(test::refused(ask()).kind == RefusalKind::Limit);
	CHECK_FALSE(house.home.settle(std::chrono::milliseconds(10)));
	go.set_value();
	CHECK(house.home.settle(affresco::test::patience));
	CHECK(test::done(ask()).value.size() == 2);
}

TEST_CASE("home: too many jobs are refused, and those that were taken are done before it ends") {
	std::atomic<int> done{0};
	int taken = 0;
	{
		House house({.jobs = 4});
		std::promise<void> begun;
		std::promise<void> go;
		REQUIRE(house.home.post([&begun, went = go.get_future().share()](Server&) {
			begun.set_value();
			went.wait();
		}));
		begun.get_future().wait(); // the thread has taken it: what follows waits
		for(int i = 0; i < 10; ++i) taken += house.home.post([&](Server&) { ++done; }) ? 1 : 0;
		CHECK(taken == 4);
		go.set_value();
	}
	CHECK(done == taken);
}

TEST_CASE("home: callers take turns, and one who asks without end waits behind themselves") {
	House house({.jobs = 8, .jobsEach = 6});
	std::promise<void> begun;
	std::promise<void> go;
	REQUIRE(house.home.post([&begun, went = go.get_future().share()](Server&) {
		begun.set_value();
		went.wait();
	}));
	begun.get_future().wait();
	std::string order; // the home's thread only, until it has settled
	int taken = 0;
	for(int i = 0; i < 20; ++i) taken += house.home.post([&order](Server&) { order += 'a'; }, "a") ? 1 : 0;
	CHECK(taken == 6);
	for(const char* who : {"b", "c", "d"}) // also once as many wait as may
		CHECK(house.home.post([&order, who](Server&) { order += who; }, who));
	CHECK_FALSE(house.home.post([](Server&) {}, "b"));
	go.set_value();
	REQUIRE(house.home.settle(affresco::test::patience));
	CHECK(order == "abcdaaaaa");
}

TEST_CASE("home: whoever took more than their part of the time is refused for a while, and nobody else is") {
	House house({.atOnce = std::chrono::milliseconds(20), .part = 2});
	const auto slow = [](Server&) { std::this_thread::sleep_for(std::chrono::milliseconds(200)); };
	REQUIRE(house.home.post(slow, "a"));
	REQUIRE(house.home.settle(affresco::test::patience));
	CHECK_FALSE(house.home.post([](Server&) {}, "a"));
	CHECK(house.home.post([](Server&) {}, "b"));
	CHECK(house.home.post([](Server&) {}));
	CHECK(affresco::test::until([&] { return house.home.post([](Server&) {}, "a"); }));
}

TEST_CASE("home: it says whether it is awake without waiting for it") {
	House house({.pulse = std::chrono::milliseconds(10)});
	CHECK(affresco::test::until([&] { return house.home.awake(std::chrono::seconds(5)); }));
	std::promise<void> begun;
	std::promise<void> go;
	REQUIRE(house.home.post([&begun, went = go.get_future().share()](Server&) {
		begun.set_value();
		went.wait();
	}));
	begun.get_future().wait();
	std::this_thread::sleep_for(std::chrono::milliseconds(60));
	CHECK_FALSE(house.home.awake(std::chrono::milliseconds(50)));
	go.set_value();
	CHECK(affresco::test::until([&] { return house.home.awake(std::chrono::milliseconds(50)); }));
}

TEST_CASE("home: an answer is said before what the call caused, and calls in their order") {
	House house;
	std::string said; // the thread that says things only, until it has settled
	for(const char call : {'a', 'b'})
		REQUIRE(house.home.post([&house, &said, call](Server&) {
			house.home.say([&said, call] { said += call; });
			house.home.answer([&said, call] { said += static_cast<char>(call - 'a' + 'A'); });
		}));
	REQUIRE(house.home.settle(affresco::test::patience));
	CHECK(said == "AaBb");
}

TEST_CASE("home: a server that can't be made is said to whoever makes it") {
	CHECK_THROWS_WITH_AS(Home([]() -> std::unique_ptr<Server> { throw std::runtime_error("no store"); }), "no store",
	                     std::runtime_error);
}

} // namespace affresco::server

namespace affresco::serving {

TEST_CASE("serving: calls are recorded beside the records, and a file that can't hold them stops nothing") {
	CHECK(callsFile("data/osteria.sqlite") == std::filesystem::path("data/osteria.calls.sqlite"));
	const std::filesystem::path folder =
	    std::filesystem::temp_directory_path() / ("affresco-serving-" + std::to_string(std::random_device()()));
	std::filesystem::create_directories(folder);
	std::ofstream(callsFile(folder / "osteria.sqlite")) << std::string(5000, 'x');
	const ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
	Options options;
	options.infrastructure = laptop(folder, *app.program);
	options.infrastructure.store = folder / "osteria.sqlite";
	options.infrastructure.listen = "127.0.0.1:0";
	options.lines = false;
	{
		Serving serving(app, std::move(options));
		CHECK(serving.port() != 0);
		CHECK(serving.home().settle(std::chrono::seconds(10)));
	}
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
}

TEST_CASE("serving: a secret that is missing is named, and one that others may read is refused") {
	const std::filesystem::path folder =
	    std::filesystem::temp_directory_path() / ("affresco-serving-" + std::to_string(std::random_device()()));
	std::filesystem::create_directories(folder);
	const ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
	const auto start = [&](Infrastructure infrastructure) {
		infrastructure.store = folder / "osteria.sqlite";
		infrastructure.listen = "127.0.0.1:0";
		Options options;
		options.infrastructure = std::move(infrastructure);
		options.lines = false;
		const Serving serving(app, std::move(options));
		return serving.port() != 0;
	};
	Infrastructure strict = laptop(folder, *app.program);
	CHECK(start(strict)); // a laptop starts without
	strict.everySecret = true;
	CHECK_THROWS_WITH_AS(start(strict), doctest::Contains("paymentsKey"), std::runtime_error);

	const std::filesystem::path secrets = folder / ".secrets.lisp";
	std::ofstream(secrets) << "{:paymentsKey \"a value\"}\n";
#ifndef _WIN32
	std::filesystem::permissions(secrets, std::filesystem::perms(0644));
	CHECK_THROWS_WITH_AS(static_cast<void>(laptop(folder, *app.program)), doctest::Contains("others"),
	                     std::runtime_error);
	std::filesystem::permissions(secrets, std::filesystem::perms(0600));
#endif
	strict = laptop(folder, *app.program);
	strict.everySecret = true;
	CHECK(start(strict));
	std::ofstream(secrets) << "{:paymentsKey \"a value\" ";
	try {
		(void)laptop(folder, *app.program);
		FAIL("a file that can't be read was taken");
	} catch(const std::runtime_error& error) {
		CHECK_FALSE(std::string(error.what()).contains("a value"));
	}
	std::error_code ignored;
	std::filesystem::remove_all(folder, ignored);
}

} // namespace affresco::serving
