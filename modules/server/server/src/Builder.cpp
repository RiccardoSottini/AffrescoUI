/// @file
/// From a server document's source to its definitions (ProgramParts.hpp).

#include "HostWords.hpp"
#include "ProgramParts.hpp"
#include "affresco/server/Reading.hpp"

#include <algorithm>
#include <array>

namespace affresco::server {

namespace {

/// The heads of types a field may have, `(string :maxLength 40)`.
constexpr std::array<std::string_view, 12> typeWords = {"string", "number", "integer",   "boolean", "date", "dateTime",
                                                        "enum",   "list",   "reference", "object",  "map",  "file"};

/// A text of the program with each form at its own line and column, whatever is before it.
class Placed {
public:
	/// Starts one. @param start What it starts with. @param line The line it should start on.
	Placed(std::string start, std::size_t line) : text_(std::move(start)), line_(line), column_(text_.size() + 1) {}
	/// Adds a form. @param form It.
	void add(const Form& form) {
		while(line_ < form.line) {
			text_ += '\n';
			++line_;
			column_ = 1;
		}
		do {
			text_ += ' ';
			++column_;
		} while(column_ < form.column);
		text_ += form.text;
		const auto lines = static_cast<std::size_t>(std::ranges::count(form.text, '\n'));
		line_ += lines;
		column_ = lines == 0 ? column_ + form.text.size() : form.text.size() - form.text.rfind('\n');
	}
	/// Ends it. @return It.
	[[nodiscard]] std::string ended() const { return text_ + ")"; }

private:
	std::string text_;       ///< So far.
	std::size_t line_;       ///< The line it is on.
	std::size_t column_ = 1; ///< The column it is at.
};

} // namespace

void Builder::collect(const std::function<void()>& step, const Definition* about) {
	try {
		step();
	} catch(const ProgramError& error) {
		findings_.insert(findings_.end(), error.findings().begin(), error.findings().end());
	} catch(const DocumentError& error) { // a type whose words aren't right: "arguments.text.maxLengt: unknown key"
		const std::string said = error.what();
		const std::size_t colon = said.find(": ");
		const std::string message = said.starts_with("AffrescoUI screen: ") ? said.substr(colon + 2) : said;
		if(about) find(*about, message);
		else findings_.push_back({true, message, "", 0, 0, ""});
	} catch(const json::exception&) { // a value of another kind than its key takes, which no shape says closer
		const std::string message = "a value here isn't of the kind its key takes";
		if(about) find(*about, message);
		else findings_.push_back({true, message, "", 0, 0, ""});
	}
}

void Builder::stopIfWrong() {
	if(std::ranges::any_of(findings_, &Finding::error)) throw ProgramError(std::move(findings_));
}

void Builder::find(const Definition& definition, const std::string& message, bool error) {
	findings_.push_back({error, message, definition.file, definition.line, definition.column, definition.name});
}

const Definition* Builder::named(std::string_view name) const {
	const auto found = std::ranges::find(out_.definitions, name, &Definition::name);
	return found == out_.definitions.end() ? nullptr : &*found;
}

void Builder::build() {
	if(!source_.is_object() || !source_.contains("format") || source_["format"] != json(serverFormat))
		throw ProgramError(
		    {{true, "this isn't a server document: its format isn't \"affrescoui-server\"", "", 0, 0, ""}});
	readFiles();
	stopIfWrong();
	addAround();
	resolveTypes();
	stopIfWrong();
	typeModels();
	stopIfWrong();
	typeOthers();
	stopIfWrong();
	collect([&] { check(); });
	stopIfWrong();
	checkCode();
	stopIfWrong();
	writeDocument();
	out_.warnings = std::move(findings_);
}

void Builder::readFiles() {
	const json program = source_.value("program", json());
	if(!program.is_object()) throw ProgramError({{true, "a server document has a \"program\"", "", 0, 0, ""}});
	for(const auto& [name, value] : program.items()) {
		if(!value.is_object()) throw ProgramError({{true, "expected a file or an area", name, 0, 0, ""}});
		if(name.ends_with(".lisp")) {
			collect([&] { readFile(name, value); });
			continue;
		}
		for(const auto& [file, definitions] : value.items())
			collect([&] { readFile(std::string(name).append("/").append(file), definitions); });
	}
}

void Builder::readFile(const std::string& file, const json& definitions) {
	if(!definitions.is_object()) throw ProgramError({{true, "expected definitions, by name", file, 0, 0, ""}});
	std::string text; // the file again, one blank line between two definitions
	for(const auto& [name, definition] : definitions.items()) {
		if(!definition.is_string() || definition.get_ref<const std::string&>().size() > ProgramLimits::fileBytes)
			throw ProgramError({{true, "a definition is its text, of at most 1 MiB", file, 0, 0, name}});
		text += (text.empty() ? "" : "\n\n") + definition.get_ref<const std::string&>();
	}
	const std::vector<Form> forms = formsOfFile(text, file);
	if(forms.size() != definitions.size())
		throw ProgramError({{true, "each definition is one form, under its own name", file, 0, 0, ""}});
	auto entry = definitions.begin();
	for(const Form& form : forms) {
		collect([&] {
			if(out_.definitions.size() > ProgramLimits::definitions)
				failAt(form, "", "a server has too many definitions");
			readForm(form, entry.key());
		});
		++entry;
	}
}

void Builder::readNamespace(const Form& form) {
	const NamespaceParts parts = namespaceParts(form);
	if(!form.file.contains('/')) { // the entry says what the server's folder is called: shop.server.index
		const std::size_t first = parts.name.find('.');
		const std::size_t last = parts.name.rfind('.');
		if(first != last) prefix_ = parts.name.substr(first + 1, last - first);
		std::ranges::replace(prefix_, '.', '/');
	}
	std::string required;
	for(const Form& one : parts.named) required += " " + one.text;
	out_.namespaces.emplace_back(form.file,
	                             "(ns " + parts.name + (required.empty() ? "" : " (:require" + required + ")") + ")");
}

void Builder::readForm(const Form& form, const std::string& name) {
	if(name == lisp::namespaceEntry) return readNamespace(form);
	const std::vector<Form> items = form.starts('(') ? inside(form) : std::vector<Form>{};
	if(items.size() < 2 || !items[1].isWord() || items[1].text != name)
		failAt(form, name, "expected the definition of \"" + name + "\"");
	const std::string& head = items.front().text;
	if(const WordSpec* word = serverWord(head)) return readDefinition(form, items, *word);
	if(!lisp::defForm(head, lisp::DocumentKind::Server) && head != "defn-") // defn, def, defmacro: every program's
		failAt(form, name,
		       head.starts_with("def") ? "\"" + head + "\" isn't a word of a server: it belongs to a client"
		                               : "a server's file holds definitions only");
	if(head == "def" && readType(items)) return addName(form, name);
	out_.code.addEntry({prefix_ + form.file, name, head, form.text, "", form.line, form.column});
}

void Builder::addName(const Form& form, const std::string& name) {
	out_.code.addEntry(
	    {prefix_ + form.file, name, "def", "(def " + name + " \"" + name + "\")", "", form.line, form.column});
}

void Builder::addAround() {
	for(const std::string& name : around_.commands)
		if(!std::ranges::contains(out_.code.entries(), name, &lisp::Entry::name)) { // its own comes first
			std::string text = "(def ";
			text.append(name).append(" \"").append(name).append("\")");
			out_.code.addEntry({prefix_ + "beside.lisp", name, "def", std::move(text), "", 1, 1});
		}
}

void Builder::addFunction(const std::string& definition, const std::string& name, const std::string& parameters,
                          const std::vector<Form>& body) {
	const Form& first = body.front();
	Placed text("(defn " + name + " [" + parameters + "]", std::max<std::size_t>(first.line, 2) - 1);
	for(const Form& form : body) text.add(form);
	try {
		out_.code.addEntry(
		    {prefix_ + first.file, name, "defn", text.ended(), "", std::max<std::size_t>(first.line, 2) - 1, 1});
	} catch(const lisp::LispError& error) {
		failAt(first, definition, error.message());
	}
}

Expression Builder::keep(Definition& definition, const Form& code, const std::string& pointer) {
	Expression expression{code.text, definition.name + "%" + std::to_string(definition.code.size() + 1), code.line};
	std::string parameters;
	if(definition.kind == "defquery") { // a query's conditions read its arguments
		const json arguments = definition.options.value("arguments", json::object());
		for(const auto& [name, argument] : arguments.items()) parameters += (parameters.empty() ? "" : " ") + name;
	}
	addFunction(definition.name, expression.function, parameters, {code});
	std::string at = pointer;
	while(definition.code.contains(at)) at += '+'; // several parts of one condition
	definition.code.emplace(at, expression);
	return expression;
}

Definition Builder::begun(const Form& form, const std::vector<Form>& items, const WordSpec& word) {
	Definition definition;
	definition.kind = word.form->name;
	definition.name = items[1].text;
	definition.file = form.file;
	definition.area = areaAndName(form.file).first;
	definition.line = form.line;
	definition.column = form.column;
	definition.address = "/server/program/" + form.file + "/" + definition.name;
	if(!data::isName(definition.name))
		failAt(items[1], definition.name,
		       "a server's names are letters and digits, starting with a letter: they are paths, "
		       "fields and tools to its callers");
	if(std::ranges::contains(mayWords, std::string_view(definition.name)))
		failAt(items[1], definition.name,
		       "\"" + definition.name + "\" is a word of the server's own: name it otherwise");
	const std::optional<std::string> about = items.size() > 2 ? textOf(items[2]) : std::nullopt;
	if(!about || about->empty())
		failAt(form, definition.name, "every definition has a sentence after its name, saying what it is for");
	definition.about = *about;
	return definition;
}

std::size_t Builder::readKeys(Definition& definition, const Form& form, const std::vector<Form>& items,
                              const WordSpec& word) {
	std::size_t from = 3;
	const std::vector<Pair> pairs = pairsOf(items, from, definition.name);
	// In the table's order: a query's arguments before the conditions that read them
	for(const KeySpec& key : word.keys) {
		const auto pair = std::ranges::find(pairs, key.name, &Pair::name);
		if(pair != pairs.end()) collect([&] { readKey(definition, key, *pair); }, &definition);
		else if(key.required && (key.name != "as" || around_.as.empty()))
			failAt(form, definition.name, "it needs :" + std::string(key.name));
	}
	if(!around_.as.empty() && (definition.kind == "defworker" || definition.kind == "defjob")) {
		if(definition.options.contains("as"))
			failAt(form, definition.name, "its work runs as its people, so it says no :as: there is nobody else");
		definition.options["as"] = around_.as;
	}
	for(const Pair& pair : pairs) {
		if(std::ranges::contains(word.keys, pair.name, &KeySpec::name)) continue;
		if(!word.openKeys)
			failAt(pair.key, definition.name, "\"" + std::string(word.form->name) + "\" has no key " + pair.key.text);
		definition.options[pair.name] = dataOf(pair.value, definition.name);
	}
	return from;
}

void Builder::readBody(Definition& definition, const std::vector<Form>& items, std::size_t from, const WordSpec& word) {
	if(!word.body() || !items[from].starts('[') || from + 1 == items.size())
		failAt(items[from], definition.name,
		       word.body() ? "expected its parameters and a body: [dish] (sell-out dish)"
		                   : "expected a keyword and its value here");
	std::string parameters;
	for(const Form& parameter : inside(items[from])) {
		if(!parameter.isWord()) failAt(parameter, definition.name, "a parameter is a plain word");
		definition.parameters.push_back(parameter.text);
		parameters += (parameters.empty() ? "" : " ") + parameter.text;
	}
	definition.body = true;
	definition.function = definition.name + "%body";
	addFunction(definition.name, definition.function, parameters,
	            {items.begin() + static_cast<std::ptrdiff_t>(from) + 1, items.end()});
}

void Builder::readDefinition(const Form& form, const std::vector<Form>& items, const WordSpec& word) {
	Definition definition = begun(form, items, word);
	const std::size_t from = readKeys(definition, form, items, word);
	if(definition.kind == "defconnection") readOperations(definition, items, from);
	else if(from < items.size()) readBody(definition, items, from, word);
	addName(form, definition.name);
	if(definition.kind != "defserver") {
		out_.definitions.push_back(std::move(definition));
	} else if(!out_.server.name.empty()) {
		failAt(form, definition.name, "a server has one defserver");
	} else {
		out_.server = std::move(definition);
	}
}

void Builder::readKey(Definition& definition, const KeySpec& key, const Pair& pair) {
	const std::string name(key.name);
	json& value = definition.options[name];
	switch(key.shape) {
	case Shape::Code:
	case Shape::Undo:
		return readCode(definition, key, pair);
	case Shape::Migrations:
	case Shape::Types:
	case Shape::Arguments:
		value = typesOf(key.shape, pair.value, definition.name);
		return;
	case Shape::Template:
		value = dataOf(pair.value, definition.name, [&](const Form& code, const std::string& pointer) {
			(void)keep(definition, code, "/" + name + pointer);
		});
		return;
	default:
		value = dataOf(pair.value, definition.name);
	}
	if(key.shape == Shape::Names && value.is_string()) value = json::array({value});
	checkShape(key, value, pair.value, definition.name);
}

void Builder::checkShape(const KeySpec& key, const json& value, const Form& form, const std::string& definition) {
	const auto expect = [&](bool right, const char* what) {
		if(!right) failAt(form, definition, ":" + std::string(key.name) + " is " + what);
	};
	if(key.shape == Shape::Name || key.shape == Shape::Text) expect(value.is_string(), "one name or text");
	if(key.shape == Shape::Flag) expect(value.is_boolean(), "true or false");
	if(key.shape == Shape::Count) expect(value.is_number_integer() && value >= 0, "a whole number");
	if(key.shape != Shape::Names) return;
	expect(value.is_array() && std::ranges::all_of(value, [](const json& one) { return one.is_string(); }),
	       "a name or a list of names");
}

void Builder::readCode(Definition& definition, const KeySpec& key, const Pair& pair) {
	const std::string name(key.name);
	Form code = pair.value;
	std::string pointer = "/" + name;
	if(key.shape == Shape::Undo) {
		const std::vector<Pair> members = membersOf(pair.value, definition.name);
		definition.options[name] = json::object();
		if(members.empty()) return;
		const auto condition = std::ranges::find(members, "while", &Pair::name);
		const auto note = std::ranges::find(members, "note", &Pair::name);
		const bool noted = note != members.end();
		const std::optional<std::string> words = noted ? textOf(note->value) : std::nullopt;
		if(condition == members.end() || members.size() != (noted ? 2U : 1U) || (noted && !words))
			failAt(pair.value, definition.name, ":undo takes {} or {:while condition :note \"until when, in words\"}");
		if(words) definition.options[name]["note"] = *words;
		code = condition->value;
		pointer += "/while";
		definition.options[name]["while"] = {{"lisp", code.text}};
	} else {
		definition.options[name] = {{"lisp", code.text}};
	}
	out_.conditions[definition.name][name] =
	    conditionOf(code, [&](const Form& part) { return keep(definition, part, pointer); });
}

json Builder::typesOf(Shape shape, const Form& form, const std::string& definition) {
	return shape == Shape::Migrations ? migrationsIn(form, definition)
	                                  : readTypes(definition, form, shape == Shape::Arguments);
}

json Builder::workedOut(const Form& value, const std::string& definition) {
	const std::string text = value.starts('~') ? value.text.substr(1) : value.text;
	const bool code = std::string_view("~([{").contains(value.text.empty() ? ' ' : value.text.front());
	const bool constant = !code && (!value.isWord() || text == "true" || text == "false" || text == "nil");
	return constant ? dataOf(value, definition) : json("{{" + text + "}}");
}

json Builder::migrationStep(const Form& written, const std::string& definition) {
	json step = json::object();
	const std::vector<Pair> members = membersOf(written, definition);
	const auto says = [&](const char* name) { return std::ranges::contains(members, name, &Pair::name); };
	for(const Pair& member : members) {
		json& value = step[member.name];
		if(member.name != "with" && member.name != "inverse") {
			value = dataOf(member.value, definition);
		} else if(!says(member.name == "with" ? "split" : "merge")) {
			value = workedOut(member.value, definition);
		} else { // a value for each of the fields
			if(!member.value.starts('[')) failAt(member.value, definition, ":" + member.name + " is a list here");
			value = json::array();
			for(const Form& one : inside(member.value)) value.push_back(workedOut(one, definition));
		}
	}
	return step;
}

json Builder::migrationsIn(const Form& form, const std::string& definition) {
	if(!form.starts('[')) failAt(form, definition, ":migrations is a list: [{:from 1 :to 2 :steps [...]}]");
	json migrations = json::array();
	for(const Form& one : inside(form)) {
		json migration = json::object();
		for(const Pair& member : membersOf(one, definition)) {
			if(member.name != "steps") {
				migration[member.name] = dataOf(member.value, definition);
				continue;
			}
			if(!member.value.starts('[')) failAt(member.value, definition, ":steps is a list");
			migration["steps"] = json::array();
			for(const Form& step : inside(member.value)) migration["steps"].push_back(migrationStep(step, definition));
		}
		migrations.push_back(std::move(migration));
	}
	return migrations;
}

json Builder::readTypes(const std::string& definition, const Form& form, bool arguments) {
	json types = json::object();
	for(const Pair& member : membersOf(form, definition)) {
		json type = dataOf(member.value, definition);
		const bool described = arguments && type.is_object() && type.contains("type") && !type["type"].is_string();
		const bool namedType = arguments && member.value.starts('{') && type.is_object() && type.contains("type");
		types[member.name] = described || namedType ? std::move(type) : json{{"type", std::move(type)}};
		if(!arguments) types[member.name] = types[member.name]["type"];
	}
	return types;
}

void Builder::readOperations(Definition& definition, const std::vector<Form>& items, std::size_t from) {
	const CodeSink word = [&](const Form& code, const std::string&) {
		if(!code.isWord())
			failAt(code, definition.name, "a connection's operation takes the names it is given, not code");
	};
	json operations = json::object();
	for(; from < items.size(); ++from) {
		const std::vector<Form> parts = items[from].starts('(') ? inside(items[from]) : std::vector<Form>{};
		const std::optional<std::string> about = parts.size() < 3 ? std::nullopt : textOf(parts[2]);
		if(!about || parts.front().text != "operation")
			failAt(items[from], definition.name, R"(expected (operation name "What it does." :post "/path"))");
		json operation = {{"about", *about}};
		std::size_t at = 3;
		for(const Pair& pair : pairsOf(parts, at, definition.name))
			operation[pair.name] = dataOf(pair.value, definition.name, word, "/" + pair.name, true);
		if(at != parts.size()) failAt(parts[at], definition.name, "expected a keyword and its value here");
		operations[parts[1].text] = std::move(operation);
	}
	definition.options["operations"] = std::move(operations);
}

bool Builder::readType(const std::vector<Form>& items) {
	const Form& value = items.back();
	if(items.size() < 3 || !value.starts('(')) return false;
	const std::vector<Form> parts = inside(value);
	if(parts.empty() || !std::ranges::contains(typeWords, parts.front().text)) return false;
	if(parts.size() > 1 && !parts[1].isKeyword()) return false; // (list 1 2): a value, not a type
	out_.types[items[1].text] = dataOf(value, items[1].text);
	return true;
}

} // namespace affresco::server
