/// @file
/// The kind of a collection and its fields' types (ShapeInference.hpp, "Infer.cpp"). The evidence is read strongest
/// first: the data model of the records the items are, then the `stateTypes` type of the items, then the values of a
/// sample of them. A declared text may still be refined by its values (a picture, a date, one of few values); a
/// declared number never becomes a date, and a text that isn't a picture never becomes one.

#include "ShapeInference.hpp"

#include "affresco/render/CivilDate.hpp"
#include "StateTypes.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <ranges>
#include <string_view>
#include <unordered_set>

namespace affresco::format::shapes {

namespace {

/// The most distinct values a field read from its values may have to be an Enum.
constexpr std::size_t enumMostValues = 12;
/// The fewest items a field read from its values must have a value in (not an empty text) to be an Enum.
constexpr std::size_t enumFewestItems = 4;
/// An integer above this, in a field named like a time, is milliseconds since 1970.
constexpr double timeMilliseconds = 1e9;

/// The extensions of a picture's file, lowercase.
constexpr std::array<std::string_view, 8> imageExtensions{".png",  ".jpg", ".jpeg", ".gif",
                                                          ".webp", ".svg", ".bmp",  ".avif"};
/// The words that name a time, as the last word of a field's name ("playedAt", "updated").
constexpr std::array<std::string_view, 9> timeWords{"at",      "time",   "date",     "when",     "created",
                                                    "updated", "played", "modified", "timestamp"};

/// A text in lowercase (ASCII).
/// @param text The text.
/// @return It in lowercase.
std::string lowercase(std::string_view text) {
	std::string lower(text);
	std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return lower;
}

/// The last word of a field's name, in lowercase: "lastPlayed" → "played", "due_date" → "date".
/// @param name The name.
/// @return The word.
std::string lastWord(std::string_view name) {
	std::size_t start = 0;
	for(std::size_t i = 1; i < name.size(); ++i) {
		const auto c = static_cast<unsigned char>(name[i]);
		if(name[i] == '_' || name[i] == '-') start = i + 1;
		else if(std::isupper(c) != 0 && std::isupper(static_cast<unsigned char>(name[i - 1])) == 0) start = i;
	}
	return lowercase(name.substr(std::min(start, name.size())));
}

/// Tells whether a field's name reads as a time.
/// @param name The name.
/// @return Whether its last word is a time word.
bool namesTime(std::string_view name) { return std::ranges::find(timeWords, lastWord(name)) != timeWords.end(); }

/// A field's type from a data model's field.
/// @param field The model's field.
/// @param typed Gets the type and, for an Enum, its values.
void fromModel(const data::Field& field, ShapeField& typed) {
	using data::FieldType;
	switch(field.type) {
	case FieldType::String:
		typed.type = ShapeFieldType::Text;
		break;
	case FieldType::Number:
		typed.type = ShapeFieldType::Number;
		break;
	case FieldType::Integer:
		typed.type = ShapeFieldType::Integer;
		break;
	case FieldType::Boolean:
		typed.type = ShapeFieldType::Boolean;
		break;
	case FieldType::Date:
		typed.type = ShapeFieldType::Date;
		break;
	case FieldType::DateTime:
		typed.type = ShapeFieldType::DateTime;
		break;
	case FieldType::Enum:
		typed.type = ShapeFieldType::Enum;
		for(const std::string& value : field.values | std::views::take(ShapeField::maxEnumValues))
			typed.values.emplace_back(value);
		break;
	case FieldType::Reference:
		typed.type = ShapeFieldType::Reference;
		break;
	case FieldType::List:
		typed.type = ShapeFieldType::List;
		break;
	case FieldType::Object:
	case FieldType::Map:
		typed.type = ShapeFieldType::Object;
		break;
	}
}

/// The one kind of value a `stateTypes` type declares, null aside: `"type": "string"` or `["string", "null"]`.
/// @param declared The type's `type`.
/// @return The kind, empty for none or more than one.
std::string declaredKind(const json& declared) {
	if(declared.is_string()) return declared.get<std::string>();
	std::string kind;
	if(!declared.is_array()) return kind;
	for(const json& one : declared) {
		if(!one.is_string() || one == "null") continue;
		if(!kind.empty()) return {}; // more than one kind: the values decide
		kind = one.get<std::string>();
	}
	return kind;
}

/// A field's type from a `stateTypes` type, if it declares one kind of value (null aside).
/// @param type The type.
/// @param typed Gets the type and, for an Enum, its values.
/// @return Whether it declared one.
bool fromStateType(const json& type, ShapeField& typed) {
	if(!type.is_object()) return false;
	if(const auto values = type.find("enum"); values != type.end() && values->is_array()) {
		typed.type = ShapeFieldType::Enum;
		for(const json& value : *values)
			if(!value.is_null() && typed.values.size() < ShapeField::maxEnumValues) typed.values.push_back(value);
		return true;
	}
	const auto declared = type.find("type");
	if(declared == type.end()) return false;
	const std::string kind = declaredKind(*declared);
	if(kind == "string") typed.type = ShapeFieldType::Text;
	else if(kind == "number") typed.type = ShapeFieldType::Number;
	else if(kind == "integer") typed.type = ShapeFieldType::Integer;
	else if(kind == "boolean") typed.type = ShapeFieldType::Boolean;
	else if(kind == "array") typed.type = ShapeFieldType::List;
	else if(kind == "object") typed.type = ShapeFieldType::Object;
	else return false;
	return true;
}

/// The values of one field over the sampled items, nulls left out.
/// @param items The items.
/// @param name The field.
/// @return Its values.
std::vector<const json*> valuesOf(const json& items, const std::string& name) {
	std::vector<const json*> values;
	for(const json& item : items | std::views::take(sampleSize)) {
		if(!item.is_object()) continue;
		if(const auto value = item.find(name); value != item.end() && !value->is_null()) values.push_back(&*value);
	}
	return values;
}

/// Refines a text field from its values: a picture, a date, a date with a time, or one of few values.
/// @param values Its values.
/// @param typed The field; gets the type and, for an Enum, its values.
void refineText(std::span<const json* const> values, ShapeField& typed) {
	if(values.empty() || !std::ranges::all_of(values, [](const json* value) { return value->is_string(); })) return;
	const auto text = [](const json* value) -> std::string_view { return value->get_ref<const std::string&>(); };
	if(std::ranges::all_of(values, [&](const json* value) { return isImageText(text(value)); })) {
		typed.type = ShapeFieldType::Image;
		return;
	}
	if(std::ranges::all_of(values, [&](const json* value) { return isDateText(text(value)); })) {
		typed.type = ShapeFieldType::Date;
		return;
	}
	if(std::ranges::all_of(values,
	                       [&](const json* value) { return isDateText(text(value)) || isDateTimeText(text(value)); })) {
		typed.type = ShapeFieldType::DateTime;
		return;
	}
	if(typed.type == ShapeFieldType::Enum) return;
	std::vector<std::string_view> distinct;
	std::size_t written = 0; // the values that aren't empty: an empty text says nothing
	for(const json* value : values) {
		if(text(value).empty()) continue;
		++written;
		if(std::ranges::find(distinct, text(value)) == distinct.end()) distinct.push_back(text(value));
		if(distinct.size() > enumMostValues) return;
	}
	// Too few, or not each value twice on average: names and sentences, which repeat by chance, are no Enum
	if(written < enumFewestItems || distinct.size() * 2 > written) return;
	typed.type = ShapeFieldType::Enum;
	for(const std::string_view value : distinct) typed.values.emplace_back(value);
}

/// A field's type from its values alone.
/// @param values Its values.
/// @param typed The field; gets the type.
void fromValues(std::span<const json* const> values, ShapeField& typed) {
	const auto every = [&](auto test) { return !values.empty() && std::ranges::all_of(values, test); };
	if(every([](const json* value) { return value->is_boolean(); })) typed.type = ShapeFieldType::Boolean;
	else if(every([](const json* value) { return value->is_number_integer(); })) {
		const bool time = namesTime(typed.name) && std::ranges::any_of(values, [](const json* value) {
			                  return value->get<double>() > timeMilliseconds;
		                  });
		typed.type = time ? ShapeFieldType::DateTime : ShapeFieldType::Integer;
	} else if(every([](const json* value) { return value->is_number(); })) typed.type = ShapeFieldType::Number;
	else if(every([](const json* value) { return value->is_array(); })) typed.type = ShapeFieldType::List;
	else if(every([](const json* value) { return value->is_object(); })) typed.type = ShapeFieldType::Object;
	else {
		typed.type = ShapeFieldType::Text;
		refineText(values, typed);
	}
}

/// Tells whether a field's type is a number's.
/// @param type The type.
/// @return Whether it is Number or Integer.
bool isNumber(ShapeFieldType type) noexcept {
	return type == ShapeFieldType::Number || type == ShapeFieldType::Integer;
}

/// The names of a series' axis, besides a date's or a whole number's, lowercase.
constexpr std::array<std::string_view, 11> axisNames{"day",  "date", "hour",  "week",  "month", "year",
                                                     "time", "x",    "label", "index", "period"};

/// Tells whether a field can be a series' axis: a date, a whole number, or a text named like an axis.
/// @param field The field.
/// @return Whether it can.
bool isAxis(const ShapeField& field) {
	switch(field.type) {
	case ShapeFieldType::Date:
	case ShapeFieldType::DateTime:
	case ShapeFieldType::Integer:
		return true;
	case ShapeFieldType::Text:
	case ShapeFieldType::Enum:
		return std::ranges::find(axisNames, lowercase(field.name)) != axisNames.end();
	default:
		return false;
	}
}

/// The fields the data store writes on each of its records, which say nothing of what a record holds.
constexpr std::array<std::string_view, 3> storeFields{"id", "created", "updated"};

/// Tells whether a record's fields are a number by an axis (the store's own fields aside): a series.
/// @param fields The fields.
/// @return Whether they are.
bool isSeriesRecord(std::span<const TypedField> fields) {
	std::vector<const ShapeField*> held; // the fields besides the store's
	for(const TypedField& typed : fields)
		if(std::ranges::find(storeFields, typed.field.name) == storeFields.end()) held.push_back(&typed.field);
	if(held.size() != 2) return false;
	const ShapeField& first = *held[0];
	const ShapeField& second = *held[1];
	return (isAxis(first) && isNumber(second.type) && first.type != ShapeFieldType::Integer) ||
	       (isAxis(second) && isNumber(first.type) && second.type != ShapeFieldType::Integer) ||
	       (first.type == ShapeFieldType::Integer && second.type == ShapeFieldType::Number);
}

/// A field of an item.
/// @param item The item (an object).
/// @param name The field's name.
/// @return Its value, or nullptr if the item has none.
const json* fieldOf(const json& item, const char* name) {
	const auto value = item.find(name);
	return value == item.end() ? nullptr : &*value;
}

/// Tells whether a value is a text written as an action's name. It starts with a letter or an underscore, goes on with
/// letters, digits, underscores, hyphens and full stops, and is at most 256 bytes.
/// @param value The value.
/// @return Whether it is.
bool isActionName(const json* value) {
	if(!value || !value->is_string()) return false;
	const std::string& text = value->get_ref<const std::string&>();
	const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; };
	return !text.empty() && text.size() <= 256 && letter(text.front()) && std::ranges::all_of(text, [&](char c) {
		return letter(c) || std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '.';
	});
}

/// Tells whether an item is a separator of a menu: `separator` is true.
/// @param item The item.
/// @return Whether it is.
bool isSeparator(const json& item) {
	const json* separator = item.is_object() ? fieldOf(item, "separator") : nullptr;
	return separator && separator->is_boolean() && separator->get<bool>();
}

/// Tells whether an item has a field holding a value of a kind.
/// @param item The item (an object).
/// @param name The field's name.
/// @param kind The kind of value.
/// @return Whether it has.
bool hasFieldOf(const json& item, const char* name, json::value_t kind) {
	const json* value = fieldOf(item, name);
	return value && value->type() == kind;
}

/// Tells whether an item is a command of the `commands` variable (an action's `name`, a `category` and `enabled`) or a
/// key of the `keybindings` variable (`key`, `scope` and `command`).
/// @param item The item (an object).
/// @return Whether it is.
bool isCommandOrKey(const json& item) {
	if(isActionName(fieldOf(item, "name")) && hasFieldOf(item, "category", json::value_t::string) &&
	   hasFieldOf(item, "enabled", json::value_t::boolean))
		return true;
	return hasFieldOf(item, "key", json::value_t::string) && hasFieldOf(item, "scope", json::value_t::string) &&
	       item.contains("command");
}

bool isActingEntry(const json& item, bool nested);

/// Tells whether an item is an entry of a menu or a bar that does nothing of its own: a title and only the fields of
/// an entry (`icon`, `enabled`, `checked`, `keyLabel`, `key`, `detail`, `group`, `keepOpen`, `default`, `with`, and a
/// `run`, `submenu` or `separator` that doesn't act), as a disabled entry or a dialog's button that only closes it.
/// @param item The item.
/// @return Whether it is.
bool isPlainEntry(const json& item) {
	static constexpr std::array<std::string_view, 14> fields = {"title", "icon",   "enabled", "checked",  "keyLabel",
	                                                            "key",   "detail", "group",   "keepOpen", "default",
	                                                            "with",  "run",    "submenu", "separator"};
	const json* title = item.is_object() ? fieldOf(item, "title") : nullptr;
	return title && title->is_string() && std::ranges::all_of(item.items(), [](const auto& field) {
		       return std::ranges::find(fields, field.key()) != fields.end();
	       });
}

/// Tells whether every one of the first sampleSize items is an entry of the app's commands, and one of them acts.
/// @param items The items.
/// @param nested Whether they lie in an entry already: then a menu's `items` and a match's `item` are no entries.
/// @return Whether they are.
bool areCommandEntries(const json& items, bool nested) {
	if(!items.is_array() || items.empty()) return false;
	const auto sample = items | std::views::take(sampleSize);
	const auto acts = [&](const json& item) { return isActingEntry(item, nested); };
	return std::ranges::all_of(
	           sample, [&](const json& item) { return isSeparator(item) || isPlainEntry(item) || acts(item); }) &&
	       std::ranges::any_of(sample, acts);
}

/// Tells whether an item is an entry of the app's commands that acts: an item of a menu or a bar, which runs an action
/// (`run`) or opens a submenu (`submenu`); a command of the `commands` variable (`name`, `category` and `enabled`); a
/// key of the `keybindings` variable (`key`, `scope` and `command`); a menu of a bar, whose `items` are entries; or a
/// match of a palette, whose `item` is one.
/// @param item The item.
/// @param nested Whether it lies in an entry already: then it is no menu of a bar or match of a palette.
/// @return Whether it is.
bool isActingEntry(const json& item, bool nested) {
	if(!item.is_object()) return false;
	if(isActionName(fieldOf(item, "run")) || hasFieldOf(item, "submenu", json::value_t::array) || isCommandOrKey(item))
		return true;
	if(nested) return false;
	if(const json* items = fieldOf(item, "items"); items && areCommandEntries(*items, true)) return true;
	const json* match = fieldOf(item, "item");
	return match && isActingEntry(*match, true);
}

} // namespace

bool isImageText(std::string_view text) {
	if(text.starts_with("asset:") || text.starts_with("data:image/")) return true;
	const std::string_view path = text.substr(0, text.find_first_of("?#"));
	return std::ranges::any_of(imageExtensions, [&](std::string_view extension) {
		if(path.size() <= extension.size()) return false;
		const std::string_view end = path.substr(path.size() - extension.size());
		return std::ranges::equal(end, extension, [](char a, char b) {
			return std::tolower(static_cast<unsigned char>(a)) == static_cast<unsigned char>(b);
		});
	});
}

bool isDateText(std::string_view text) noexcept { return text.size() == 10 && parseIsoDate(text); }

bool isDateTimeText(std::string_view text) noexcept {
	return text.size() > 10 && (text[10] == 'T' || text[10] == ' ') && parseIsoDate(text);
}

bool isCollection(const json& items) {
	if(!items.is_array() || items.empty()) return false;
	return std::ranges::all_of(items, [](const json& item) { return item.is_object(); }) ||
	       std::ranges::all_of(items, [](const json& item) { return item.is_number(); });
}

bool isCommandList(const json& items) { return areCommandEntries(items, false); }

std::vector<TypedField> fieldsOf(const json& items, const Evidence& evidence) {
	std::vector<TypedField> fields;
	std::unordered_set<std::string_view> seen; // names held by the items, which outlive it
	for(const json& item : items | std::views::take(sampleSize)) {
		if(!item.is_object()) continue;
		for(const auto& [name, value] : item.items()) {
			if(fields.size() == mostFields) break;
			if(seen.insert(name).second) fields.push_back({.field = {.name = name}});
		}
	}
	for(TypedField& typed : fields) {
		ShapeField& field = typed.field;
		const std::vector<const json*> values = valuesOf(items, field.name);
		if(evidence.model) {
			if(const auto declared = evidence.model->fields.find(field.name);
			   declared != evidence.model->fields.end()) {
				fromModel(declared->second, field);
				typed.declared = true;
			}
		}
		if(!typed.declared && evidence.itemType) {
			if(const json* type = typeInside(*evidence.itemType, &field.name))
				typed.declared = fromStateType(*type, field);
		}
		if(!typed.declared) fromValues(values, field);
		else if(field.type == ShapeFieldType::Text || field.type == ShapeFieldType::Enum) refineText(values, field);
	}
	return fields;
}

ShapeKind kindOf(const json& items, std::span<const TypedField> fields) {
	if(!items.is_array() || items.empty()) return ShapeKind::Records;
	if(std::ranges::all_of(items, [](const json& item) { return item.is_number(); })) return ShapeKind::Series;
	const bool hasChildren = std::ranges::any_of(items | std::views::take(sampleSize), [](const json& item) {
		const auto children = item.find("children");
		return item.is_object() && children != item.end() && children->is_array();
	});
	if(hasChildren) return ShapeKind::Tree;
	return isSeriesRecord(fields) ? ShapeKind::Series : ShapeKind::Records;
}

} // namespace affresco::format::shapes
