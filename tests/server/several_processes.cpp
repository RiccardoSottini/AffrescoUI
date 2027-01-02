/// @file
/// Several processes on one store (data/Processes.hpp, RFC 0009 sections 10.6 and 12.3): who may begin beside whom,
/// what each hears of the others, and what becomes of the work of one that died.

#include "Osteria.hpp"

#include <affresco/data/Processes.hpp>

#include <string>
#include <utility>

using namespace affresco;
using namespace affresco::data;
using affresco::places::Place;

namespace {

/// Models of dishes. @param version The version. @param more More fields. @return They.
json dishes(int version, const json& more = json::object()) {
	json fields = {{"name", {{"type", "string"}, {"required", true}}}};
	fields.update(more);
	return {{"dishes", {{"version", version}, {"fields", fields}}}};
}
/// What was added: a field an older program doesn't know.
json added() { return {{"left", {{"type", "integer"}, {"default", 0}}}}; }

/// The same dishes, with the name called something else.
json renamed() {
	return {
	    {"dishes",
		 {{"version", 2},
		  {"fields", {{"title", {{"type", "string"}, {"required", true}}}}},
		  {"migrations",
		   json::array({{{"from", 1}, {"to", 2}, {"steps", json::array({{{"rename", "name"}, {"to", "title"}}})}}})}}}};
}

/// A process. @param id Its id. @param models Its models. @param until Its lease. @return It.
SharedProcess process(const std::string& id, json models, std::int64_t until = 100) {
	return {.id = id, .name = "web", .commit = "c-" + id, .models = std::move(models), .since = 1, .until = until};
}

/// One that has come: its store, and its models followed as it was told.
struct Came {
	/// Comes. @param place The records. @param process Which. @param now The time.
	Came(const Place& place, const SharedProcess& process, std::int64_t now = 10)
	    : store(place.open()), arrived(arrive(store, process, now)) {
		if(arrived.how != Arrival::Follows && arrived.how != Arrival::ReadsThrough) return;
		readThrough(store, arrived.how == Arrival::ReadsThrough);
		if(store.differs(process.models)) (void)store.follow(process.models, "server");
	}
	/// Writes a dish in a unit. @param fields It. @return The unit.
	std::uint64_t write(const json& fields) {
		Unit unit(store);
		(void)store.insert("dishes", fields, "test");
		return unit.commit({.command = "addDish"}, {});
	}
	/// A dish as it has it. @param id Its id. @return Its fields, or null.
	json dish(const std::string& id) const {
		const auto found = store.get("dishes", id);
		return found ? found->fields : json();
	}
	Store store;     ///< Its store.
	Arrived arrived; ///< What it was told.
};

/// Whether the store is one that several programs can have open at once. @return true if so.
bool isShared() {
	if(!places::postgresAddress().empty()) return true;
	MESSAGE("not asked: a SQLite file is one program's");
	return false;
}

} // namespace

TEST_CASE("processes: a program that adds to the models begins beside the older one, and both write") {
	if(!isShared()) return;
	const Place place;
	Came old(place, process("a", dishes(1)));
	REQUIRE(old.arrived.how == Arrival::Follows);
	(void)old.write({{"id", "soup"}, {"name", "Soup"}});
	Came next(place, process("b", dishes(2, added())));
	REQUIRE(next.arrived.how == Arrival::Follows);
	CHECK(next.arrived.others.size() == 1);
	CHECK(next.dish("soup")["left"] == 0);

	(void)old.write({{"id", "bread"}, {"name", "Bread"}}); // it knows nothing of what was added
	CHECK(next.dish("bread")["left"] == 0);
	(void)next.store.update("dishes", "soup", {{"left", 3}}, "test");
	{
		Unit unit(old.store);
		(void)old.store.update("dishes", "soup", {{"name", "Broth"}}, "test");
		(void)unit.commit({.command = "rename"}, {});
	}
	CHECK(next.dish("soup") == json{{"name", "Broth"}, {"left", 3}});
	CHECK(old.dish("soup") == json{{"name", "Broth"}});
}

TEST_CASE("processes: an older program that starts again beside a newer one leaves the records as they are") {
	if(!isShared()) return;
	const Place place;
	Came next(place, process("b", dishes(2, added())));
	(void)next.write({{"id", "soup"}, {"name", "Soup"}, {"left", 3}});
	Came old(place, process("a", dishes(1)));
	REQUIRE(old.arrived.how == Arrival::ReadsThrough);
	(void)old.write({{"id", "bread"}, {"name", "Bread"}});
	CHECK(next.dish("soup")["left"] == 3);
	CHECK(next.dish("bread")["left"] == 0);

	// Alone, it is the release taken back: the records go back with it
	leave(next.store, "b");
	leave(old.store, "a");
	const Came alone(place, process("c", dishes(1)));
	REQUIRE(alone.arrived.how == Arrival::Follows);
	CHECK(alone.dish("soup") == json{{"name", "Soup"}});
}

TEST_CASE(
    "processes: a program that breaks the records waits until the older ones are gone, and they can't come back") {
	if(!isShared()) return;
	const Place place;
	Came old(place, process("a", dishes(1)));
	(void)old.write({{"id", "soup"}, {"name", "Soup"}});
	const Came early(place, process("b", renamed()));
	CHECK(early.arrived.how == Arrival::Waits);
	CHECK(early.arrived.why.contains("web (program c-a) can't read"));
	const Came again(place, process("a2", dishes(1))); // one that waits keeps nobody out
	CHECK(again.arrived.how == Arrival::Follows);

	leave(old.store, "a");
	leave(old.store, "a2");
	const Came next(place, process("b", renamed()));
	REQUIRE(next.arrived.how == Arrival::Follows);
	CHECK(next.dish("soup")["title"] == "Soup");
	const Came late(place, process("c", dishes(1)));
	CHECK(late.arrived.how == Arrival::Refused);
	CHECK(late.arrived.why.contains("in a way this program can't read"));

	// One that hung meanwhile, and goes on as if nothing had happened
	CHECK_THROWS_WITH_AS(old.write({{"id", "bread"}, {"name", "Bread"}}),
	                     "data: a newer program has changed the records: this one has to end", DataError);
}

TEST_CASE("processes: each hears what the others wrote and published, in order") {
	const Place place;
	Came one(place, process("a", dishes(1)));
	Came other(place, process("b", dishes(1)));
	HeardTo heard = heardNow(other.store);
	CHECK(newsSince(other.store, heard).written.empty());
	const std::uint64_t first = one.write({{"id", "soup"}, {"name", "Soup"}});
	publish(one.store, {.name = "soldOut", .body = {{"dish", "soup"}}}, 20);
	const std::uint64_t second = other.write({{"id", "bread"}, {"name", "Bread"}});
	const News news = newsSince(other.store, heard);
	REQUIRE(news.written.size() == 2);
	CHECK(news.written[0].version == first);
	CHECK(news.written[0].id == "soup");
	CHECK(news.written[0].before.is_null());
	CHECK(news.written[0].after["name"] == "Soup");
	REQUIRE(news.events.size() == 1);
	CHECK(news.events[0].name == "soldOut");
	CHECK(news.events[0].body == json{{"dish", "soup"}});
	CHECK(heard.version == second);
	CHECK(newsSince(other.store, heard).events.empty());
	if(!places::postgresAddress().empty()) {
		CHECK_FALSE(wroteItself(other.store, first));
		CHECK(wroteItself(other.store, second));
	}

	publish(one.store, {.name = "soldOut", .body = {}}, 20 + publishedKeepMs + 1); // the first is too old to be heard
	HeardTo start;
	CHECK(newsSince(other.store, start).events.size() == 1);

	for(std::size_t i = 0; i <= toldAtOnce; ++i) (void)one.write({{"name", "Dish"}});
	const News many = newsSince(other.store, heard);
	CHECK(many.tooMany);
	CHECK(many.written.empty());
}

TEST_CASE("processes: what a dead one had taken is free, and what a live one has isn't") {
	const Place place;
	Came dead(place, process("dead", dishes(1), 100));
	Came alive(place, process("alive", dishes(1), 1000));
	{
		Unit unit(alive.store);
		(void)unit.commit({.command = "x"},
		                  {{.kind = "queue", .name = "q", .id = "1"}, {.kind = "queue", .name = "q", .id = "2"}});
	}
	const Claim claim{.kinds = {"queue"}, .now = 50, .until = 50'000, .holder = holderOf("dead", "x")};
	const Message held = take(dead.store, claim).value_or(Message{});
	REQUIRE(!held.id.empty());
	Claim mine = claim;
	mine.holder = holderOf("alive", "y");
	const Message kept = take(alive.store, mine).value_or(Message{});
	REQUIRE(!kept.id.empty());
	mine.now = 200;
	CHECK_FALSE(take(alive.store, mine));
	CHECK(renew(alive.store, "alive", 200, 2000)); // the other's lease ran out at 100
	CHECK(processesOf(alive.store, 200).size() == 1);
	mine.holder = holderOf("alive", "z");
	const Message freed = take(alive.store, mine).value_or(Message{});
	REQUIRE(!freed.id.empty());
	CHECK(freed.id == held.id);
	CHECK_FALSE(delivered(dead.store, held)); // it finds out, if it only hung
	CHECK_FALSE(renew(dead.store, "dead", 200, 2000));
	CHECK(delivered(alive.store, kept));

	leave(alive.store, "alive");
	const Came next(place, process("next", dishes(1), 1000), 300); // the only one there: whoever held it is gone
	CHECK(waiting(alive.store, 300, 10).front().holder.empty());
}
