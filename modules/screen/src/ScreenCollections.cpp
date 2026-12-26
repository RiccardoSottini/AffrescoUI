/// @file
/// What each list of the screen holds, for peers (ScreenImpl.hpp, collectionsForPeers()): getDocument's
/// "collections", which agents read in the outline ("· 20 records by c (Todo, Done): title, due (date)").

#include "ScreenImpl.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace affresco {

namespace {

constexpr std::size_t mostCollections = 64; ///< Collections a reply gives.
constexpr std::size_t mostRoles = 16;       ///< Roles a collection gives.
constexpr std::size_t mostFields = 32;      ///< Fields a collection gives (an outline line says at most 8).
constexpr std::size_t mostLabels = 32;      ///< Labels a group gives (an outline line says at most 6).
constexpr std::size_t mostBytes = 256;      ///< Bytes a name or a label gives.

/// A name or a label as peers read it: its first mostBytes bytes, cut where a character starts.
/// @param text The text, UTF-8.
/// @return It, or its start.
std::string capped(const std::string& text) {
	if(text.size() <= mostBytes) return text;
	std::size_t end = mostBytes;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end; // a continuation byte
	return text.substr(0, end);
}

/// A shape's kind as peers read it.
/// @param kind The kind.
/// @return "records", "series" or "tree".
const char* kindName(format::ShapeKind kind) {
	switch(kind) {
	case format::ShapeKind::Series:
		return "series";
	case format::ShapeKind::Tree:
		return "tree";
	case format::ShapeKind::Records:
		break;
	}
	return "records";
}

/// A field's type as peers read it.
/// @param type The type.
/// @return Its name ("text", "dateTime", ...).
const char* typeName(format::ShapeFieldType type) {
	using enum format::ShapeFieldType;
	switch(type) {
	case Number:
		return "number";
	case Integer:
		return "integer";
	case Boolean:
		return "boolean";
	case Date:
		return "date";
	case DateTime:
		return "dateTime";
	case Enum:
		return "enum";
	case Reference:
		return "reference";
	case List:
		return "list";
	case Object:
		return "object";
	case Image:
		return "image";
	case Text:
		break;
	}
	return "text";
}

/// A collection as peers read it: its shape's names, types, roles, count and group (with the outer rows' labels),
/// whether it is written out node by node (`"written": true`), and its lens; never its items. Each name and label is capped().
/// @param collection The collection.
/// @param lenses The lenses chosen.
/// @return It.
json collectionJson(const format::Collection& collection, const std::vector<format::LensChoice>& lenses) {
	const format::Shape& shape = collection.shape;
	json fields = json::array();
	for(std::size_t i = 0; i < shape.fields.size() && i < mostFields; ++i)
		fields.push_back({{"name", capped(shape.fields[i].name)}, {"type", typeName(shape.fields[i].type)}});
	json roles = json::object();
	for(const auto& [role, field] : shape.roles)
		if(roles.size() < mostRoles) roles[role] = capped(field);
	json out = {{"address", collection.address},
	            {"count", shape.count},
	            {"kind", kindName(shape.kind)},
	            {"fields", std::move(fields)},
	            {"roles", std::move(roles)}};
	if(shape.group) {
		json labels = json::array();
		for(std::size_t i = 0; i < shape.group->labels.size() && i < mostLabels; ++i)
			labels.push_back(capped(shape.group->labels[i]));
		out["group"] = {{"field", capped(shape.group->field)}, {"labels", std::move(labels)}};
	}
	if(!shape.record.empty()) out["record"] = shape.record;
	if(shape.written) out["written"] = true; // its items are nodes written out one by one, read-only to a lens
	const auto lens = std::ranges::find(lenses, collection.address, &format::LensChoice::address);
	if(lens != lenses.end()) out["lens"] = {{"name", lens->lens}, {"mapping", lens->mapping}};
	return out;
}

} // namespace

json Screen::Impl::collectionsForPeers() const {
	const std::vector<format::Collection> found = runtime.collections();
	const std::vector<format::LensChoice> lenses = runtime.lenses();
	json out = json::array();
	for(std::size_t i = 0; i < found.size() && i < mostCollections; ++i)
		out.push_back(collectionJson(found[i], lenses));
	return out;
}

} // namespace affresco
