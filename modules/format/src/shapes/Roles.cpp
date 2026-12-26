/// @file
/// The roles a collection's fields play (ShapeInference.hpp, "Roles.cpp"): the format's roles' matchers, registered
/// through the registry like any application's, and the choice of one field per role. A matcher needs the right type
/// first and the right name second: an integer named "at" is no date, and an "icon" that isn't a picture no image.

#include "ShapeInference.hpp"

#include "Expression.hpp"
#include "Library.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <ranges>
#include <tuple>

namespace affresco::format::shapes {

namespace {

/// How a format role matches: the names that suggest it, and the types its field may have.
struct RoleSpec {
	std::string_view role;                   ///< The role (shapeRoles).
	std::span<const std::string_view> names; ///< The names that suggest it, lowercase, the strongest first.
	std::span<const ShapeFieldType> types;   ///< The types its field may have.
	bool anyName = false;                    ///< Whether any name will do (the type alone decides).
};

using enum ShapeFieldType;

/// The names that suggest a title.
constexpr std::array<std::string_view, 5> titleNames{"title", "name", "label", "subject", "summary"};
/// The names that suggest a description.
constexpr std::array<std::string_view, 4> descriptionNames{"description", "body", "notes", "details"};
/// The names that suggest a date.
constexpr std::array<std::string_view, 9> dateNames{"due",        "date", "when",   "day",    "deadline",
                                                    "lastplayed", "at",   "played", "release"};
/// The names that suggest a start.
constexpr std::array<std::string_view, 3> startNames{"start", "from", "begin"};
/// The names that suggest an end.
constexpr std::array<std::string_view, 4> endNames{"end", "to", "until", "target"};
/// The names that suggest a status.
constexpr std::array<std::string_view, 7> statusNames{"status", "state",  "stage",   "column",
                                                      "lane",   "health", "presence"};
/// The names that suggest a priority.
constexpr std::array<std::string_view, 3> priorityNames{"priority", "severity", "urgency"};
/// The names that suggest a person.
constexpr std::array<std::string_view, 8> personNames{"who",  "assignee", "owner", "author",
                                                      "lead", "person",   "user",  "friend"};
/// The names that suggest a place.
constexpr std::array<std::string_view, 6> placeNames{"place", "location", "city", "country", "room", "address"};
/// The names that suggest an image.
constexpr std::array<std::string_view, 7> imageNames{"image", "cover", "art", "avatar", "thumbnail", "picture", "icon"};
/// The names that suggest an amount.
constexpr std::array<std::string_view, 7> amountNames{"amount", "price", "total", "points", "cost", "kwh", "hours"};
/// The names that suggest a progress.
constexpr std::array<std::string_view, 2> progressNames{"progress", "completion"};
/// The names that suggest tags.
constexpr std::array<std::string_view, 4> tagsNames{"tags", "labels", "genres", "categories"};

/// The types a text's role takes.
constexpr std::array<ShapeFieldType, 1> textTypes{Text};
/// The types a date's role takes.
constexpr std::array<ShapeFieldType, 2> dateTypes{Date, DateTime};
/// The types a status takes.
constexpr std::array<ShapeFieldType, 1> enumTypes{Enum};
/// The types a priority takes.
constexpr std::array<ShapeFieldType, 2> priorityTypes{Enum, Integer};
/// The types a person takes.
constexpr std::array<ShapeFieldType, 3> personTypes{Text, Enum, Reference};
/// The types a place takes.
constexpr std::array<ShapeFieldType, 2> placeTypes{Text, Enum};
/// The types an image takes.
constexpr std::array<ShapeFieldType, 1> imageTypes{Image};
/// The types an amount or a progress takes.
constexpr std::array<ShapeFieldType, 2> numberTypes{Number, Integer};
/// The types tags take.
constexpr std::array<ShapeFieldType, 1> listTypes{List};
/// The types a reference takes.
constexpr std::array<ShapeFieldType, 1> referenceTypes{Reference};

/// The format's roles, in shapeRoles' order.
constexpr std::array<RoleSpec, 14> specs{{
    {"title", titleNames, textTypes},
    {"description", descriptionNames, textTypes},
    {"date", dateNames, dateTypes},
    {"start", startNames, dateTypes},
    {"end", endNames, dateTypes},
    {"status", statusNames, enumTypes},
    {"priority", priorityNames, priorityTypes},
    {"person", personNames, personTypes},
    {"place", placeNames, placeTypes},
    {"image", imageNames, imageTypes},
    {"amount", amountNames, numberTypes},
    {"progress", progressNames, numberTypes},
    {"tags", tagsNames, listTypes},
    {"reference", {}, referenceTypes, true},
}};

/// The words of a field's name, lowercase: "lastPlayed" → {"last", "played"}, "due_date" → {"due", "date"}.
/// @param name The name.
/// @return Its words.
std::vector<std::string> wordsOf(std::string_view name) {
	std::vector<std::string> words(1);
	for(std::size_t i = 0; i < name.size(); ++i) {
		const auto c = static_cast<unsigned char>(name[i]);
		if(name[i] == '_' || name[i] == '-' || name[i] == ' ') {
			if(!words.back().empty()) words.emplace_back();
			continue;
		}
		if(std::isupper(c) != 0 && i > 0 && std::isupper(static_cast<unsigned char>(name[i - 1])) == 0 &&
		   !words.back().empty())
			words.emplace_back();
		words.back() += static_cast<char>(std::tolower(c));
	}
	if(words.back().empty()) words.pop_back();
	return words;
}

/// The words a field's name ends with that say how it is stored, not what it means ("dueDate", "coverUrl").
constexpr std::array<std::string_view, 10> storageWords{"date", "time", "at",  "on",   "ms",
                                                        "url",  "src",  "uri", "path", "id"};

/// How strongly a field's name suggests a role: 3 for one of its names, whole or with a storage word after it
/// ("due", "dueDate"); 2 when its last word is one ("lastPlayed", "eventDate"); 1 when another of its words is; else 0.
/// @param name The field's name.
/// @param names The role's names.
/// @return The strength.
int nameStrength(std::string_view name, std::span<const std::string_view> names) {
	const auto named = [&](std::string_view word) { return std::ranges::find(names, word) != names.end(); };
	std::vector<std::string> words = wordsOf(name);
	if(words.empty()) return 0;
	std::string whole;
	for(const std::string& word : words) whole += word;
	if(named(whole)) return 3;
	while(words.size() > 1 && std::ranges::find(storageWords, words.back()) != storageWords.end()) words.pop_back();
	std::string stem;
	for(const std::string& word : words) stem += word;
	if(named(stem)) return 3;
	// A short word ("at", "to") suggests a role only as the whole name: "createdAt" is no due date
	const std::vector<std::string> all = wordsOf(name);
	const auto suggests = [&](const std::string& word) { return word.size() > 2 && named(word); };
	if(suggests(all.back()) || suggests(words.back())) return 2;
	return std::ranges::any_of(all, suggests) ? 1 : 0;
}

/// A format role's spec.
/// @param role The role.
/// @return Its spec, or nullptr for an application's role.
const RoleSpec* specOf(std::string_view role) {
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto found = std::ranges::find(specs, role, &RoleSpec::role);
	return found == specs.end() ? nullptr : &*found;
}

/// Tells whether a field plays a format role, by its type and its name.
/// @param spec The role.
/// @param field The field.
/// @return Whether it does.
bool matches(const RoleSpec& spec, const ShapeField& field) {
	if(std::ranges::find(spec.types, field.type) == spec.types.end()) return false;
	return spec.anyName || nameStrength(field.name, spec.names) > 0;
}

/// One field that plays one role, and how strongly.
struct Candidate {
	std::size_t role = 0;  ///< The role's place in the registry.
	std::size_t field = 0; ///< The field's place.
	bool declared = false; ///< Whether its type is declared.
	int strength = 0;      ///< How strongly its name suggests the role.
};

} // namespace

void registerBuiltInRoles(Shapes& shapes) {
	for(const RoleSpec& spec : specs)
		shapes.registerRole(std::string(spec.role), [&spec](const ShapeField& field) { return matches(spec, field); });
}

std::map<std::string, std::string, std::less<>> assignRoles(const Shapes& shapes, std::vector<TypedField>& fields) {
	const std::vector<std::string> roles = shapes.roleNames();
	std::vector<Candidate> candidates;
	for(std::size_t r = 0; r < roles.size(); ++r) {
		const RoleMatcher* matcher = shapes.matcherOf(roles[r]);
		if(!matcher) continue;
		const RoleSpec* spec = specOf(roles[r]);
		for(std::size_t f = 0; f < fields.size(); ++f) {
			if(!(*matcher)(fields[f].field)) continue;
			const int strength = spec && !spec->anyName ? nameStrength(fields[f].field.name, spec->names) : 0;
			candidates.push_back({r, f, fields[f].declared, std::max(strength, 1)});
		}
	}
	// The strongest first: a declared type, then the stronger name, then the earlier field, then the earlier role
	std::ranges::stable_sort(candidates, [](const Candidate& a, const Candidate& b) {
		return std::tuple(!a.declared, -a.strength, a.field, a.role) <
		       std::tuple(!b.declared, -b.strength, b.field, b.role);
	});
	std::map<std::string, std::string, std::less<>> assigned;
	for(const Candidate& candidate : candidates) {
		ShapeField& field = fields[candidate.field].field;
		if(!field.role.empty() || assigned.contains(roles[candidate.role])) continue;
		field.role = roles[candidate.role];
		assigned.emplace(field.role, field.name);
	}
	return assigned;
}

namespace {

/// How many nodes of a row viewRoles() reads at most: a row is a handful of nodes, a larger one is read in part.
constexpr std::size_t mostViewNodes = 256;

/// Tells whether a value a node writes changes with its row: an expression, a text with one in it, or an operator
/// (as a program writes it).
/// @param value The value.
/// @return Whether it does.
bool isRowValue(const json& value) {
	return value.is_string() ? value.get_ref<const std::string&>().contains("{{") : isDynamic(value);
}

/// The text a node shows that changes with its row: its `text`, else its first run's, else its `label` (the name a
/// container gives the row).
/// @param node The node, as written.
/// @return It, or nullptr for none.
const json* rowText(const json& node) {
	if(const auto text = node.find("text"); text != node.end() && isRowValue(*text)) return &*text;
	if(const auto runs = node.find("runs"); runs != node.end() && runs->is_array())
		for(const json& run : *runs)
			if(run.is_object())
				if(const auto text = run.find("text"); text != run.end() && isRowValue(*text)) return &*text;
	if(const auto label = node.find("label"); label != node.end() && isRowValue(*label)) return &*label;
	return nullptr;
}

/// The picture an image node shows that changes with its row: its `file`, or its named image (`source`) as the
/// object `{source}` lenses draw a named image from.
/// @param node The image node.
/// @return The value to evaluate, or null for none.
json rowPicture(const json& node) {
	if(const auto file = node.find("file"); file != node.end() && isRowValue(*file)) return *file;
	const auto source = node.find("source");
	if(source == node.end() || !isRowValue(*source)) return nullptr;
	if(!source->is_string()) return json{{"source", *source}}; // an operator: evaluated inside the object
	const std::string_view written = source->get_ref<const std::string&>();
	if(!written.starts_with("{{") || !written.ends_with("}}")) return json{{"source", *source}};
	const std::string_view inner = written.substr(2, written.size() - 4);
	if(inner.contains("{{") || inner.contains("}}")) return json{{"source", *source}};
	return "{{ {source: (" + std::string(inner) + ")} }}";
}

/// What viewRoles() found so far.
struct ViewFound {
	json title{};         ///< The first text, or null.
	json image{};         ///< The first picture, or null.
	std::size_t left = 0; ///< How many more nodes it may read.
};

/// Whether a reading of what a node draws leaves it out: it uses a component, is drawn elsewhere (`snapshot`,
/// `overlay`), is hidden, or repeats where a repeat is no part of it.
/// @param node The node, as written.
/// @param repeats Whether a node that repeats is left out.
/// @return true if it is.
bool isLeftOut(const json& node, bool repeats) {
	return (repeats && node.contains("repeat")) || node.contains("use") || node.contains("snapshot") ||
	       node.contains("overlay") || node.value("visible", json(true)) == json(false);
}

/// Reads what a node of a row draws itself, not its children: its text and, for an image, its picture, each where
/// none was found yet.
/// @param node The node, as written.
/// @param found Gets what it shows.
void readOwn(const json& node, ViewFound& found) {
	if(found.title.is_null())
		if(const json* text = rowText(node)) found.title = *text;
	if(found.image.is_null() && node.value("type", json("")) == json("image")) found.image = rowPicture(node);
}

/// Reads a node of a row, depth first, for its first text and its first picture. A node shown for some rows only
/// (`when`) is read only for its children; one that repeats, uses a component, is drawn elsewhere (`snapshot`,
/// `overlay`) or is hidden is left out.
/// @param node The node, as written.
/// @param top Whether it is the row's own node.
/// @param found Gets what it shows.
void readView(const json& node, bool top, ViewFound& found) {
	if(!node.is_object() || found.left == 0 || (!found.title.is_null() && !found.image.is_null())) return;
	--found.left;
	if(isLeftOut(node, !top)) return;
	const auto children = node.find("children");
	const bool leaf = children == node.end() || !children->is_array() || children->empty();
	if(leaf && node.contains("when")) return;
	readOwn(node, found);
	if(!leaf)
		for(const json& child : *children) readView(child, false, found);
}

/// Tells whether a key names a handler: `on` and a capital (`onClick`, `onPress`).
/// @param key The key.
/// @return Whether it does.
bool isHandlerKey(std::string_view key) {
	return key.size() > 2 && key.starts_with("on") && key[2] >= 'A' && key[2] <= 'Z';
}

/// The text a node written out shows: its `text`, else its first run's (a run written as a text, or its `text`),
/// else its `label`.
/// @param node The node, as written.
/// @return It, or nullptr for none.
const json* shownText(const json& node) {
	if(const auto text = node.find("text"); text != node.end() && !text->is_null()) return &*text;
	if(const auto runs = node.find("runs"); runs != node.end() && runs->is_array())
		for(const json& run : *runs) {
			if(run.is_string() && !run.get_ref<const std::string&>().empty()) return &run;
			if(run.is_object())
				if(const auto text = run.find("text"); text != run.end() && !text->is_null()) return &*text;
		}
	if(const auto label = node.find("label"); label != node.end() && !label->is_null()) return &*label;
	return nullptr;
}

/// The picture an image node written out draws: its `file`, else its named image (`source`), as lenses draw one.
/// @param node The node, as written.
/// @return It, or null for a node that is no image or draws none.
json writtenPicture(const json& node) {
	if(node.value("type", json("")) != json("image")) return nullptr;
	if(const auto file = node.find("file"); file != node.end() && !file->is_null()) return *file;
	if(const auto source = node.find("source"); source != node.end() && !source->is_null())
		return json{{"source", *source}};
	return nullptr;
}

/// Reads a node written out, depth first, for the texts and the picture it draws (writtenItem()): the first text is
/// the title, the second the description, the first image the picture. A text said again (a part's label, then the
/// text it draws) counts once; a hidden node, or one drawn elsewhere, is left out.
/// @param node The node, as written.
/// @param item Gets the values.
/// @param left How many more nodes it may read.
void readWritten(const json& node, json& item, std::size_t& left) {
	if(!node.is_object() || left == 0 || item.size() == 3U) return;
	--left;
	if(isLeftOut(node, true)) return;
	if(const json* text = shownText(node); text && item.value("title", json()) != *text) { // said again, not new
		if(!item.contains("title")) item["title"] = *text;
		else if(!item.contains("description")) item["description"] = *text;
	}
	if(!item.contains("image"))
		if(json picture = writtenPicture(node); !picture.is_null()) item["image"] = std::move(picture);
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(const json& child : *children) readWritten(child, item, left);
}

/// The node of the component a node uses: the document's own component of that name, else the library's.
/// @param node The node, as written.
/// @param document The document.
/// @return It, or nullptr for a node that uses none, or a component with no node.
const json* usedNode(const json& node, const json& document) {
	const auto use = node.find("use");
	if(use == node.end() || !use->is_string()) return nullptr;
	const std::string& name = use->get_ref<const std::string&>();
	const auto components = document.find("components");
	const bool own = components != document.end() && components->is_object() && components->contains(name);
	const json* component = own ? &components->at(name) : libraryComponent(name);
	if(!component || !component->is_object()) return nullptr;
	const auto root = component->find("node");
	return root != component->end() ? &*root : nullptr;
}

/// Whether a node written out has a handler of its own (isHandlerKey()) that does something.
/// @param node The node, as written, or nullptr.
/// @return true if it has.
bool hasHandler(const json* node) {
	return node && node->is_object() && std::ranges::any_of(node->items(), [](const auto& entry) {
		       return isHandlerKey(entry.key()) && !entry.value().is_null();
	       });
}

} // namespace

WrittenItem writtenItem(const json& node, const json& document) {
	WrittenItem read;
	if(!node.is_object()) return read;
	read.acts = hasHandler(&node) || hasHandler(usedNode(node, document));
	if(const auto use = node.find("use"); use != node.end() && use->is_string()) {
		const auto with = node.find("with");
		if(with == node.end() || !with->is_object()) return read;
		for(const auto& [key, value] : with->items()) {
			if(isHandlerKey(key)) read.acts = read.acts || !value.is_null();
			else read.fields[key] = value;
		}
		return read;
	}
	std::size_t left = mostViewNodes;
	readWritten(node, read.fields, left);
	return read;
}

void nameWrittenRoles(Shape& shape) {
	for(ShapeField& field : shape.fields) // what each draws plays its role, unless another field does
		if((field.name == "title" || field.name == "description" || field.name == "image") && field.role.empty() &&
		   !shape.roles.contains(field.name)) {
			field.role = field.name;
			shape.roles[field.name] = field.name;
		}
}

bool isCommandItem(const json& item, bool acts) {
	static constexpr std::array<std::string_view, 13> plain = {"id",     "title",   "label",   "text",     "name",
	                                                           "icon",   "tooltip", "on",      "selected", "checked",
	                                                           "active", "enabled", "keyLabel"};
	return acts && item.is_object() && std::ranges::all_of(item.items(), [](const auto& field) {
		       return std::ranges::find(plain, field.key()) != plain.end();
	       });
}

json viewRoles(const json& node) {
	ViewFound found{.left = mostViewNodes};
	readView(node, true, found);
	json roles = json::object();
	if(!found.title.is_null()) roles["title"] = std::move(found.title);
	if(!found.image.is_null()) roles["image"] = std::move(found.image);
	return roles;
}

std::string viewRoleText(const json& value) {
	return value.is_string() ? value.get<std::string>() : "{{" + value.dump() + "}}";
}

} // namespace affresco::format::shapes
