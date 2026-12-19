/// @file
/// format::ItemFilter (ItemFilter.hpp): the fields a collection's filter looks in, from its shape's roles, and the
/// case-insensitive test of its items. An ASCII text is looked for without folding the items' texts (no copy per
/// field); any other is looked for in the items' texts folded the same way (changeCase()).

#include "ItemFilter.hpp"

#include "Locale.hpp"
#include "ShapeInference.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <utility>

namespace affresco::format {

namespace {

/// Tells whether a text is ASCII.
/// @param text The text.
/// @return Whether every byte is below 0x80.
bool isAscii(std::string_view text) noexcept {
	return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80U; });
}

/// An ASCII capital in small letters; any other byte as it is.
/// @param c The byte.
/// @return It, in small letters if it is an ASCII capital.
char smallAscii(char c) noexcept { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

/// A text cut to ItemFilter::maxText bytes, at the start of a character.
/// @param text The text, UTF-8.
/// @return It, or its start.
std::string_view cut(std::string_view text) noexcept {
	if(text.size() <= ItemFilter::maxText) return text;
	std::size_t end = ItemFilter::maxText;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end; // a continuation byte
	return {text.begin(), text.begin() + static_cast<std::ptrdiff_t>(end)};
}

/// The text a filter's value gives.
/// @param value The value, evaluated.
/// @return A text, the text of a number, else empty.
std::string textOf(const json& value) {
	if(value.is_string()) return std::string(cut(value.get_ref<const std::string&>()));
	if(value.is_number()) return value.dump();
	return {};
}

/// The field the `shape` key names for a role, when it names a plain field.
/// @param shape The `shape` key as written, or nullptr.
/// @param role The role.
/// @return The field, or empty when it names none or computes it.
std::string writtenField(const json* shape, std::string_view role) {
	if(!shape || !shape->is_object()) return {};
	const auto found = shape->find(role);
	if(found == shape->end() || !found->is_string()) return {};
	const std::string& field = found->get_ref<const std::string&>();
	return field.contains("{{") ? std::string() : field;
}

/// The fields a filter looks in: those playing its roles, else the items' text fields but their identity.
/// @param items The items.
/// @param shapes The roles registry.
/// @param shape The `shape` key as written, or nullptr.
/// @return The fields; empty when the items aren't objects, or have no text field (then every text is looked in).
std::vector<std::string> searchedFields(const json& items, const Shapes& shapes, const json* shape) {
	if(!shapes::isCollection(items) || !items.front().is_object()) return {};
	std::vector<shapes::TypedField> typed = shapes::fieldsOf(items, {});
	const std::map<std::string, std::string, std::less<>> played = shapes::assignRoles(shapes, typed);
	std::vector<std::string> fields;
	for(const std::string_view role : ItemFilter::roles) {
		std::string field = writtenField(shape, role);
		if(field.empty())
			if(const auto found = played.find(role); found != played.end()) field = found->second;
		if(!field.empty() && std::ranges::find(fields, field) == fields.end()) fields.push_back(std::move(field));
	}
	if(!fields.empty()) return fields;
	const std::string identity = shapes::identityOf(items, {});
	for(const shapes::TypedField& each : typed)
		if(each.field.type == ShapeFieldType::Text && each.field.name != identity) fields.push_back(each.field.name);
	return fields;
}

} // namespace

ItemFilter::ItemFilter(std::string text, std::vector<std::string> fields) noexcept
    : text_(std::move(text)), fields_(std::move(fields)) {}

std::optional<ItemFilter> ItemFilter::of(const json& text, const json& items, const Shapes& shapes, const json* shape) {
	const std::string written = textOf(text);
	if(written.empty()) return std::nullopt;
	return ItemFilter(detail::changeCase(written, false), searchedFields(items, shapes, shape));
}

bool ItemFilter::contains(std::string_view value) const {
	// small letters never fold to ASCII ones (changeCase()), so an ASCII text needs the ASCII capitals folded only
	if(isAscii(text_)) return !std::ranges::search(value, text_, std::ranges::equal_to{}, smallAscii).empty();
	return detail::changeCase(value, false).contains(text_);
}

bool ItemFilter::holds(const json& value) const {
	if(value.is_string()) return contains(value.get_ref<const std::string&>());
	if(value.is_number()) return contains(value.dump());
	if(value.is_array())
		return std::ranges::any_of(value, [&](const json& each) { return each.is_string() && holds(each); });
	return false;
}

bool ItemFilter::matches(const json& item) const {
	if(!item.is_object()) return !item.is_array() && holds(item);
	if(fields_.empty()) // a tree's children are items of their own, matched in turn (narrow())
		return std::ranges::any_of(
		    item.items(), [&](const auto& member) { return member.key() != "children" && holds(member.value()); });
	return std::ranges::any_of(fields_, [&](const std::string& field) {
		const auto found = item.find(field);
		return found != item.end() && holds(*found);
	});
}

// an item an ancestor of which matches is kept whole: a matching folder shows what it holds
json ItemFilter::narrow(const json& items, bool nested, int depth) const {
	json shown = json::array();
	for(const json& item : items) {
		if(matches(item)) {
			shown.push_back(item);
			continue;
		}
		const auto children = nested && item.is_object() ? item.find("children") : item.end();
		if(children == item.end() || !children->is_array() || depth >= maxDepth) continue;
		json inner = narrow(*children, nested, depth + 1);
		if(inner.empty()) continue;
		json& kept = shown.emplace_back(item);
		kept["children"] = std::move(inner);
	}
	return shown;
}

json ItemFilter::filtered(const json& items, bool nested) const {
	return items.is_array() ? narrow(items, nested, 0) : items;
}

} // namespace affresco::format
