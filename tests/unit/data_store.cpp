/// @file
/// The data module's store: a bad record never gets in, the journal undoes and redoes, queries select, sort
/// and count, and live queries tell when their results change; CSV rows import with their failures reported.

#include "../Stores.hpp"
#include "HistoryFiles.hpp"

#include <affresco/data/Csv.hpp>
#include <affresco/data/Store.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using affresco::json;
using affresco::data::DataError;
using affresco::data::LiveQuery;
using affresco::data::Store;

namespace {

/// A field of a stored record, or null if there is no such record.
/// @param store The store.
/// @param collection The collection.
/// @param id The record.
/// @param field The field.
/// @return Its value.
json fieldOf(const affresco::data::Store& store, const std::string& collection, const std::string& id,
             const std::string& field) {
	const std::optional<affresco::data::Record> record = store.get(collection, id);
	return record ? record->fields.value(field, json()) : json();
}

/// Generated test models: notes with tags and a folder they refer to.
const json& models() {
	static const json value = json::parse(R"json({
	"folders": { "version": 1, "fields": { "name": { "type": "string", "required": true, "unique": true } },
		"seed": [{ "id": "inbox", "name": "Inbox" }, { "id": "work", "name": "Work" }] },
	"notes": { "version": 1, "fields": {
		"title": { "type": "string", "required": true, "maxLength": 40 },
		"stars": { "type": "integer", "minimum": 0, "maximum": 5, "default": 0 },
		"kind": { "type": "enum", "values": ["idea", "task"] },
		"done": { "type": "boolean" },
		"due": { "type": "date" },
		"tags": { "type": "list", "of": { "type": "string" }, "maxItems": 4 },
		"folder": { "type": "reference", "to": "folders" },
		"meta": { "type": "object", "fields": { "color": { "type": "string" } } }
	} }
})json");
	return value;
}

/// A store following the test models, in memory, on a clock that counts.
/// @param store The store.
void follow(Store& store) {
	static std::int64_t now = 1000;
	store.setClock([] { return now += 10; });
	(void)store.follow(models(), "test");
}

/// The error code of what a call throws.
/// @param call The call.
/// @return The code, or "" if it throws nothing.
template <typename Call> std::string codeOf(Call call) {
	try {
		call();
	} catch(const DataError& error) {
		return error.code();
	}
	return "";
}

} // namespace

TEST_CASE("data: a new collection starts with its seed, once") {
	Store store = affresco::places::openStore();
	follow(store);
	CHECK(store.size("folders") == 2);
	CHECK(fieldOf(store, "folders", "inbox", "name") == "Inbox");
	(void)store.follow(models(), "test"); // the same models again: nothing new
	CHECK(store.size("folders") == 2);
}

TEST_CASE("data: validation refuses bad records, and nothing gets in") {
	Store store = affresco::places::openStore();
	follow(store);
	CHECK(codeOf([&] { (void)store.insert("notes", {{"stars", 2}}, "app"); }) == "invalid");                 // required
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", 7}}, "app"); }) == "invalid");                 // type
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"stars", 9}}, "app"); }) == "invalid"); // bound
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"kind", "x"}}, "app"); }) == "invalid"); // enum
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"due", "2026-02-30"}}, "app"); }) == "invalid");
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"colour", 1}}, "app"); }) == "invalid");
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"tags", {1}}}, "app"); }) == "invalid");
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"meta", {{"size", 1}}}}, "app"); }) == "invalid");
	CHECK(codeOf([&] { (void)store.insert("notes", {{"title", "a"}, {"folder", "nowhere"}}, "app"); }) == "reference");
	CHECK(codeOf([&] { (void)store.insert("folders", {{"name", "Inbox"}}, "app"); }) == "unique");
	CHECK(codeOf([&] { (void)store.insert("songs", {{"title", "a"}}, "app"); }) == "model");
	CHECK(store.size("notes") == 0);

	const auto note = store.insert("notes", {{"title", "Plan"}, {"folder", "work"}, {"tags", {"a", "b"}}}, "app");
	CHECK(note.fields["stars"] == 0); // the default
	CHECK(codeOf([&] { (void)store.update("notes", note.id, {{"stars", 6}}, "app"); }) == "invalid");
	CHECK(fieldOf(store, "notes", note.id, "stars") == 0);
	CHECK(codeOf([&] { store.remove("folders", "work", "app"); }) == "reference"); // a note refers to it
	CHECK(store.size("folders") == 2);
}

TEST_CASE("data: the journal undoes and redoes, one batch at a time") {
	Store store = affresco::places::openStore();
	follow(store);
	CHECK_FALSE(store.canUndo());
	const auto a = store.insert("notes", {{"title", "A"}}, "app");
	{
		const Store::Batch batch(store);
		(void)store.insert("notes", {{"title", "B"}}, "app");
		(void)store.update("notes", a.id, {{"title", "A2"}}, "agent/test");
	}
	CHECK(store.size("notes") == 2);
	const auto entries = store.journal(10);
	REQUIRE(entries.size() == 3);
	CHECK(entries[0].author == "agent/test");
	CHECK(entries[0].before["title"] == "A");
	CHECK(entries[0].after["title"] == "A2");

	CHECK(store.undo()); // the batch, both writes
	CHECK(store.size("notes") == 1);
	CHECK(fieldOf(store, "notes", a.id, "title") == "A");
	CHECK(store.canRedo());
	CHECK(store.redo());
	CHECK(store.size("notes") == 2);
	CHECK(fieldOf(store, "notes", a.id, "title") == "A2");

	store.remove("notes", a.id, "app");
	CHECK_FALSE(store.get("notes", a.id));
	CHECK(store.undo());
	CHECK(fieldOf(store, "notes", a.id, "title") == "A2");
	(void)store.insert("notes", {{"title", "C"}}, "app"); // a new write: nothing to redo
	CHECK_FALSE(store.canRedo());
}

TEST_CASE("data: undo takes back only what this store wrote, and nothing another device changed since") {
	Store store = Store{{}}; // replicate() is SQLite's
	follow(store);
	const std::string a = store.insert("notes", {{"title", "A"}}, "app").id;
	store.take({{"notes", "x1", json{{"title", "theirs"}}}}, "app");
	CHECK(store.undo()); // this store's last, not theirs
	CHECK_FALSE(store.get("notes", a));
	CHECK(store.get("notes", "x1"));
	CHECK_FALSE(store.canUndo());
	CHECK(store.redo());
	CHECK(store.get("notes", a));

	(void)store.update("notes", a, {{"title", "A2"}}, "app");
	store.take({{"notes", a, json{{"title", "A2"}, {"stars", 3}}}}, "app");
	CHECK(codeOf([&] { (void)store.undo(); }) == "changed"); // said once, and nothing is taken back
	CHECK(fieldOf(store, "notes", a, "stars") == 3);
	CHECK(codeOf([&] { (void)store.undo(); }) == "changed"); // the insert before it, of the same record
	CHECK_FALSE(store.undo());
	CHECK(store.size("notes") == 2);

	// The same of records that come as they are elsewhere: one that differs, one that is gone, one that is the same
	const std::string b = store.insert("notes", {{"title", "B"}}, "app").id;
	const std::string c = store.insert("notes", {{"title", "C"}}, "app").id;
	const auto placed = store.placed("notes", c);
	CHECK(placed.has_value());
	if(placed) store.replicate("notes", {*placed}, {b});
	CHECK(store.undo());
	CHECK_FALSE(store.get("notes", c));
	CHECK(codeOf([&] { (void)store.undo(); }) == "changed");
	CHECK_FALSE(store.get("notes", b));
}

TEST_CASE("data: what another device wrote is taken back only when it is asked for, its newest first") {
	Store store = affresco::places::openStore();
	follow(store);
	std::vector<affresco::data::SentRecord> gone;
	gone.reserve(200);
	for(int i = 0; i < 200; ++i)
		gone.push_back({"notes", store.insert("notes", {{"title", std::to_string(i)}}, "app").id, std::nullopt});
	const std::string own = store.insert("notes", {{"title", "own"}}, "app").id;
	CHECK_FALSE(store.canUndoElsewhere());
	store.take(gone, "app");
	CHECK(store.size("notes") == 1);
	CHECK(store.canUndoElsewhere());
	CHECK(store.undoElsewhere());
	CHECK(store.size("notes") == 201);
	CHECK_FALSE(store.canUndoElsewhere());
	CHECK_FALSE(store.undoElsewhere());
	CHECK(store.undo()); // this store's own is as it was
	CHECK_FALSE(store.get("notes", own));

	store.take({{"notes", "x1", json{{"title", "theirs"}}}}, "app");
	store.take({{"notes", "x2", json{{"title", "theirs"}}}}, "app");
	(void)store.update("notes", "x2", {{"title", "mine"}}, "app");
	CHECK(codeOf([&] { (void)store.undoElsewhere(); }) == "changed"); // written here since
	CHECK(fieldOf(store, "notes", "x2", "title") == "mine");
	CHECK(store.undoElsewhere());
	CHECK_FALSE(store.get("notes", "x1"));
}

TEST_CASE("data: however much other devices write, what this one wrote stays to be undone") {
	Store store = affresco::places::openStore();
	follow(store);
	const std::string own = store.insert("notes", {{"title", "own"}}, "app").id;
	for(std::size_t i = 0; i <= affresco::data::Limits::journalElsewhere / 1000 + 1; ++i) {
		std::vector<affresco::data::SentRecord> many;
		many.reserve(1000);
		for(int j = 0; j < 1000; ++j)
			many.push_back({"notes", "x" + std::to_string(j), json{{"title", std::to_string(i)}}});
		store.take(many, "app");
	}
	CHECK(store.canUndo());
	CHECK(store.undo());
	CHECK_FALSE(store.get("notes", own));
	CHECK(store.undoElsewhere());
	CHECK(fieldOf(store, "notes", "x0", "title") == std::to_string(affresco::data::Limits::journalElsewhere / 1000));
}

TEST_CASE("data: what another device wrote comes in any order, all of it or none") {
	Store store = affresco::places::openStore();
	follow(store);
	store.take(
	    {{"notes", "n1", json{{"title", "child"}, {"folder", "a-new"}}}, {"folders", "a-new", json{{"name", "New"}}}},
	    "app");
	CHECK(fieldOf(store, "notes", "n1", "folder") == "a-new");
	const auto before = store.changes();
	CHECK(codeOf([&] {
		      store.take(
		          {{"folders", "b", json{{"name", "B"}}}, {"notes", "n2", json{{"title", "x"}, {"folder", "none"}}}},
		          "app");
	      }) == "reference");
	CHECK(codeOf([&] { store.take({{"folders", "b", json{{"name", "Work"}}}}, "app"); }) == "unique");
	CHECK(codeOf([&] { store.take({{"folders", "a-new", std::nullopt}}, "app"); }) == "reference");
	CHECK(store.size("folders") == 3);
	CHECK(store.changes() == before);
	store.take({{"folders", "work", json{{"name", "Office"}}}, {"folders", "b", json{{"name", "Work"}}}}, "app");
	CHECK(fieldOf(store, "folders", "b", "name") == "Work"); // one gave up the name the other takes
	store.take({{"folders", "a-new", std::nullopt}, {"notes", "n1", std::nullopt}}, "app");
	CHECK_FALSE(store.get("folders", "a-new"));
	CHECK_FALSE(store.get("notes", "n1"));
}

TEST_CASE("data: queries filter, sort, page and count") {
	Store store = affresco::places::openStore();
	follow(store);
	for(int i = 0; i < 20; ++i)
		(void)store.insert("notes",
		                   {{"title", "n" + std::to_string(i)},
		                    {"stars", i % 6},
		                    {"kind", i % 2 ? "task" : "idea"},
		                    {"tags", i % 3 ? json::array({"x"}) : json::array({"y"})}},
		                   "app");
	const json tasks = store.run({{"from", "notes"},
	                              {"where", {{"kind", "task"}, {"stars", {{">=", 3}}}}},
	                              {"sort", {{{"field", "stars"}, {"descending", true}}, "title"}}},
	                             "query");
	REQUIRE(tasks.is_array());
	CHECK(tasks.size() == 6);
	CHECK(tasks[0]["stars"] == 5);
	CHECK(store.run({{"from", "notes"}, {"where", {{"tags", {{"contains", "y"}}}}}, {"count", true}}, "q") == 7);
	CHECK(store.run({{"from", "notes"}, {"where", {{"any", {{{"stars", 0}}, {{"stars", 5}}}}}}, {"count", true}},
	                "q") == 7);
	CHECK(store.run({{"from", "notes"}, {"where", {{"title", {{"startsWith", "n1"}}}}}, {"count", true}}, "q") == 11);
	CHECK(store.run({{"from", "notes"}, {"where", {{"stars", {{"in", {1, 2}}}}}}, {"count", true}}, "q") == 7);
	CHECK(store.run({{"from", "notes"}, {"where", {{"due", nullptr}}}, {"count", true}}, "q") == 20);
	const json page = store.run({{"from", "notes"}, {"sort", "title"}, {"limit", 5}, {"offset", 5}}, "q");
	CHECK(page.size() == 5);
	CHECK(page[0]["title"] == "n13");
	CHECK_THROWS_AS((void)store.run({{"from", "notes"}, {"where", {{"colour", 1}}}}, "q"), DataError);
	CHECK_THROWS_AS((void)store.run({{"from", "notes"}, {"where", {{"stars", {{"~", 1}}}}}}, "q"), DataError);
	// A value that looks like SQL is only ever a value
	CHECK(store.run({{"from", "notes"}, {"where", {{"title", "x' OR 1=1 --"}}}, {"count", true}}, "q") == 0);
}

TEST_CASE("data: a live query tells when its results change, and only then") {
	Store store = affresco::places::openStore();
	follow(store);
	LiveQuery tasks(store, {{"from", "notes"}, {"where", {{"kind", "task"}}}, {"count", true}});
	int told = 0;
	tasks.onResults.connect([&](const json&) { ++told; });
	(void)store.insert("notes", {{"title", "idea"}, {"kind", "idea"}}, "app");
	CHECK(told == 0); // the count of tasks didn't change
	const auto task = store.insert("notes", {{"title", "task"}, {"kind", "task"}}, "app");
	CHECK(told == 1);
	CHECK(tasks.results() == 1);
	(void)store.insert("folders", {{"name", "Other"}}, "app"); // another collection
	CHECK(told == 1);
	store.remove("notes", task.id, "app");
	CHECK(told == 2);
	CHECK(tasks.results() == 0);
}

TEST_CASE("data: the store keeps its records on disk, in WAL mode") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path file = folder.path() / "test.data.sqlite";
	{
		Store store(file);
		follow(store);
		(void)store.insert("notes", {{"title", "kept"}}, "app");
	}
	{
		Store store(file);
		CHECK(store.size("notes") == 1);
		CHECK(store.models().contains("notes"));
		(void)store.follow(models(), "test");
		CHECK(store.size("folders") == 2); // not seeded twice
	}
}

TEST_CASE("data: CSV rows import into a collection, the failing ones reported") {
	Store store = affresco::places::openStore();
	follow(store);
	const std::string csv = "Title,Stars,Kind,Tags\n"
	                        "\"Buy milk, eggs\",2,task,shop;home\n"
	                        "Too many stars,9,idea,\n"
	                        "\"Say \"\"hi\"\"\",,idea,\n"
	                        "Unknown kind,1,chore,\r\n";
	affresco::data::CsvImport options{"notes", nullptr, ',', false, "app"};
	const json report = affresco::data::importCsv(store, csv, options, nullptr);
	CHECK(report["imported"] == 2);
	CHECK(report["failed"] == 2);
	CHECK(report["failures"][0]["row"] == 3);
	CHECK(store.run({{"from", "notes"}, {"where", {{"title", "Say \"hi\""}}}, {"count", true}}, "q") == 1);
	const json milk = store.run({{"from", "notes"}, {"where", {{"title", "Buy milk, eggs"}}}}, "q");
	REQUIRE(milk.size() == 1);
	CHECK(milk[0]["tags"] == json::array({"shop", "home"}));
	CHECK(milk[0]["stars"] == 2);
	CHECK(store.undo()); // one step: the whole import
	CHECK(store.size("notes") == 0);

	options.atomic = true; // all or nothing
	CHECK(affresco::data::importCsv(store, csv, options, nullptr)["imported"] == 0);
	CHECK(store.size("notes") == 0);
	options.columns = {{"title", "Title"}, {"stars", {{"column", "Stars"}, {"with", "{{double}}"}}}};
	CHECK_THROWS_AS((void)affresco::data::importCsv(store, "Name\nx\n", options, nullptr), DataError); // no column
	CHECK_THROWS_AS((void)affresco::data::parseCsv("a,\"b\n"), DataError);                             // unclosed
}

TEST_CASE("data: a CSV number is read in one notation: decimal, signed with '-' only, and holdable") {
	Store store = affresco::places::openStore();
	follow(store);
	const std::string csv = "Title,Stars\nwhole,3.0\nexponent,4e0\nplus,+3\nhex,0x3\ntiny,1e-400\nhuge,1e400\n";
	const affresco::data::CsvImport options{"notes", nullptr, ',', false, "app"};
	const json report = affresco::data::importCsv(store, csv, options, nullptr);
	CHECK(report["imported"] == 2); // the others stay text, which an integer field refuses
	CHECK(report["failed"] == 4);
	const json whole = store.run({{"from", "notes"}, {"where", {{"title", "whole"}}}}, "q");
	REQUIRE(whole.size() == 1);
	CHECK(whole[0]["stars"] == 3);
	CHECK(store.run({{"from", "notes"}, {"where", {{"stars", 4}}}, {"count", true}}, "q") == 1);
}

TEST_CASE("data: a record changed outside the app into a value that isn't an object fails as damaged") {
	const auto file = std::filesystem::temp_directory_path() / "affrescoui-data-damaged-test.data.sqlite";
	for(const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(file.string() + suffix);
	{
		Store store(file);
		follow(store);
		(void)store.insert("notes", {{"id", "hit"}, {"title", "Damage me"}}, "app");
	} // closed: its writes are in the file itself
	std::string bytes;
	{
		std::ifstream in(file, std::ios::binary);
		bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}
	// The record's body (the object holding the title but no id: the journal's copy has one) made a JSON string
	bool damaged = false;
	for(std::size_t at = bytes.find(R"("title":"Damage me")"); at != std::string::npos && !damaged;
	    at = bytes.find(R"("title":"Damage me")", at + 1)) {
		const std::size_t start = bytes.rfind('{', at);
		const std::size_t end = bytes.find('}', at);
		if(start == std::string::npos || end == std::string::npos) continue;
		if(bytes.substr(start, end - start).contains(R"("id")")) continue;
		bytes.replace(start, end - start + 1, '"' + std::string(end - start - 1, 'x') + '"');
		damaged = true;
	}
	REQUIRE(damaged);
	{
		std::ofstream out(file, std::ios::binary | std::ios::trunc);
		out << bytes;
	}
	{
		Store store(file);
		CHECK(codeOf([&] { (void)store.get("notes", "hit"); }) == "io");
		CHECK(codeOf([&] { (void)store.run({{"from", "notes"}}, "test"); }) == "io");
		CHECK(codeOf([&] { (void)store.update("notes", "hit", {{"title", "Again"}}, "test"); }) == "io");
	}
	for(const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(file.string() + suffix);
}

#ifndef _WIN32
TEST_CASE("data: a store's files are readable and writable by their owner only") {
	using std::filesystem::perms;
	const auto file = std::filesystem::temp_directory_path() / "affrescoui-data-owner-test.data.sqlite";
	for(const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(file.string() + suffix);
	{
		Store store(file);
		follow(store);
		(void)store.insert("notes", {{"title", "mine"}}, "app");
		for(const char* suffix : {"", "-wal", "-shm"}) {
			const std::filesystem::path made = file.string() + suffix;
			INFO(made.filename().string());
			REQUIRE(std::filesystem::exists(made));
			CHECK((std::filesystem::status(made).permissions() & perms::all) ==
			      (perms::owner_read | perms::owner_write));
		}
	}
	for(const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(file.string() + suffix);
}
#endif

TEST_CASE("data: a store runs more different queries than it keeps prepared, each as often as asked") {
	Store store = affresco::places::openStore();
	follow(store);
	for(int i = 0; i < 30; ++i)
		(void)store.insert("notes", {{"title", "n" + std::to_string(i)}, {"stars", i % 6}}, "app");
	const json ones = store.run({{"from", "notes"}, {"where", {{"stars", 1}}}}, "q");
	REQUIRE(ones.size() == 5);
	// Each query's text differs (k alternatives, either order): far more than a store keeps prepared, twice over
	for(int round = 0; round < 2; ++round)
		for(int k = 1; k <= 60; ++k)
			for(const bool descending : {false, true}) {
				INFO("round ", round, ", ", k, " alternatives, descending: ", descending);
				const json any = json::array_t(static_cast<std::size_t>(k), json{{"stars", 1}});
				const json results = store.run({{"from", "notes"},
				                                {"where", {{"any", any}}},
				                                {"sort", {{{"field", "title"}, {"descending", descending}}}}},
				                               "q");
				REQUIRE(results.size() == ones.size());
				CHECK(results[0]["title"] == (descending ? "n7" : "n1"));
				const json& one = ones[static_cast<std::size_t>(k % 5)];
				(void)store.update("notes", one["id"].get<std::string>(), {{"title", one["title"]}}, "app");
			}
	// The records written are the same ones, at their place, each time read (their times moved on)
	const auto titles = [](const json& records) {
		std::vector<std::string> list;
		for(const json& record : records)
			list.push_back(record["id"].get<std::string>() + record["title"].get<std::string>());
		return list;
	};
	CHECK(titles(store.run({{"from", "notes"}, {"where", {{"stars", 1}}}}, "q")) == titles(ones));
	CHECK(store.undo());
	CHECK(titles(store.run({{"from", "notes"}, {"where", {{"stars", 1}}}}, "q")) == titles(ones));
}
