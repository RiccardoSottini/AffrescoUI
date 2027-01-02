/// @file
/// Splitting source into forms and reading data (Forms.hpp).

#include "affresco/server/Forms.hpp"

#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>

namespace affresco::server {

namespace {

/// Forms of the language's splitter, moved to their place in a file.
/// @param text The text. @param file The file. @param line Its first line. @param column Its first column.
/// @return They.
std::vector<Form> placed(std::string_view text, const std::string& file, std::size_t line, std::size_t column) {
	std::vector<Form> forms;
	try {
		for(lisp::FormAt& form : lisp::formsOf(text, file))
			forms.push_back({std::move(form.text), file, line + form.line - 1,
			                 form.line == 1 ? column + form.column - 1 : form.column});
	} catch(const lisp::LispError& error) {
		const std::size_t at = error.line() == 0 ? line : line + error.line() - 1;
		throw ProgramError({{true, error.message(), file, at, error.column(), ""}});
	}
	return forms;
}

} // namespace

bool Form::isWord() const noexcept {
	static constexpr std::string_view others = "([{\"~:#'`\\";
	return !text.empty() && !others.contains(text.front()) && !(text.front() >= '0' && text.front() <= '9');
}

void failAt(const Form& form, const std::string& definition, const std::string& message) {
	throw ProgramError({{true, message, form.file, form.line, form.column, definition}});
}

std::vector<Form> inside(const Form& form) {
	if(form.text.size() < 2) return {};
	return placed(std::string_view(form.text).substr(1, form.text.size() - 2), form.file, form.line, form.column + 1);
}

std::vector<Form> formsOfFile(std::string_view text, const std::string& file) { return placed(text, file, 1, 1); }

std::vector<Pair> pairsOf(const std::vector<Form>& forms, std::size_t& from, const std::string& definition) {
	std::vector<Pair> pairs;
	while(from < forms.size() && forms[from].isKeyword()) {
		const Form& key = forms[from];
		if(from + 1 == forms.size()) failAt(key, definition, key.text + " is missing its value");
		const std::string name = key.text.substr(1);
		if(std::ranges::contains(pairs, name, &Pair::name)) failAt(key, definition, key.text + " is said twice");
		pairs.push_back({key, name, forms[from + 1]});
		from += 2;
	}
	return pairs;
}

std::vector<Pair> membersOf(const Form& form, const std::string& definition) {
	if(!form.starts('{')) failAt(form, definition, "expected a map: {:name value}");
	const std::vector<Form> items = inside(form);
	std::vector<Pair> members;
	for(std::size_t i = 0; i + 1 < items.size(); i += 2) {
		const std::optional<std::string> written = textOf(items[i]);
		if(!written && !items[i].isKeyword()) failAt(items[i], definition, "expected a key: a keyword or a text");
		members.push_back({items[i], written ? *written : items[i].text.substr(1), items[i + 1]});
	}
	if(items.size() % 2 != 0) failAt(items.back(), definition, items.back().text + " is missing its value");
	return members;
}

std::optional<std::string> textOf(const Form& form) {
	if(!form.starts('"')) return std::nullopt;
	return notation::read(form.text, notation::Notation::Lisp).get<std::string>();
}

std::string pointerPart(std::string_view key) {
	std::string part;
	for(const char c : key) {
		if(c == '~') part += "~0";
		else if(c == '/') part += "~1";
		else part += c;
	}
	return part;
}

namespace {

/// Reads a form that holds no code. @param form The form. @param definition For errors. @return The data.
json plainData(const Form& form, const std::string& definition) {
	try {
		return notation::read(form.text, notation::Notation::Lisp);
	} catch(const std::exception& error) {
		failAt(form, definition, std::string("this isn't data: ") + error.what());
	}
}

/// Reads a list with a head as an object of its kind. @param form The list. @param definition For errors.
/// @param read Reads a member's value. @return `{"type": head, ...}`.
template <typename Read> json typedData(const Form& form, const std::string& definition, const Read& read) {
	const std::vector<Form> items = inside(form);
	if(items.empty() || !items.front().isWord())
		failAt(form, definition, "expected a word first: (string :maxLength 40)");
	json value = {{"type", items.front().text}};
	std::size_t from = 1;
	for(const Pair& pair : pairsOf(items, from, definition)) value[pair.name] = read(pair);
	if(from != items.size()) failAt(items[from], definition, "expected a keyword and a value here");
	return value;
}

/// Whether a form is a word that code reads, not a constant. @param form It. @return Whether it is.
bool isVariable(const Form& form) {
	return form.isWord() && form.text != "true" && form.text != "false" && form.text != "nil";
}

} // namespace

json dataOf(const Form& form, const std::string& definition, const CodeSink& code, const std::string& pointer,
            bool words) {
	if(form.starts('~') || (words && isVariable(form))) {
		Form inner = form;
		if(form.starts('~')) {
			inner.text.erase(0, 1);
			++inner.column;
		}
		if(!code) failAt(form, definition, "code can't be here: ~ is for the values of a :where");
		code(inner, pointer);
		return {{"lisp", inner.text}};
	}
	if(!words && !form.text.contains('~')) return plainData(form, definition);
	const auto member = [&](const Pair& pair) {
		return dataOf(pair.value, definition, code, pointer + "/" + pointerPart(pair.name), words);
	};
	if(form.starts('{')) {
		json value = json::object();
		for(const Pair& pair : membersOf(form, definition)) value[pair.name] = member(pair);
		return value;
	}
	if(form.starts('(')) return typedData(form, definition, member);
	if(!form.starts('[')) return plainData(form, definition);
	json list = json::array();
	for(const Form& item : inside(form))
		list.push_back(dataOf(item, definition, code, pointer + "/" + std::to_string(list.size()), words));
	return list;
}

} // namespace affresco::server
