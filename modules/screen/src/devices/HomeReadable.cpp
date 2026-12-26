/// @file
/// DeviceHome::State: what a device may read of an app's program. A data rule that keeps a place of the state from
/// devices keeps its value; a program also writes the value the place begins with, so it is taken out (Home.hpp).

#include "Home.hpp"

#include "affresco/lisp/Document.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace affresco {

using namespace devices;

namespace {

/// The sections that hold definitions: a document's own program, and those of its features.
constexpr std::array<const char*, 2> programSections = {"program", "features"};

/// How a program's file names the definition of a key of the state (`defstate`), before the key.
constexpr std::string_view stateDefinition = "state.";

/// Whether a text is a definition of a key of the state.
/// @param text The text.
/// @return Whether it is.
bool definesState(std::string_view text) {
	static constexpr std::string_view head = "(defstate";
	while(!text.empty() && (text.front() == ';' || std::string_view(" \t\r\n").contains(text.front()))) {
		if(text.front() == ';') text.remove_prefix(std::min(text.find('\n'), text.size()));
		else text.remove_prefix(1);
	}
	return text.starts_with(head);
}

/// Has the definitions of some keys of the state say `nil`.
/// @param value A definition's text, or an object of them at any depth.
/// @param name What the text defines, as the program's file names it: "state.<key>".
/// @param hidden The keys.
void hideValues(
    json& value, const std::string& name,
    const std::set<std::string, std::less<>>& hidden) { // NOLINT(misc-no-recursion): files, then definitions
	if(value.is_object()) {
		for(auto& [key, inside] : value.items()) hideValues(inside, key, hidden);
		return;
	}
	if(!value.is_string() || !name.starts_with(stateDefinition)) return;
	const std::string key = name.substr(stateDefinition.size());
	if(hidden.contains(key) && definesState(value.get_ref<const std::string&>())) value = "(defstate " + key + " nil)";
}

} // namespace

std::set<std::string, std::less<>> DeviceHome::State::hiddenKeys() const {
	std::set<std::string, std::less<>> hidden;
	const json& begins = member(impl.repository.document(), "state");
	if(!limited || !begins.is_object()) return hidden;
	const json readable = readableState(begins);
	for(const auto& [key, value] : begins.items())
		if(const auto kept = readable.find(key); kept == readable.end() || *kept != value) hidden.insert(key);
	return hidden;
}

void DeviceHome::State::hideInitialValues(json& document) const {
	const std::set<std::string, std::less<>> hidden = hiddenKeys();
	if(hidden.empty()) return;
	for(const char* section : programSections)
		if(const auto entries = document.find(section); entries != document.end())
			hideValues(*entries, section, hidden);
}

json DeviceHome::State::hidingInitialValues(json patch) const {
	const std::set<std::string, std::less<>> hidden = hiddenKeys();
	if(hidden.empty()) return patch;
	for(json& operation : patch) {
		const json::json_pointer place(textOf(operation, "path"));
		if(place.empty() || !operation.contains("value")) continue;
		if(std::ranges::any_of(programSections, [&](const char* section) {
			   return textOf(operation, "path").starts_with("/" + std::string(section));
		   }))
			hideValues(operation["value"], place.back(), hidden);
	}
	return patch;
}

std::string DeviceHome::State::readableProblem() const {
	const std::set<std::string, std::less<>> hidden = hiddenKeys();
	if(hidden.empty() || !lisp::hasProgram(impl.repository.sourceDocument())) return {};
	json document = impl.repository.readableOf(impl.repository.sourceDocument(), deviceAuthor);
	hideInitialValues(document);
	static constexpr auto why = "this app's program gives a part of the state that a rule keeps from other devices its "
	                            "value where it can't be taken out: write that part with defstate";
	try {
		const json program = lisp::effectiveProgram(document);
		if(!program.is_object()) return {}; // none of it is sent
		const std::shared_ptr<const lisp::BuiltProgram> built = lisp::builtProgram(program);
		const json& begins = member(built->tree, "state");
		const json& all = member(impl.repository.document(), "state");
		for(const std::string& key : hidden)
			if(const json& value = member(begins, key.c_str()); !value.is_null() && value == member(all, key.c_str()))
				return why;
	} catch(const std::exception&) {
		return why;
	}
	return {};
}

} // namespace affresco
