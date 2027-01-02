/// @file
/// The registry of expression functions: the groups' tables put together, lookups, and what the catalog and
/// the format guide say about them.

#include "ExpressionFunctions.hpp"

#include "Expression.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

namespace affresco::format::detail {

std::span<const Function> functions() {
	// Put together once; constant afterwards
	static const std::vector<Function> all = [] {
		std::vector<Function> rows;
		for(const std::span<const Function> group :
		    {logicFunctions(),    numberFunctions(), mathsFunctions(), textFunctions(),  listFunctions(),
		     itemFunctions(),     foldFunctions(),   timeFunctions(),  fuzzyFunctions(), colorFunctions(),
		     keyframeFunctions(), localeFunctions(), dateFunctions(),  formFunctions(),  pathFunctions(),
		     keyFunctions(),      qrFunctions(),     diffFunctions(),  gitFunctions(),   formsFunctions(),
		     meshFunctions()})
			rows.insert(rows.end(), group.begin(), group.end());
		return rows;
	}();
	return all;
}

namespace {

/// `lensItems(address, part)`: a lens's items (Call::callLens()).
/// @param call [address, part], part "" or left out for the items, "group" for their grouping.
/// @return They.
Value lensItems(const Call& call) {
	if(!call[0].isText() || (call.size() > 1 && !call[1].isText())) call.fail("expected a collection's address");
	return Value::ownJson(call.callLens(call[0].text(), call.size() > 1 ? call[1].text() : std::string_view()));
}

/// The functions only the runtime writes, in what it builds from a document, never in one: the rules refuse them
/// there (LensNodes.hpp), and the guide, the catalog and the schema leave them out.
constexpr auto hidden = std::to_array<Function>({
    {.name = "lensItems",
     .arguments = "address, part",
     .about = "A lens's items, from the collection at an address",
     .fewest = 1,
     .most = 2,
     .apply = lensItems},
});

/// Finds a function by name: the registry's, then the hidden ones.
/// @param name "clamp".
/// @return Its row, or nullptr.
const Function* named(std::string_view name) {
	for(const Function& function : functions())
		if(function.name == name) return &function;
	for(const Function& function : hidden)
		if(function.name == name) return &function;
	return nullptr;
}

} // namespace

const Function* findFunction(std::string_view name) { return named(name); }

const Function* findOperator(std::string_view name) {
	if(!name.starts_with('$')) return nullptr;
	name.remove_prefix(1);
	return named(name);
}

std::string_view trim(std::string_view text) noexcept {
	while(!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
	while(!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
	return text;
}

namespace {

/// How the guide writes a function: `clamp(value, low, high)`, with its remark.
/// @param function The function.
/// @return The text.
std::string signature(const Function& function) {
	std::string text = "`" + std::string(function.name) + "(" + std::string(function.arguments) + ")`";
	if(!function.remark.empty()) text += " (" + std::string(function.remark) + ")";
	return text;
}

/// The guide's list of a group's functions, wrapped between functions at the guide's width (120) and
/// continued with two spaces, as SCREEN_FORMAT.md is written.
/// @param lead What the list starts with: "- functions:".
/// @param group The group.
/// @param end What it ends with: ";" or ".".
/// @return The lines, each ending with a newline.
std::string listOf(std::string_view lead, Group group, std::string_view end) {
	constexpr std::size_t width = 120;
	std::vector<std::string> items;
	for(const Function& function : functions())
		if(function.group == group) items.push_back(signature(function) + ",");
	if(!items.empty()) items.back().replace(items.back().size() - 1, 1, end);

	std::string result, line(lead);
	for(const std::string& item : items) {
		if(line.size() + 1 + item.size() > width) {
			result += line + "\n";
			line = " ";
		}
		line += " " + item;
	}
	return result + line + "\n";
}

} // namespace

} // namespace affresco::format::detail

namespace affresco::format {

json operatorNames() {
	json names = json::array();
	for(const detail::Function& function : detail::functions()) names.push_back("$" + std::string(function.name));
	return names;
}

json functionCatalog() {
	json catalog = json::object();
	for(const detail::Function& function : detail::functions()) {
		catalog[std::string(function.name)] = std::string(function.arguments) + ": " + std::string(function.about);
	}
	return catalog;
}

std::string functionGuide() {
	using detail::Group;
	return detail::listOf("- functions:", Group::Functions, ";") +
	       detail::listOf("- per item, with the item as `it` and its position as `index`:", Group::Items, ".");
}

} // namespace affresco::format
