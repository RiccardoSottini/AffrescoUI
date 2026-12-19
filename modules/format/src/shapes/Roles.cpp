/// @file
/// The roles a collection's fields play (ShapeInference.hpp, "Roles.cpp"): the format's roles' matchers, registered
/// through the registry like any application's, and the choice of one field per role. A matcher needs the right type
/// first and the right name second: an integer named "at" is no date, and an "icon" that isn't a picture no image.

#include "ShapeInference.hpp"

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

} // namespace affresco::format::shapes
