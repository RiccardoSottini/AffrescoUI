/// @file
/// format::checkFormsSection(), formNode(): the "forms" section and its names.

#include "FormSection.hpp"

#include <algorithm>
#include <array>

namespace affresco::format {

namespace {

/// The keys a form has.
constexpr std::array<std::string_view, 3> formKeys = {"node", "when", "note"};

/// Whether a character may start an identifier.
/// @param c The character.
/// @return true for an ASCII letter or '_'.
bool identifierStart(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/// Checks one form.
/// @param form Its value.
/// @param place Its place ("forms.mini").
/// @throws DocumentError If it is malformed.
void checkForm(const json& form, const std::string& place) {
	expect::object(form, place);
	for(const auto& [key, value] : form.items())
		if(std::ranges::find(formKeys, key) == formKeys.end())
			expect::fail(std::string(place).append(".").append(key),
			             R"(unknown key: a form has "node", "when" and "note")");
	const auto node = form.find("node");
	if(node == form.end()) expect::fail(place, "missing \"node\": the form's root");
	expect::object(*node, place + ".node");
	if(const auto when = form.find("when"); when != form.end())
		static_cast<void>(expect::string(*when, place + ".when"));
	if(const auto note = form.find("note"); note != form.end())
		static_cast<void>(expect::string(*note, place + ".note"));
}

} // namespace

bool validFormName(std::string_view name) {
	if(name.empty() || name.size() > mostFormNameBytes || name == fullForm || name == automaticForm) return false;
	if(!identifierStart(name.front())) return false;
	return std::ranges::all_of(name.substr(1), // kebab-case too, as Lisp names are
	                           [](char c) { return identifierStart(c) || (c >= '0' && c <= '9') || c == '-'; });
}

void checkFormsSection(const json& value, const std::string& name) {
	expect::object(value, name);
	if(value.size() > mostForms)
		expect::fail(name, "too many forms: at most " + std::to_string(mostForms) + ", and there are " +
		                       std::to_string(value.size()));
	for(const auto& [key, form] : value.items()) {
		if(key == fullForm || key == automaticForm)
			expect::fail(
			    std::string(name).append(".").append(key),
			    std::string(1, '"').append(key).append(R"(" is reserved: "full" is the root, "auto" unpins a form)"));
		if(!validFormName(key))
			expect::fail(std::string(name).append(".").append(key.substr(0, mostFormNameBytes)),
			             std::string(R"(a form's name is a letter or "_", then letters, digits, "_" and "-", at most )")
			                 .append(std::to_string(mostFormNameBytes))
			                 .append(" bytes"));
		checkForm(form, std::string(name).append(".").append(key));
	}
}

const json* formsOf(const json& document) {
	if(!document.is_object()) return nullptr;
	const auto forms = document.find("forms");
	if(forms == document.end() || !forms->is_object() || forms->empty()) return nullptr;
	return &*forms;
}

const json* formNode(const json& document, std::string_view name) {
	const json* forms = formsOf(document);
	if(!forms) return nullptr;
	const auto form = forms->find(name);
	if(form == forms->end() || !form->is_object()) return nullptr;
	const auto node = form->find("node");
	return node != form->end() && node->is_object() ? &*node : nullptr;
}

} // namespace affresco::format
