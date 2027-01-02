/// @file
/// The messages units leave (data/Delivery.hpp), as several processes share them, and when a job is due.

#include "../Stores.hpp"

#include <affresco/data/Delivery.hpp>
#include <affresco/server/Schedule.hpp>

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace affresco;
using namespace affresco::data;

namespace {

/// Leaves messages of a queue in a unit of their own. @param store The store. @param messages Each one's id and order.
void leave(Store& store, const std::vector<std::pair<std::string, std::string>>& messages) {
	std::vector<Message> left;
	for(const auto& [id, order] : messages) {
		Message message;
		message.kind = "queue";
		message.name = "q";
		message.id = id;
		message.order = order;
		message.body = {{"n", id}};
		left.push_back(std::move(message));
	}
	Unit unit(store);
	unit.commit({.command = "x"}, left);
}

/// Takes the next message for ten ms. @param store The store. @param now The time. @param holder Who.
/// @return It.
std::optional<Message> next(Store& store, std::int64_t now, const std::string& holder) {
	return take(store, {.kinds = {"queue"}, .except = {"unread"}, .now = now, .until = now + 10, .holder = holder});
}

/// What must be there. @param maybe It. @return It.
template <class Value> Value got(std::optional<Value> maybe) {
	REQUIRE(maybe.has_value());
	return std::move(maybe).value_or(Value{});
}

} // namespace

TEST_CASE("a message is one process's until its lease runs out") {
	Store store = places::openStore();
	leave(store, {{"a", ""}, {"b", ""}});
	const Message first = got(next(store, 0, "p1"));
	CHECK(first.id == "a");
	CHECK(first.body == json{{"n", "a"}});
	CHECK(got(next(store, 0, "p2")).id == "b");
	CHECK_FALSE(next(store, 5, "p3"));
	CHECK(nextDue(store, {.kinds = {"queue"}, .except = {}, .holder = {}}) == 10);
	CHECK(hold(store, first, 100));
	CHECK(got(next(store, 10, "p3")).id == "b"); // p2 is dead
	CHECK_FALSE(next(store, 11, "p4"));
	const Message again = got(next(store, 100, "p5"));
	CHECK(again.id == "a");
	CHECK_FALSE(hold(store, first, 200)); // p1 finds out that it lost it
	CHECK_FALSE(delivered(store, first));
	CHECK_FALSE(postpone(store, first, "late", 0));
	CHECK_FALSE(giveUp(store, first, "late"));
	CHECK_FALSE(keepStep(store, first, "s", 1));
	CHECK(stepsOf(store, "a").empty());
	CHECK(delivered(store, again));
	CHECK(lengthOf(store, "q").messages == 1);
}

TEST_CASE("messages of one order go one after another, and others pass them") {
	Store store = places::openStore();
	leave(store, {{"a", "7"}, {"b", "7"}, {"c", "8"}});
	const Message first = got(next(store, 0, "p1"));
	CHECK(got(next(store, 0, "p2")).id == "c");
	CHECK_FALSE(next(store, 0, "p3"));
	CHECK(postpone(store, first, "It is down.", 500));
	CHECK_FALSE(next(store, 5, "p3")); // b still waits for a
	const Message again = got(next(store, 500, "p3"));
	CHECK(again.tries == 1);
	CHECK(again.error == "It is down.");
	CHECK(got(next(store, 500, "p4")).id == "c"); // p2's lease is long over
	CHECK(giveUp(store, again, "It is still down."));
	CHECK(got(next(store, 501, "p5")).id == "b"); // once a is set aside
	const Message aside = setAside(store, 10).front();
	CHECK(aside.error == "It is still down.");
	CHECK(aside.tries == 2);
	CHECK(sendAgain(store, aside.sequence, 600));
	CHECK_FALSE(sendAgain(store, aside.sequence, 600));
	CHECK(setAside(store, 10).empty());
	CHECK(got(next(store, 600, "p6")).tries == 0);
}

TEST_CASE("the same body again is dropped for as long as a queue asks") {
	Store store = places::openStore();
	const auto send = [&](std::int64_t time, int body) {
		Message message;
		message.kind = "queue";
		message.name = "q";
		message.body = body;
		message.time = time;
		message.dedupe = 100;
		Unit unit(store);
		unit.commit({}, {message});
	};
	send(0, 1);
	send(50, 1);
	send(60, 2);
	CHECK(lengthOf(store, "q").messages == 2);
	send(100, 1);
	CHECK(lengthOf(store, "q").messages == 3);
	CHECK(lengthOf(store, "q").oldest == 0);
}

TEST_CASE("an event goes to each of its listeners, and a workflow's steps go with it") {
	Store store = places::openStore();
	leave(store, {{"e", ""}});
	CHECK(fanOut(store, got(next(store, 0, "p")), {"one", "two"}, "7"));
	const std::vector<Message> heard = waiting(store, 0, 10);
	REQUIRE(heard.size() == 2);
	CHECK(heard[1].kind == "heard");
	CHECK(heard[1].name == "two");
	CHECK(heard[1].id == "e");
	CHECK(heard[1].order == "7");

	leave(store, {{"w", ""}});
	const Message work = got(next(store, 0, "p"));
	CHECK(keepStep(store, work, "one", nullptr));
	CHECK(keepStep(store, work, "two", {{"id", "x"}}));
	CHECK(keepStep(store, work, "two", "another answer")); // the first one stays
	REQUIRE(stepsOf(store, "w").size() == 2);
	CHECK(stepsOf(store, "w")[1].result == json{{"id", "x"}});
	CHECK(dropStep(store, work, "two"));
	CHECK(turnBack(store, work, "It was refused."));
	const Message back = got(next(store, 0, "p2"));
	CHECK(back.back == "It was refused.");
	CHECK(delivered(store, back));
	CHECK(stepsOf(store, "w").empty());
}

TEST_CASE("a due time is seen to once") {
	Store store = places::openStore();
	Message message;
	message.kind = "job";
	message.name = "close";
	CHECK_FALSE(lastDue(store, "close"));
	CHECK(fire(store, "close", 100, nullptr));
	CHECK_FALSE(fire(store, "close", 100, &message));
	CHECK(fire(store, "close", 200, &message));
	CHECK_FALSE(fire(store, "close", 200, &message));
	CHECK_FALSE(fire(store, "close", 150, &message));
	CHECK(waiting(store, 0, 10).size() == 1);
	CHECK(lastDue(store, "close") == 200);
}

TEST_CASE("a job is due by the wall of its zone, also as the clocks change") {
	using namespace affresco::server;
	const std::int64_t hour = 3600000;
	Definition job;
	job.options = {{"at", "02:30"}, {"zone", "Europe/Rome"}};
	const Schedule night = got(scheduleOf(job));
	const std::int64_t winter = 1800041400000; // 2027-01-15T19:30:00Z
	CHECK(dueBefore(night, winter) == winter - 18 * hour);
	CHECK(dueAfter(night, winter) == winter + 6 * hour);
	const std::int64_t forward = 1806195600000; // 2027-03-28T01:00:00Z: 02:00 in winter time becomes 03:00
	CHECK(dueAfter(night, forward - 12 * hour) == forward + hour / 2);
	CHECK(dueAfter(night, forward + hour) == forward + 23 * hour + hour / 2);
	const std::int64_t backward = 1824944400000; // 2027-10-31T01:00:00Z: 03:00 in summer time becomes 02:00
	CHECK(dueAfter(night, backward - 12 * hour) == backward - hour / 2);
	CHECK(dueAfter(night, backward - hour / 2) == backward + 24 * hour + hour / 2);
	CHECK(dueBefore(night, backward + hour) == backward - hour / 2);

	job.options = {{"every", "5m"}};
	const Schedule often = got(scheduleOf(job));
	CHECK(dueBefore(often, 300001) == 300000);
	CHECK(dueAfter(often, 300000) == 600000);
	for(const char* wrong : {"3:00", "24:00", "03:60", "0a:00", ""}) {
		job.options = {{"at", wrong}};
		CHECK_FALSE(scheduleOf(job));
	}
	CHECK(durationOf("30d") == std::int64_t{30} * 24 * hour);
	for(const char* wrong : {"", "m", "0m", "-5m", "5", "5 m", "99999999d", "5w"}) CHECK_FALSE(durationOf(wrong));
}
