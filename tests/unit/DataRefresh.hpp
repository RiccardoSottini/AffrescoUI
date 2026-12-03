#pragma once

/// @file
/// @brief The differential check of data::Store::refresh() that the unit test (data_refresh.cpp) and the fuzz target
/// (tests/fuzz/data_refresh.cpp) share: random writes of every kind to a store, and after each, queries of every shape
/// brought up to date by refresh() must equal what run() reads whole, with a ResultChange that describes the change.
/// No test framework here: a difference is returned as a message.

#include <affresco/data/Csv.hpp>
#include <affresco/data/Store.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

namespace affresco::test {

/// @brief The models written to: items with a field of every type, and folders they refer to (released on delete).
/// @param version 1 (with a "legacy" field), 2 (it is dropped by a migration, archived) or 3 (2 plus an optional
/// "extra", at the same version: following it only checks the records).
/// @return The "models" section.
inline json refreshModels(int version) {
	json items = json::parse(R"json({ "version": 1, "fields": {
		"title": { "type": "string", "required": true, "maxLength": 40 },
		"rank": { "type": "integer", "minimum": 0, "maximum": 9, "default": 0 },
		"score": { "type": "number" },
		"kind": { "type": "enum", "values": ["a", "b", "c"] },
		"done": { "type": "boolean" },
		"due": { "type": "date" },
		"labels": { "type": "list", "of": { "type": "string" }, "maxItems": 4 },
		"folder": { "type": "reference", "to": "folders", "onDelete": "nullify" },
		"legacy": { "type": "string" }
	} })json");
	if(version >= 2) {
		items["version"] = 2;
		items["fields"].erase("legacy");
		items["migrations"] = json::parse(R"([{ "from": 1, "to": 2, "steps": [{ "drop": "legacy" }] }])");
	}
	if(version == 3) items["fields"]["extra"] = {{"type", "string"}};
	return {{"folders", {{"version", 1}, {"fields", {{"name", {{"type", "string"}, {"required", true}}}}}}},
	        {"items", std::move(items)}};
}

/// @brief Queries of every shape: every operator, an "any" group, sorts on one and two keys, a limit, an offset and a
/// count.
/// @return They.
inline std::vector<json> refreshQueries() {
	return {
	    json::parse(R"({"from": "items"})"),
	    json::parse(R"({"from": "items", "where": {"kind": "a"}})"),
	    json::parse(R"({"from": "items", "where": {"due": {"!=": null}, "rank": {"<": 5}}})"),
	    json::parse(R"({"from": "items", "where": {"kind": {"!=": "b"}, "score": {">": 0.5}}})"),
	    json::parse(R"({"from": "items", "where": {"rank": {">=": 3}, "done": {"<=": true}}})"),
	    json::parse(R"({"from": "items", "where": {"kind": {"in": ["a", "c"]}}})"),
	    json::parse(R"({"from": "items", "where": {"title": {"contains": "1"}}})"),
	    json::parse(R"({"from": "items", "where": {"labels": {"contains": "red"}}})"),
	    json::parse(R"({"from": "items", "where": {"title": {"startsWith": "T"}, "folder": {"==": null}}})"),
	    json::parse(R"({"from": "items", "where": {"any": [{"kind": "a"}, {"done": true}]}})"),
	    json::parse(R"({"from": "items", "where": {"kind": "b"}, "sort": ["rank"]})"),
	    json::parse(R"({"from": "items", "sort": [{"field": "score", "descending": true}, "title"]})"),
	    json::parse(R"({"from": "items", "where": {"done": false}, "sort": "rank", "limit": 5})"),
	    json::parse(R"({"from": "items", "where": {"kind": "c"}, "limit": 4})"),
	    json::parse(R"({"from": "items", "offset": 3})"),
	    json::parse(R"({"from": "items", "where": {"done": true}, "count": true})"),
	    json::parse(R"({"from": "items", "sort": {"field": "updated", "descending": true}, "limit": 6})"),
	    json::parse(R"({"from": "folders"})"),
	};
}

/// @brief Applies a change refresh() reported to the results before it, taking what came in or changed from the
/// results after: equal to them exactly when the change describes them.
/// @param before The results before.
/// @param change The change.
/// @param after The results after.
/// @return The results rebuilt.
inline json rebuiltFrom(const json& before, const data::ResultChange& change, const json& after) {
	json rebuilt = before;
	for(const std::size_t index : std::views::reverse(change.removed))
		if(index < rebuilt.size()) rebuilt.erase(index);
	for(const std::size_t index : change.inserted)
		if(index <= rebuilt.size() && index < after.size())
			rebuilt.insert(rebuilt.begin() + static_cast<std::ptrdiff_t>(index), after[index]);
	for(const std::size_t index : change.replaced)
		if(index < rebuilt.size() && index < after.size()) rebuilt[index] = after[index];
	return rebuilt;
}

/// @brief Writes at random to a store and checks every query's refresh against a full read after each write.
class RefreshDriver {
public:
	/// @brief Picks a number below a bound: the random generator or the fuzzer's bytes.
	using Pick = std::function<std::uint32_t(std::uint32_t)>;

	/// @brief Makes the store: records written at version 1, then the migration to 2 archives their "legacy".
	/// @param pick The chooser.
	explicit RefreshDriver(Pick pick) : pick_(std::move(pick)) {
		store_.setClock([this] { return now_ += 7; });
		(void)store_.follow(refreshModels(1), "test");
		(void)store_.insert("folders", {{"id", "f1"}, {"name", "One"}}, "test");
		(void)store_.insert("folders", {{"id", "f2"}, {"name", "Two"}}, "test");
		for(int i = 0; i < 12; ++i) {
			json fields = randomFields(true);
			fields["legacy"] = "kept " + std::to_string(i);
			attempt([&] { (void)store_.insert("items", fields, "test"); });
		}
		(void)store_.follow(refreshModels(2), "test");
		for(json& query : refreshQueries()) held_.push_back({std::move(query), json(), 0});
		for(Held& held : held_) {
			held.results = store_.run(held.query, "test");
			held.since = store_.changes();
		}
	}

	/// @brief One random operation, then the check of the queries refresh() brings up to date (each only sometimes,
	/// so changes pile up between two refreshes).
	/// @return The first difference found, or std::nullopt.
	std::optional<std::string> step() {
		write(0);
		for(Held& held : held_) {
			if(pick_(3) == 0) continue;
			if(std::optional<std::string> failure = check(held)) return failure;
		}
		return std::nullopt;
	}

	/// @brief Refreshes every query once more.
	/// @return The first difference found, or std::nullopt.
	std::optional<std::string> checkAll() {
		for(Held& held : held_)
			if(std::optional<std::string> failure = check(held)) return failure;
		return std::nullopt;
	}

	/// @brief Refreshes done record by record so far (not read whole), to see that the fast path ran.
	/// @return The count.
	[[nodiscard]] std::size_t followed() const noexcept { return followed_; }

	/// @brief The store.
	/// @return It.
	[[nodiscard]] data::Store& store() noexcept { return store_; }

private:
	/// @brief A query and its results as of a change number.
	struct Held {
		json query;              ///< The query.
		json results;            ///< Its results, as of since.
		std::uint64_t since = 0; ///< The store's changes() when they were read.
	};

	/// @brief Runs a write, ignoring the refusals the models make (the store is then unchanged).
	/// @param write The write.
	/// @return Whether it was made.
	template <typename Write> static bool attempt(Write write) {
		try {
			write();
			return true;
		} catch(const DocumentError&) { // DataError is one: invalid, unique, notFound, reference, model
			return false;
		}
	}

	/// @brief A value from a list.
	/// @param values The values.
	/// @return One.
	json oneOf(const std::vector<json>& values) { return values[pick_(static_cast<std::uint32_t>(values.size()))]; }

	/// @brief Random fields of an item: some or all, some of them null (removed).
	/// @param all Every field (an insert), or a few (an update).
	/// @return They.
	json randomFields(bool all) {
		static const std::vector<std::string> names = {"title", "rank", "score",  "kind",
		                                               "done",  "due",  "labels", "folder"};
		json fields = json::object();
		const std::uint32_t count = all ? static_cast<std::uint32_t>(names.size()) : 1 + pick_(3);
		for(std::uint32_t i = 0; i < count; ++i) {
			const std::string& name = all ? names[i] : names[pick_(static_cast<std::uint32_t>(names.size()))];
			fields[name] = randomValue(name);
		}
		if(all) fields["title"] = oneOf({"T1", "T2", "T10", "x1", "Tx", "alpha"});
		return fields;
	}

	/// @brief A random value of a field, null now and then.
	/// @param name The field.
	/// @return The value.
	json randomValue(const std::string& name) {
		if(pick_(6) == 0) return nullptr;
		if(name == "title") return oneOf({"T1", "T2", "T10", "x1", "Tx", "alpha"});
		if(name == "rank") return static_cast<int>(pick_(10));
		if(name == "score") return oneOf({0.25, 0.5, 1, 1.5, 2});
		if(name == "kind") return oneOf({"a", "b", "c"});
		if(name == "done") return pick_(2) == 1;
		if(name == "due") return oneOf({"2026-01-05", "2026-02-10", "2025-12-31"});
		if(name == "labels")
			return oneOf({json::array(), json::array({"red"}), json::array({"blue", "red"}), json::array({"green"})});
		return oneOf({"f1", "f2", "f3"});
	}

	/// @brief An id of a record of a collection, or a made-up one now and then.
	/// @param collection The collection.
	/// @return It.
	std::string someId(const std::string& collection) {
		const json records = store_.run({{"from", collection}, {"limit", 50}}, "test");
		if(records.empty() || pick_(8) == 0) return "k" + std::to_string(pick_(20));
		return records[pick_(static_cast<std::uint32_t>(records.size()))]["id"].get<std::string>();
	}

	/// @brief One write of a random kind.
	/// @param depth 0, or 1 inside a batch (a batch holds no batch).
	void write(int depth) {
		const std::uint32_t kind = pick_(depth == 0 ? 14 : 8);
		if(kind < 8) writeRecord(kind);
		else writeMany(kind);
	}

	/// @brief One write of a record: an insert (with an id or not), an update, a removal, or a folder's.
	/// @param kind 0 to 7.
	void writeRecord(std::uint32_t kind) {
		switch(kind) {
		case 0:
		case 1:
			attempt([&] { (void)store_.insert("items", randomFields(true), "test"); });
			break;
		case 2: {
			json fields = randomFields(true);
			fields["id"] = "k" + std::to_string(pick_(20));
			attempt([&] { (void)store_.insert("items", fields, "test"); });
			break;
		}
		case 3:
		case 4:
		case 5:
			attempt([&] { (void)store_.update("items", someId("items"), randomFields(false), "test"); });
			break;
		case 6:
			attempt([&] { store_.remove("items", someId("items"), "test"); });
			break;
		default: { // 7
			if(pick_(2) == 0) attempt([&] { store_.remove("folders", someId("folders"), "test"); });
			else
				attempt(
				    [&] { (void)store_.insert("folders", {{"id", oneOf({"f1", "f2", "f3"})}, {"name", "N"}}, "t"); });
			break;
		}
		}
	}

	/// @brief One write that may touch many records: undo, redo, a batch, the models followed, a restore or an import.
	/// @param kind 8 to 13.
	void writeMany(std::uint32_t kind) {
		switch(kind) {
		case 8:
			attempt([&] { (void)store_.undo(); });
			break;
		case 9:
			attempt([&] { (void)store_.redo(); });
			break;
		case 10: {
			const data::Store::Batch batch(store_);
			for(std::uint32_t i = 0, count = 2 + pick_(3); i < count; ++i) write(1);
			break;
		}
		case 11:
			attempt([&] { (void)store_.follow(refreshModels(pick_(2) == 0 ? 2 : 3), "test"); });
			break;
		case 12: {
			const std::vector<data::ArchivedRecord> archived = store_.archived("items", 20);
			if(archived.empty()) break;
			const data::ArchivedRecord& record = archived[pick_(static_cast<std::uint32_t>(archived.size()))];
			attempt([&] { (void)store_.restoreArchived("items", record.migration, record.record.id, "test"); });
			break;
		}
		default: {
			const data::CsvImport options{"items", nullptr, ',', false, "import"};
			attempt([&] { (void)data::importCsv(store_, "title,rank,kind\nT1,3,a\nx1,7,c\nbad,12,a\n", options, {}); });
		}
		}
	}

	/// @brief Brings a query's results up to date and compares them with a full read.
	/// @param held The query.
	/// @return The difference, or std::nullopt.
	std::optional<std::string> check(Held& held) {
		const json before = held.results;
		const data::ResultChange change = store_.refresh(held.query, held.results, held.since, "test");
		const json now = store_.run(held.query, "test");
		held.since = store_.changes();
		const std::string query = held.query.dump();
		if(held.results != now) return query + ": refresh gave " + held.results.dump() + ", a full read " + now.dump();
		if(change.empty() != (before == now)) return query + ": empty() says the opposite of what changed";
		if(change.whole) return std::nullopt;
		++followed_;
		if(rebuiltFrom(before, change, now) != now) return query + ": the change doesn't describe the results";
		return std::nullopt;
	}

	data::Store store_;        ///< The store, in memory.
	Pick pick_;                ///< See Pick.
	std::int64_t now_ = 1000;  ///< The clock.
	std::vector<Held> held_;   ///< The queries.
	std::size_t followed_ = 0; ///< See followed().
};

} // namespace affresco::test
