/// @file
/// What an app open on several devices is built on: the places that differ between two states, the log of what changed,
/// long messages in parts, the "devices" section, the records' second store, and a repository that follows another.

#include "devices/ChangeLog.hpp"
#include "devices/Messages.hpp"
#include "devices/Places.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/format/Devices.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/vcs/Repository.hpp>

#include "Helpers.hpp"

#include <doctest/doctest.h>

using namespace affresco::devices;
using affresco::json;

namespace {

/// What differs between two values, as a message.
/// @param before One.
/// @param after The other.
/// @return It.
json changesOf(const json& before, const json& after) {
	std::vector<PlaceChange> changes;
	addChanges(&before, &after, "", changes);
	return toMessage(changes);
}

/// A document with a state, and sections.
/// @param sections They.
/// @return It.
json document(const json& sections) {
	json value = json::parse(
	    R"({ "format": "affrescoui-screen", "version": 2, "state": { "a": 1, "b": { "c": 1, "d": 2 } }, "root": { "type": "panel" } })");
	value.update(sections);
	return value;
}

} // namespace

TEST_CASE("devices, places: the smallest places that differ") {
	CHECK(changesOf({{"a", 1}, {"b", {{"c", 1}, {"d", 2}}}}, {{"a", 1}, {"b", {{"c", 1}, {"d", 3}}}}) ==
	      json::parse(R"([["/b/d", 3]])"));
	CHECK(changesOf({{"a", 1}}, {{"b", 1}}) == json::parse(R"([["/b", 1], ["/a"]])"));
	CHECK(changesOf({{"l", {1, 2, 3}}}, {{"l", {1, 5, 3}}}) == json::parse(R"([["/l/1", 5]])"));
	CHECK(changesOf({{"l", {1, 2, 3}}}, {{"l", {1, 2}}}) == json::parse(R"([["/l", [1, 2]]])"));
	CHECK(changesOf({{"a/b~", 1}}, {{"a/b~", 2}}) == json::parse(R"([["/a~1b~0", 2]])"));
}

TEST_CASE("devices, places: changes put one after the other give the same value") {
	const json before = json::parse(R"({"x": {"y": [1, {"z": 2}]}, "gone": 1, "n": null})");
	const json after = json::parse(R"({"x": {"y": [1, {"z": [3]}]}, "new": {"deep": true}, "n": 0})");
	const auto changes = changesIn(changesOf(before, after), 100);
	REQUIRE(changes.has_value());
	json value = before;
	for(const PlaceChange& change : changes.value_or(std::vector<PlaceChange>())) CHECK(put(value, change));
	CHECK(changesOf(value, after).empty()); // the same members, in any order
	CHECK_FALSE(put(value, {"/n/inside", 1}));
	CHECK_FALSE(put(value, {"/x/y/9", 1}));
	CHECK(conflictPlace(after, "/x/y/1/z") == "/x/y");
	for(const char* bad : {"5", "{}", "[5]", R"([["a", 1]])", R"([["/a", 1, 2]])", R"([["/a~2", 1]])", "[[]]"})
		CHECK_FALSE(changesIn(json::parse(bad), 100).has_value());
	CHECK_FALSE(changesIn(json::parse(R"([["/a", 1], ["/b", 1]])"), 1).has_value());
}

TEST_CASE("devices, log: who changed what since when") {
	ChangeLog log;
	const std::uint64_t first = log.begin();
	log.note("/a/b", "/a", "");
	log.begin();
	log.note("/a/c", "/a", "phone");
	CHECK(log.changedByOthers("/a", 0, "phone"));
	CHECK_FALSE(log.changedByOthers("/a", first, "phone"));
	CHECK(log.changedByOthers("/a/c/x", first, "tablet"));
	CHECK_FALSE(log.changedByOthers("/ab", 0, "tablet"));
	CHECK(log.placesSince(0, "phone") == std::vector<std::string>{"/a/b"});
	log.begin();
	log.note("/a", "/a", "");
	CHECK(log.placesSince(0, "phone") == std::vector<std::string>{"/a"});

	log.begin();
	for(std::size_t i = 0; i <= ChangeLog::maxPlaces; ++i) log.note("/a/x" + std::to_string(i), "/a", "phone");
	CHECK(log.placesSince(0, "phone") == std::vector<std::string>{"/a"}); // too many: the root, by no one device
	CHECK(log.changedByOthers("/a/b", 0, "phone"));
	for(std::size_t i = 0; i <= ChangeLog::maxRecords; ++i) log.note(RecordKey("notes", std::to_string(i)), "");
	CHECK(log.collectionsSince(0) == std::vector<std::string>{"notes"});
	CHECK(log.recordsSince(0).empty());
}

TEST_CASE("devices, messages: a long one goes in parts, no character split") {
	affresco::test::MemoryChannel channel;
	std::string text;
	while(text.size() < FlowLimits::partBytes * 2) text += "caf\u00e9 \u4e16\u754c ";
	const json message = {{"type", "x"}, {"text", text}};
	sendMessage(channel, message);
	CHECK(channel.sent.size() > 2);
	Assembler whole(HomeLimits::messageBytes);
	std::optional<json> joined;
	for(const json& part : channel.sent) {
		CHECK_FALSE(joined.has_value());
		joined = whole.take(part.dump());
	}
	CHECK(joined.value_or(json()) == message);
	Assembler shortest(100);
	CHECK_THROWS_AS(static_cast<void>(shortest.take(channel.sent[0].dump())), affresco::DocumentError);
}

TEST_CASE("devices, section: persist places, less a device's own, and those it adds") {
	using affresco::format::sharedPlaces;
	const auto places = [](const char* sections) { return sharedPlaces(document(json::parse(sections))); };
	CHECK(places("{}").empty());
	CHECK(places(R"({"persist": ["state.a", "state.b.c"]})") == std::vector<std::string>{"/a", "/b/c"});
	CHECK(places(R"({"persist": ["state.a", "state.b.c"], "devices": {"own": ["state.a"], "shared": ["state.b"]}})") ==
	      std::vector<std::string>{"/b"});
}

TEST_CASE("devices, section: the same in both notations") {
	using affresco::notation::Notation;
	const json section = json::parse(R"({"devices": {"own": ["state.a"], "shared": ["state.b"]}})");
	const std::string lisp = affresco::notation::write(document(section), Notation::Lisp);
	CHECK(lisp.contains(":devices {"));
	const json back = affresco::notation::read(lisp, Notation::Lisp);
	CHECK(back["devices"] == section["devices"]);
	CHECK(affresco::format::sharedPlaces(back) == std::vector<std::string>{"/b"});
}

TEST_CASE("devices, section: what is refused") {
	const affresco::format::Rules rules;
	const auto refused = [&](const char* sections) {
		try {
			rules.validate(document(json::parse(sections)));
		} catch(const affresco::DocumentError& error) {
			return std::string(error.what());
		}
		return std::string();
	};
	CHECK(refused(R"({"devices": {"own": ["state.a"], "shared": ["state.b"]}})").empty());
	CHECK(refused(R"({"persist": ["state.a"], "devices": {"own": ["state.a"]}})").empty());
	CHECK(refused(R"({"devices": []})").contains("devices"));
	CHECK(refused(R"({"devices": {"mine": []}})").contains("mine"));
	CHECK(refused(R"({"devices": {"numbered": ["tickets"]}})").empty());
	CHECK(refused(R"({"devices": {"numbered": ["tickets", 1]}})").contains("devices.numbered[1]"));
	CHECK(refused(R"({"devices": {"own": ["a"]}})").contains("devices.own[0]"));
	CHECK(refused(R"({"devices": {"own": "state.a"}})").contains("devices.own"));
	CHECK(refused(R"({"persist": ["state.b"], "devices": {"own": ["state.b.c"]}})").contains("devices.own[0]"));
}

TEST_CASE("devices, records: a second store holds them as the first does") {
	const json models = json::parse(R"({"notes": {"version": 1, "fields": {"title": {"type": "string"}}}})");
	affresco::data::Store home;
	affresco::data::Store device;
	std::int64_t now = 1000;
	home.setClock([&now] { return now++; });
	home.follow(models, "file");
	device.follow(models, "file");
	device.setIdPrefix("d-");
	home.insert("notes", {{"title", "a"}}, "app");
	home.insert("notes", {{"title", "b"}}, "app");
	CHECK(device.insert("notes", {{"title", "x"}}, "app").id == "d-1");
	device.replicate("notes", home.placedAfter("notes", 0, 10), {}, true);
	const auto same = [&] {
		const auto one = home.placedAfter("notes", 0, 10);
		const auto other = device.placedAfter("notes", 0, 10);
		REQUIRE(one.size() == other.size());
		for(std::size_t i = 0; i < one.size(); ++i) {
			CHECK(one[i].sequence == other[i].sequence);
			CHECK(one[i].record.toJson() == other[i].record.toJson());
		}
	};
	same();
	const std::uint64_t since = home.changes();
	const auto writtenAfter = [&home](std::uint64_t from) {
		const auto written = home.writtenSince(from);
		return written ? std::optional(written->size()) : std::nullopt;
	};
	CHECK(writtenAfter(since) == 0U);
	home.update("notes", "1", {{"title", "c"}}, "app");
	home.remove("notes", "2", "app");
	CHECK(writtenAfter(since) == 2U);
	const std::uint64_t before = home.changes();
	home.insert("notes", {{"id", "3"}, {"title", "new"}}, "app");
	home.update("notes", "3", {{"title", "newer"}}, "app");
	home.update("notes", "1", {{"title", "d"}}, "app");
	const auto written = home.writtenSince(before);
	if(!written) FAIL("few writes are told one by one");
	else
		for(const affresco::data::WrittenRecord& one : *written) CHECK(one.made == (one.id == "3"));
	home.remove("notes", "3", "app");
	const std::optional<affresco::data::PlacedRecord> placed = home.placed("notes", "1");
	if(!placed) FAIL("the record is there");
	else device.replicate("notes", {*placed}, {"2"});
	same();
	CHECK_FALSE(writtenAfter(since + 100).has_value());
	const bool undone = device.canUndo(); // a copy isn't something the person did
	device.replicate("notes", home.placedAfter("notes", 0, 10), {}, true);
	CHECK(device.canUndo() == undone);
}

TEST_CASE("devices, versions: a repository that follows another moves only with it") {
	const affresco::format::Rules rules;
	affresco::vcs::Repository repository(
	    rules, document(json::parse(R"json({"permissions": {"allow": ["studio"], "deny": ["*(/root)"]}})json")));
	std::vector<json> forwarded;
	repository.follow(
	    [&](const json& revision) {
		    forwarded.push_back(revision);
		    return affresco::RevisionResult{affresco::RevisionStatus::Proposed, 0, {}, 0, {}};
	    },
	    json());
	const json revision = {
	    {"author", "studio"}, {"message", "m"}, {"patch", {{{"op", "add"}, {"path", "/root/text"}, {"value", "x"}}}}};
	CHECK(repository.submit(revision).status == affresco::RevisionStatus::Proposed);
	CHECK(repository.propose(revision).status == affresco::RevisionStatus::Proposed);
	CHECK_FALSE(repository.commit(revision).has_value());
	CHECK(forwarded.size() == 3);
	CHECK(repository.head().number == 0);
	json landed = revision;
	landed["patch"] = json::parse(R"([{"op": "add", "path": "/root/id", "value": "r"}])");
	CHECK_FALSE(repository.commitFollowed(landed, json()).has_value()); // judged where it landed: no rule asks again
	CHECK(repository.head().number == 1);
	landed["patch"] = json::parse(R"([{"op": "remove", "path": "/root/nowhere"}])");
	CHECK(repository.commitFollowed(landed, json()).has_value()); // but it is still a document
	CHECK(repository.head().number == 1);
}
