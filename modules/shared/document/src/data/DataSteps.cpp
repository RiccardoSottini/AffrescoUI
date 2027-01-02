/// @file
/// The write steps of the data layer: insert, update, delete, undoData, redoData and importCsv. Each writes the
/// screen's store (DataLayer.hpp) as one step of its undo, every record checked against its model; a write that is
/// refused runs "onError" with `error` ({code, message}), or is reported. They are no control steps: the app uses them
/// freely, but a revision that adds one is always reviewed (Rules::reviewLines), and an author other than the person
/// writes only what the screen's data rules let it.

#include "BoundedRead.hpp"
#include "DataRules.hpp"
#include "Engine.hpp"

#include "affresco/data/Csv.hpp"

#include <fstream>
#include <optional>

namespace affresco::format {

namespace {

/// What a write gave.
struct Outcome {
	json result;       ///< The result.
	MarkedParts parts; ///< Which parts of it another device wrote.
};

/// Runs a step's "then" with `result`, or puts the result "into" a state path.
/// @param s The step.
/// @param outcome The result.
/// @return Whether to keep going.
bool succeeded(const Running& s, const Outcome& outcome) {
	if(s.step.contains("into")) s.store("into", outcome.result, outcome.parts);
	if(!s.step.contains("then")) return true;
	MarkedParts parts;
	addParts(parts, outcome.parts, "/result");
	const Scope scope = s.with({{"result", outcome.result}}, std::move(parts));
	return s.run(s.step["then"], scope, s.where + ".then");
}

/// Runs a step's "onError" with `error`, or reports it.
/// @param s The step.
/// @param code The error's code.
/// @param message Its message.
/// @return Whether to keep going.
bool refused(const Running& s, const std::string& code, const std::string& message) {
	if(!s.step.contains("onError")) {
		s.steps.engine().report("AffrescoUI screen: " + s.where + ": " + message);
		return true;
	}
	const Scope scope = s.with({{"error", {{"code", code}, {"message", message}}}}, s.told());
	return s.run(s.step["onError"], scope, s.where + ".onError");
}

/// Marks what a write step gave the fields of a record, and takes the marks of the others it wrote off.
/// @param s The step.
/// @param collection The collection.
/// @param id The record.
/// @param fields The fields written.
/// @param parts Which parts of them another device wrote.
/// @param made Whether the record is new: whatever was marked under its id is gone.
void markFields(const Running& s, const std::string& collection, const std::string& id, const json& fields,
                const MarkedParts& parts, bool made) {
	DeviceMarks& marks = s.steps.engine().deviceWrites.marks();
	if(!marks.active()) return;
	const std::string record = recordPlace(collection, id);
	if(made) marks.wrote(record, {});
	if(!fields.is_object()) return;
	for(const auto& [name, unused] : fields.items()) {
		const std::string field = keyPlace(name);
		marks.wrote(record + field, partsWithin(parts, field));
	}
}

/// Undoes or redoes the last write: what its records held then is there again, with its marks.
/// @param s The step.
/// @param store The records.
/// @param kind "undoData" or "redoData"; its value is `true`, or "devices" to take back what another device did last.
/// @return Whether there was one.
json undoOrRedo(const Running& s, data::Store& store, const std::string& kind) {
	const std::uint64_t before = store.changes();
	const bool undo = kind == "undoData";
	const bool theirs = undo && s.step[kind] == "devices";
	const bool done = theirs ? store.undoElsewhere() : undo ? store.undo() : store.redo();
	if(done) s.steps.engine().deviceWrites.marks().restoredRecords(before);
	return done;
}

/// The ids a step names: its "id" (one, or a list) or its "where" (a filter of the collection).
/// @param s The step.
/// @param store The store.
/// @param collection The collection.
/// @return The ids.
std::vector<std::string> idsOf(const Running& s, const data::Store& store, const std::string& collection) {
	std::vector<std::string> ids;
	if(s.step.contains("where")) {
		const json where = s.value("where");
		for(const json& record : store.run({{"from", collection}, {"where", where}}, s.where + ".where"))
			ids.push_back(record["id"].get<std::string>());
		return ids;
	}
	if(!s.step.contains("id")) fail(s.where, R"(expected "id" (one or a list) or "where")");
	const json id = s.value("id");
	for(const json& one : id.is_array() ? id : json::array({id})) {
		if(!one.is_string() && !one.is_number_integer()) fail(s.where + ".id", "expected a record's id");
		ids.push_back(one.is_string() ? one.get<std::string>() : std::to_string(one.get<std::int64_t>()));
	}
	if(ids.size() > data::Limits::queryResults) fail(s.where + ".id", "at most 10000 records at once");
	return ids;
}

/// The CSV text an importCsv step reads: its "text", or its "file" in an allowed folder.
/// @param s The step.
/// @param layer The data layer.
/// @param collection The collection its records go to.
/// @return The text.
std::string csvText(const Running& s, const DataLayer& layer, const std::string& collection) {
	if(s.step.contains("text")) {
		MarkedParts parts;
		const json text = s.value(s.step["text"], s.where + ".text", parts);
		if(!parts.empty()) // its records aren't told one by one
			s.steps.engine().deviceWrites.marks().mark(std::string(places::data) + keyPlace(collection));
		if(!text.is_string()) fail(s.where + ".text", "expected the CSV's text");
		return text.get<std::string>();
	}
	const json file = s.deciding("file");
	if(!file.is_string()) fail(s.where, R"(expected "file" (in the screen's folder) or "text")");
	const std::filesystem::path path = layer.allowedFile(file.get<std::string>(), s.where + ".file");
	std::error_code error;
	if(std::filesystem::file_size(path, error) > data::Limits::csvBytes || error)
		fail(s.where + ".file", "a CSV file is at most 16 MiB");
	std::ifstream in(path, std::ios::binary);
	std::optional<std::string> text = readUpTo(in, data::Limits::csvBytes);
	if(!text) fail(s.where + ".file", "a CSV file is at most 16 MiB"); // it grew since its size was read
	return *std::move(text);
}

/// An insert step: one record ("value"), or many ("values", all of them or none).
/// @param s The step.
/// @param store The store.
/// @param collection The collection.
/// @param author Who.
/// @return The record, or the records.
json insertStep(const Running& s, data::Store& store, const std::string& collection, const std::string& author) {
	if(!s.step.contains("values")) {
		if(!s.step.contains("value")) fail(s.where, R"(expected "value" (the record's fields) or "values")");
		MarkedParts parts;
		const json value = s.value(s.step["value"], s.where + ".value", parts);
		const data::Record record = store.insert(collection, value, author);
		markFields(s, collection, record.id, value, parts, true);
		return record.toJson();
	}
	MarkedParts parts;
	const json values = s.value(s.step["values"], s.where + ".values", parts);
	if(!values.is_array() || values.size() > data::Limits::seedRecords)
		fail(s.where + ".values", "expected a list of at most 10000 records");
	const data::Store::Batch batch(store);
	json results = json::array();
	try {
		for(const json& value : values) {
			const data::Record record = store.insert(collection, value, author);
			const std::string at = "/" + std::to_string(results.size());
			markFields(s, collection, record.id, value, partsWithin(parts, at), true);
			results.push_back(record.toJson());
		}
	} catch(const data::DataError&) {
		if(!results.empty()) store.undo(); // the batch's records go again
		throw;
	}
	return results;
}

/// An importCsv step.
/// @param s The step.
/// @param layer The data layer.
/// @param collection The collection.
/// @return The report.
json importStep(const Running& s, DataLayer& layer, const std::string& collection) {
	data::CsvImport options;
	options.collection = collection;
	options.author = layer.author();
	if(s.step.contains("columns")) options.columns = s.step["columns"]; // their "with" run per row, not now
	if(s.step.contains("atomic")) options.atomic = boolean(s.value("atomic"), s.where + ".atomic");
	if(s.step.contains("separator")) {
		const json separator = s.value("separator");
		if(separator != "," && separator != ";" && separator != "\t")
			fail(s.where + ".separator", R"(expected ",", ";" or a tab)");
		options.separator = separator.get<std::string>()[0];
	}
	return data::importCsv(layer.store(), csvText(s, layer, collection), options, evaluateData);
}

/// An update or a delete step, of the records an "id" (or a list of them) or a "where" names.
/// @param s The step.
/// @param store The store.
/// @param collection The collection.
/// @param author Who.
/// @param update An update (else a delete).
/// @return The record (one id), the records, or how many were deleted.
json changeStep(const Running& s, data::Store& store, const std::string& collection, const std::string& author,
                bool update) {
	const std::vector<std::string> ids = idsOf(s, store, collection);
	const data::Store::Batch batch(store); // one step of undo
	if(!update) {
		for(const std::string& id : ids) {
			store.remove(collection, id, author);
			markFields(s, collection, id, nullptr, {}, true);
		}
		return static_cast<std::int64_t>(ids.size());
	}
	if(!s.step.contains("fields")) fail(s.where, R"(expected "fields": the fields to change)");
	MarkedParts parts;
	const json changes = s.value(s.step["fields"], s.where + ".fields", parts);
	json results = json::array();
	for(const std::string& id : ids) {
		results.push_back(store.update(collection, id, changes, author).toJson());
		markFields(s, collection, id, changes, parts, false);
	}
	return s.step.contains("where") || s.value("id").is_array() ? results : results.at(0);
}

/// Runs one write on the store.
/// @param s The step.
/// @param kind "insert", "update", "delete", "undoData", "redoData" or "importCsv".
/// @return The result.
Outcome write(const Running& s, const std::string& kind) {
	DataLayer& layer = s.steps.engine().data;
	data::Store& store = layer.store();
	if(kind == "undoData" || kind == "redoData") {
		if(layer.author() != "app") fail(s.where, "only the person undoes and redoes the records");
		return {undoOrRedo(s, store, kind), {}};
	}
	const json named = s.deciding(kind.c_str());
	if(!named.is_string()) fail(s.where + "." + kind, "expected a collection's name");
	const std::string collection = named.get<std::string>();
	layer.checkWrite(collection, s.where);
	if(s.step.contains("values") || kind == "importCsv") layer.endGroup(); // all or none: a step of undo of its own
	else layer.groupEvent();                                               // the event's writes: one step of undo
	if(kind == "importCsv") return {importStep(s, layer, collection), s.told()};
	json result = kind == "insert" ? insertStep(s, store, collection, layer.author())
	                               : changeStep(s, store, collection, layer.author(), kind == "update");
	if(kind == "delete") return {std::move(result), {}}; // how many
	MarkedParts parts = s.steps.engine().deviceWrites.marks().records(collection, result);
	return {std::move(result), std::move(parts)};
}

/// Runs a write step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runDataStep(const Running& s) {
	static constexpr std::array<const char*, 6> kinds = {"insert",   "update",   "delete",
	                                                     "undoData", "redoData", "importCsv"};
	const auto kind = std::ranges::find_if(kinds, [&](const char* k) { return s.step.contains(k); });
	if(kind == kinds.end()) return std::nullopt;
	Outcome result;
	try {
		result = write(s, *kind);
	} catch(const data::DataError& error) {
		if(error.code() == "changed") s.steps.engine().mirror.notify(error.what());
		return refused(s, error.code(), error.what());
	} catch(const DocumentError& error) {
		if(!s.step.contains("onError")) throw; // a malformed step: reported with its place
		return refused(s, "invalid", error.what());
	}
	return succeeded(s, result);
}

} // namespace

void registerDataSteps(StepRegistry& registry) {
	registry.add({.name = "data",
	              .steps = {{.name = "insert",
	                         .keys = {"value", "values", "into", "then", "onError"},
	                         .about = "Stores a new record of a model.",
	                         .kind = StepKind::Free,
	                         .stays = true,
	                         .records = true,
	                         .codedErrors = true},
	                        {.name = "update",
	                         .keys = {"id", "where", "fields", "into", "then", "onError"},
	                         .about = "Changes fields of records.",
	                         .kind = StepKind::Free,
	                         .stays = true,
	                         .records = true,
	                         .codedErrors = true},
	                        {.name = "delete",
	                         .keys = {"id", "where", "into", "then", "onError"},
	                         .about = "Deletes records.",
	                         .kind = StepKind::Free,
	                         .stays = true,
	                         .records = true,
	                         .codedErrors = true},
	                        {.name = "undoData",
	                         .keys = {"into", "then", "onError"},
	                         .about = "Undoes the last write of records.",
	                         .kind = StepKind::Free,
	                         .records = true,
	                         .codedErrors = true},
	                        {.name = "redoData",
	                         .keys = {"into", "then", "onError"},
	                         .about = "Redoes the last write of records undone.",
	                         .kind = StepKind::Free,
	                         .records = true,
	                         .codedErrors = true},
	                        {.name = "importCsv",
	                         .keys = {"file", "text", "columns", "separator", "atomic", "into", "then", "onError"},
	                         .about = "Stores a CSV's rows as records.",
	                         .records = true,
	                         .codedErrors = true}},
	              .run = runDataStep});
}

} // namespace affresco::format
