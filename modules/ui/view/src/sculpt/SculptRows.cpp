/// @file
/// Runtime::sculptRow(): Sculpt's gestures on a repeat's row, written in the list the rows come from as the app's
/// own steps write it (a lens does the same, lenses/LensLayer.cpp): a `set` of a list of the state, an `update` of
/// the field that orders stored records, a `delete` of a stored record. The template stays as written.

#include "ViewEngine.hpp"
#include "ScopeLayers.hpp"

#include "affresco/render/Panel.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// The fields that can order stored records, as their names say.
constexpr std::array<std::string_view, 4> orderFields = {"order", "position", "rank", "index"};

/// The most bytes of an item's label a message quotes.
constexpr std::size_t labelBytes = 40;

/// A row of the list, as built.
struct Row {
	const Panel* panel = nullptr;   ///< Its panel.
	const Record* record = nullptr; ///< Its record.
	const json* item = nullptr;     ///< The item it shows.
	std::size_t listIndex = 0;      ///< Its item's place in the list.
};

/// Where a row lies among its template's built rows: its place, from its record's path ("root.children[2][3]").
/// @param path The record's path.
/// @param prefix Set to the template's path, without the row's number.
/// @return The number, or std::nullopt if the path doesn't end in one.
std::optional<std::size_t> rowNumber(const std::string& path, std::string& prefix) {
	const std::size_t open = path.rfind('[');
	if(open == std::string::npos || !path.ends_with(']')) return std::nullopt;
	const std::string digits = path.substr(open + 1, path.size() - open - 2);
	if(digits.empty() || !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
	prefix = path.substr(0, open);
	return std::stoull(digits);
}

/// A place of the state, a JSON Pointer, as a `set` step names it: "/board/cards" gives "state.board.cards".
/// @param pointer The place.
/// @return The path, or empty if a key along it isn't a plain name.
std::string statePathOf(std::string_view pointer) {
	std::string path = "state";
	while(!pointer.empty()) {
		pointer.remove_prefix(1);
		const std::size_t end = std::min(pointer.find('/'), pointer.size());
		const std::string_view key = pointer.substr(0, end);
		pointer.remove_prefix(end);
		if(!key.empty() && std::ranges::all_of(key, [](char c) { return c >= '0' && c <= '9'; }))
			path.append("[").append(key).append("]");
		else if(data::isName(key)) path.append(".").append(key);
		else return {};
	}
	return path;
}

/// How a message names an item: its title, name, text or label, or the item itself when it is a text, quoted.
/// @param item The item.
/// @return " 'Fix login'", or "" for an item with none.
std::string labelOf(const json& item) {
	const json* text = item.is_string() ? &item : nullptr;
	if(item.is_object())
		for(const char* key : {"title", "name", "text", "label"})
			if(const auto found = item.find(key); found != item.end() && found->is_string()) {
				text = &*found;
				break;
			}
	if(!text || text->get_ref<const std::string&>().empty()) return {};
	std::string label = text->get<std::string>();
	if(label.size() > labelBytes) {
		std::size_t end = labelBytes;
		while(end > 0 && (static_cast<unsigned char>(label[end]) & 0xC0U) == 0x80U) --end; // whole characters
		label = label.substr(0, end) + "...";
	}
	return " '" + label + "'";
}

/// Whether an item shows a stored record: each of its keys is one of the record's, with its value, and one at least is
/// a field of the record's own, not only its id or times.
/// @param item The item, an object.
/// @param record The record.
/// @return true if it does.
bool shows(const json& item, const data::Record& record) {
	const json held = record.toJson();
	bool field = false;
	for(const auto& [key, value] : item.items()) {
		const auto its = held.find(key);
		if(its == held.end() || *its != value) return false;
		field = field || record.fields.contains(key);
	}
	return field;
}

/// The stored record an item is: the one record of all collections with its id that the item shows (shows()).
/// @param store The records.
/// @param item The item.
/// @param collection Set to the record's collection.
/// @return The record, or std::nullopt if none, or more than one, is.
std::optional<data::Record> recordOfItem(const data::Store& store, const json& item, std::string& collection) {
	if(!item.is_object()) return std::nullopt;
	const auto id = item.find("id");
	if(id == item.end() || !id->is_string()) return std::nullopt;
	std::optional<data::Record> found;
	for(const auto& [name, model] : store.models()) {
		std::optional<data::Record> record = store.get(name, id->get<std::string>());
		if(!record || !shows(item, *record)) continue;
		if(found) return std::nullopt; // two collections hold it: it can't tell which
		found = std::move(record);
		collection = name;
	}
	return found;
}

/// The numeric field that orders a collection's records, by its name.
/// @param store The records.
/// @param collection The collection.
/// @return The field's name, or "" if it has none.
std::string orderFieldOf(const data::Store& store, const std::string& collection) {
	const auto model = store.models().find(collection);
	if(model == store.models().end()) return {};
	for(const std::string_view name : orderFields) {
		const auto field = model->second.fields.find(std::string(name));
		if(field != model->second.fields.end() &&
		   (field->second.type == data::FieldType::Integer || field->second.type == data::FieldType::Number))
			return std::string(name);
	}
	return {};
}

/// Runs steps as the row's own handler would, with a value they write. A step the app refuses is reported, not thrown
/// out of the person's gesture: what it left is read back after.
/// @param engine The runtime.
/// @param row The row's panel, their sender.
/// @param locals The row's variables.
/// @param steps The steps; "{{sculptValue}}" is the value.
/// @param value The value.
/// @param marked Its parts that came from another device.
void runAsRow(ViewEngine& engine, Panel& row, const SharedScope& locals, const json& steps, json value,
              const MarkedParts& marked = {}) {
	const SharedScope scope = extend(locals, json{{"sculptValue", std::move(value)}});
	if(!marked.empty()) markVariable(*scope, "sculptValue", marked);
	try {
		static_cast<void>(engine.runner.runSteps(steps, row, emptyObject(), *scope, "sculpt"));
	} catch(const DocumentError& error) {
		engine.report(error.what());
	}
}

/// A gesture on a repeat's row, as Runtime::sculptRow() works it out.
struct RowGesture {
	ViewEngine* engine = nullptr;   ///< The runtime.
	Panel* row = nullptr;           ///< The row's panel.
	const Record* record = nullptr; ///< Its record.
	std::vector<Row> rows{};        ///< The template's rows, as built.
	std::size_t from = 0;           ///< The row's place among them.
	std::size_t to = 0;             ///< Its new place: @ref from for a removal.
	bool remove = false;            ///< Whether it is taken out.
	std::string name{};             ///< The template's id or type.
	std::string written{};          ///< What the gesture does, in words.
};

/// What a gesture on a row does, in words, naming the item it shows.
/// @param gesture The gesture.
/// @param item The item.
/// @return The words ("moved card 'Fix login' to place 1").
std::string said(const RowGesture& gesture, const json& item) {
	return gesture.remove ? "removed " + gesture.name + labelOf(item)
	                      : "moved " + gesture.name + labelOf(item) + " to place " + std::to_string(gesture.to + 1U);
}

/// The built rows of a row's template, with the row's place among them and a neighbour's.
/// @param gesture The gesture, its engine, row and record set; its rows and @ref RowGesture::from set.
/// @param repeat The template's repeat.
/// @param next The neighbour the row is dropped beside, or nullptr.
/// @return The neighbour's place, or std::nullopt if it isn't one of the rows.
std::optional<std::size_t> gatherRows(RowGesture& gesture, const CompiledRepeat& repeat, const Panel* next) {
	std::string prefix;
	static_cast<void>(rowNumber(gesture.record->path, prefix));
	std::optional<std::size_t> neighbour;
	for(const std::unique_ptr<Panel>& child : gesture.row->parent()->children()) {
		const Record* sibling = gesture.engine->reconciler.recordOf(child.get());
		std::string its;
		const std::optional<std::size_t> number = sibling ? rowNumber(sibling->path, its) : std::nullopt;
		if(!number || its != prefix || !sibling->locals) continue;
		const json* item = sibling->locals->find(repeat.item);
		if(!item) continue;
		if(child.get() == gesture.row) gesture.from = gesture.rows.size();
		if(child.get() == next) neighbour = gesture.rows.size();
		gesture.rows.push_back({.panel = child.get(), .record = sibling, .item = item, .listIndex = *number});
	}
	return neighbour;
}

/// Sets where a moved row goes, beside the neighbour it is dropped by.
/// @param gesture The gesture, its rows and @ref RowGesture::from set; its @ref RowGesture::to set.
/// @param neighbour The neighbour's place among the rows, or std::nullopt if it isn't one of them.
/// @param before Whether the row goes before the neighbour, else after it.
/// @return Why the row stays, or std::nullopt if it moves.
std::optional<RowSculpt> placeAt(RowGesture& gesture, std::optional<std::size_t> neighbour, bool before) {
	if(!neighbour)
		return RowSculpt{.row = true,
		                 .text = "A row of " + gesture.name + " stays among the rows of its list: drop it beside one."};
	if(before) gesture.to = *neighbour > gesture.from ? *neighbour - 1U : *neighbour;
	else gesture.to = *neighbour < gesture.from ? *neighbour + 1U : *neighbour;
	if(gesture.to == gesture.from) return RowSculpt{.row = true, .text = "It stays where it was."};
	return std::nullopt;
}

/// Runs steps as the gesture's row would.
/// @param gesture The gesture.
/// @param steps The steps; "{{sculptValue}}" is the value.
/// @param value The value.
/// @param marked Its parts that came from another device.
void runAsRow(const RowGesture& gesture, const json& steps, json value, const MarkedParts& marked = {}) {
	runAsRow(*gesture.engine, *gesture.row, gesture.record->locals, steps, std::move(value), marked);
}

/// The parts of a list another device wrote, as they lie once an item of it is taken out, or put at another place.
/// @param parts They, "/<position>/..." each, or "" for all of it.
/// @param from The item's place.
/// @param to Its new place among the others; std::nullopt when it is taken out.
/// @return They.
MarkedParts partsMoved(const MarkedParts& parts, std::size_t from, std::optional<std::size_t> to) {
	MarkedParts moved;
	for(const std::string& part : parts) {
		const std::size_t end = std::min(part.find('/', 1), part.size());
		std::size_t at = 0;
		if(part.empty() || std::from_chars(part.data() + 1, part.data() + end, at).ec != std::errc()) {
			moved.push_back(part);
			continue;
		}
		if(at == from && !to) continue;
		std::size_t place = at > from ? at - 1 : at; // among the others
		if(at == from) place = *to; // NOLINT(bugprone-unchecked-optional-access): one without has gone on above
		else if(to && place >= *to) ++place;
		moved.push_back("/" + std::to_string(place) + part.substr(end));
	}
	return moved;
}

/// Writes a row's gesture in a list of the state: the whole list set where it lies, the item moved or taken out.
/// @param gesture The gesture.
/// @param origin Where the row's item lies in the state ("/notes/2").
/// @return What became of it.
RowSculpt sculptStateRow(const RowGesture& gesture, const std::string& origin) {
	const std::string list = origin.substr(0, origin.rfind('/'));
	const std::string path = statePathOf(list);
	const json& state = gesture.engine->versions.state();
	const json::json_pointer pointer(list);
	if(path.empty() || !state.contains(pointer) || !state.at(pointer).is_array())
		return {
		    .row = true, .ask = true, .text = gesture.written + " (its list's place in the state isn't a plain path)"};
	json items = state.at(pointer);
	const std::size_t at = gesture.rows[gesture.from].listIndex;
	if(at >= items.size()) return {.row = true, .text = "Its list changed: try again."};
	json item = items[at]; // as the state holds it now: a row's variable is brought up to date when it is read
	const std::string done = said(gesture, item);
	items.erase(items.begin() + static_cast<std::ptrdiff_t>(at));
	std::optional<std::size_t> place;
	if(!gesture.remove) {
		place = std::min(gesture.rows[gesture.to].listIndex, items.size());
		items.insert(items.begin() + static_cast<std::ptrdiff_t>(*place), std::move(item));
	}
	const MarkedParts marked = partsMoved(gesture.engine->deviceWrites.marks().parts(list), at, place);
	const json expected = items;
	runAsRow(gesture, json::array({{{"set", path}, {"to", "{{sculptValue}}"}}}), std::move(items), marked);
	const json& now = gesture.engine->versions.state();
	if(!now.contains(pointer) || now.at(pointer) != expected)
		return {.row = true, .text = "The app's rules keep its list as it is."};
	return {.row = true, .written = true, .text = done + " (its list)"};
}

/// The stored records every row shows, in the rows' order, each with a number in its order field.
/// @param gesture The gesture.
/// @param collection The records' collection.
/// @param field Their order field.
/// @param records Set to the records.
/// @return true if every row shows one.
bool recordsOfRows(const RowGesture& gesture, const std::string& collection, const std::string& field,
                   std::vector<data::Record>& records) {
	const data::Store& store = gesture.engine->data.store();
	for(const Row& each : gesture.rows) {
		std::string its;
		std::optional<data::Record> held = recordOfItem(store, *each.item, its);
		if(!held || its != collection || !held->fields.contains(field) || !held->fields[field].is_number())
			return false;
		records.push_back(std::move(*held));
	}
	return true;
}

/// Writes a row's move among stored records: the records between its old and new place trade their order field's
/// values, so each place keeps its value and the record there takes it.
/// @param gesture The gesture.
/// @param collection The records' collection.
/// @param field Their order field.
/// @return What became of it.
RowSculpt reorderRecords(const RowGesture& gesture, const std::string& collection, const std::string& field) {
	std::vector<data::Record> records;
	if(!recordsOfRows(gesture, collection, field, records)) {
		std::string why = gesture.written + " (not every row is a record with its ";
		why += field;
		return {.row = true, .ask = true, .text = why + ")"};
	}
	std::vector<json> values;
	values.reserve(records.size());
	for(const data::Record& each : records) values.push_back(each.fields[field]);
	const bool rising = std::ranges::adjacent_find(values, std::greater_equal<>()) == values.end();
	const bool falling = std::ranges::adjacent_find(values, std::less_equal<>()) == values.end();
	if(!rising && !falling) {
		std::string why = gesture.written + " (its rows aren't shown in the order of their ";
		why += field;
		return {.row = true, .ask = true, .text = why + ")"};
	}
	std::vector<std::size_t> order(records.size()); // the rows' new order, as places of the rows now
	for(std::size_t k = 0; k < order.size(); ++k) order[k] = k;
	order.erase(order.begin() + static_cast<std::ptrdiff_t>(gesture.from));
	order.insert(order.begin() + static_cast<std::ptrdiff_t>(gesture.to), gesture.from);
	json steps = json::array();
	for(std::size_t k = 0; k < order.size(); ++k)
		if(order[k] != k)
			steps.push_back({{"update", collection}, {"id", records[order[k]].id}, {"fields", {{field, values[k]}}}});
	runAsRow(gesture, steps, nullptr);
	const data::Store& store = gesture.engine->data.store();
	for(std::size_t k = 0; k < order.size(); ++k) {
		const std::optional<data::Record> now = store.get(collection, records[order[k]].id);
		if(!now || now->fields.value(field, json()) != values[k])
			return {.row = true, .text = "The app's rules keep its records' " + field + " as it is."};
	}
	return {.row = true, .written = true, .text = gesture.written + " (its records)"};
}

/// Writes a row's gesture in the stored records the rows show: the record deleted, or ordered by its order field.
/// @param gesture The gesture.
/// @return What became of it.
RowSculpt sculptRecordRow(const RowGesture& gesture) {
	const data::Store& store = gesture.engine->data.store();
	std::string collection;
	const std::optional<data::Record> moved = recordOfItem(store, *gesture.rows[gesture.from].item, collection);
	if(!moved)
		return {.row = true, .ask = true, .text = gesture.written + " (its rows come from a value the app computes)"};
	if(gesture.remove) {
		runAsRow(gesture, json::array({{{"delete", collection}, {"id", "{{sculptValue}}"}}}), moved->id);
		if(store.get(collection, moved->id)) return {.row = true, .text = "The app's rules keep that record."};
		return {.row = true, .written = true, .text = gesture.written + " (its records)"};
	}
	const std::string field = orderFieldOf(store, collection);
	if(field.empty())
		return {.row = true,
		        .ask = true,
		        .text =
		            gesture.written + " (its records have no field that orders them: order, position, rank or index)"};
	return reorderRecords(gesture, collection, field);
}

} // namespace

RowSculpt Runtime::sculptRow(Panel& row, const Panel* before, const Panel* after, bool remove) {
	ViewEngine& engine = this->engine();
	const Record* record = engine.reconciler.recordOf(&row);
	if(!record || !record->node || !record->locals || !row.parent()) return {};
	const std::optional<CompiledRepeat>& repeated = record->node->repeat;
	if(!repeated) return {};
	const CompiledRepeat& repeat = *repeated;
	std::string prefix;
	if(!rowNumber(record->path, prefix)) return {};
	RowGesture gesture{
	    .engine = &engine, .row = &row, .record = record, .from = row.parent()->children().size(), .remove = remove};
	const std::optional<std::size_t> neighbour = gatherRows(gesture, repeat, before != nullptr ? before : after);
	if(gesture.from >= gesture.rows.size()) return {};
	gesture.name = record->node->own.value("id", record->node->own.value("type", std::string("row")));
	gesture.to = gesture.from;
	if(!remove)
		if(std::optional<RowSculpt> refused = placeAt(gesture, neighbour, before != nullptr))
			return std::move(*refused);
	gesture.written = said(gesture, *gesture.rows[gesture.from].item);
	const std::string* origin = record->locals->originOf(repeat.item);
	if(origin && !origin->starts_with("/~")) return sculptStateRow(gesture, *origin);
	return sculptRecordRow(gesture);
}

} // namespace affresco::format
