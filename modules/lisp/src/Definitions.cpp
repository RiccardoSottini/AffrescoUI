/// @file
/// @brief Globals and definitions (Machine.hpp): what the definition forms mean, and who wrote what.

#include "Compiler.hpp"
#include "Definitions.hpp"
#include "Machine.hpp"

#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// @brief The forms that define one member of a section of the document, and that section.
constexpr std::array<std::pair<std::string_view, std::string_view>, 6> sectionForms{{{"defstate", "state"},
                                                                                     {"defcomputed", "computed"},
                                                                                     {"defstyle", "styles"},
                                                                                     {"defcomponent", "components"},
                                                                                     {"defmenu", "menus"},
                                                                                     {"deftokens", "tokens"}}};

/// @brief Adds a cell.
/// @param cells Where cells live.
/// @param names The cells by name.
/// @param name Its name, new.
/// @return The cell.
Global& addCell(std::deque<Global>& cells, CellIndex& names, std::string_view name) {
	Global& made = cells.emplace_back();
	made.name = std::string(name);
	names.add(made);
	return made;
}

/// @brief Tells whether a form was written where a program can see it: read from a program's text, not made by code
/// or read from the language's own (Library.cpp reads an entry as "<library>").
/// @param form The form.
/// @return true if so.
bool isWrittenByProgram(const Value& form) noexcept {
	const Place place = form.place();
	return place.line != 0 && place.file && *place.file != "<library>";
}

/// @brief A library macro's expansion, each list and vector the macro made given the call's place, so that an error in
/// the code it gives names where the call is written, never a line of the library. The forms the call was given keep
/// their own places and aren't walked.
/// @param machine The machine, whose budget each list or vector walked spends from.
/// @param form The expansion, or a part of it.
/// @param place The call's place.
/// @param depth How deep the part is: past the compiler's depth it is left as it is, for the compiler to refuse.
/// @return The expansion with those places.
Value placedAtCall(Machine& machine, const Value& form, Place place, int depth) {
	if((form.kind() != Kind::List && form.kind() != Kind::Vector) || isWrittenByProgram(form) ||
	   depth > maxCompileDepth)
		return form;
	machine.spend(1 + form.count() / 8);
	std::vector<Value> items;
	items.reserve(form.count());
	for(std::size_t at = 0; at < form.count(); ++at)
		items.push_back(placedAtCall(machine, form.at(at), place, depth + 1));
	return machine.heap.sequence(form.kind(), std::move(items), place);
}

} // namespace

std::string_view sectionOfForm(std::string_view head) noexcept {
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto found = std::ranges::find(sectionForms, head, &std::pair<std::string_view, std::string_view>::first);
	return found == sectionForms.end() ? std::string_view() : found->second;
}

namespace {

/// @brief The definition forms, besides the sections' (sectionForms), and how many items they need at least.
constexpr std::array<std::pair<std::string_view, std::size_t>, 14> definitionForms{{{"def", 3},
                                                                                    {"defscreen", 3},
                                                                                    {"defkey", 3},
                                                                                    {"defcustom", 3},
                                                                                    {"defn", 3},
                                                                                    {"defmacro", 3},
                                                                                    {"defcommand", 3},
                                                                                    {"defview", 3},
                                                                                    {"defpart", 3},
                                                                                    {"defdefaults", 3},
                                                                                    {"add-hook", 3},
                                                                                    {"remove-hook", 3},
                                                                                    {"advice", 3},
                                                                                    {"defhook", 2}}};

/// @brief The definition forms that hold code or data of their own, and how many items they need at least.
/// @param head A form's head.
/// @return The least items, or 0 if it is no such form.
std::size_t leastItems(std::string_view head) noexcept {
	if(!sectionOfForm(head).empty()) return 3;
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto found = std::ranges::find(definitionForms, head, &std::pair<std::string_view, std::size_t>::first);
	return found == definitionForms.end() ? 0 : found->second;
}

/// @brief Reports a problem with a definition form.
/// @param form The form.
/// @param definition The definition's name, if known.
/// @param message What is wrong.
/// @throws LispError Always.
[[noreturn]] void failDefinition(const Value& form, const std::string& definition, const std::string& message) {
	const Place place = form.place();
	throw LispError(place.file ? *place.file : "", place.line, place.column, definition, message);
}

/// @brief Where a definition form's docstring would be: a string, not the last item, at an index.
/// @param form The form.
/// @param at The index.
/// @return Its text, or "" if there is none.
std::string docAt(const Value& form, std::size_t at) {
	if(at + 1 >= form.count() || form.at(at).kind() != Kind::String) return "";
	return std::string(form.at(at).text());
}

/// @brief Where a definition form's items go on after its docstring, even an empty one.
/// @param form The form.
/// @param at Where the docstring would be.
/// @return The index after it, or @p at if there is none.
std::size_t pastDoc(const Value& form, std::size_t at) {
	return at + 1 < form.count() && form.at(at).kind() == Kind::String ? at + 1 : at;
}

/// @brief Makes `(name items...)` with a form's place.
/// @param machine The machine.
/// @param name The head.
/// @param items The rest.
/// @param place The place.
/// @return The list.
Value listOf(Machine& machine, std::string_view name, std::vector<Value> items, Place place) {
	items.insert(items.begin(), machine.heap.symbol(name, place));
	return machine.heap.sequence(Kind::List, std::move(items), place);
}

/// @brief The `:key value` options of a definition form, as a map.
/// @param machine The machine.
/// @param form The form.
/// @param at Where they start; set to past them.
/// @param definition Its name, for an error.
/// @return The map.
Value optionsOf(Machine& machine, const Value& form, std::size_t& at, const std::string& definition) {
	std::vector<MapEntry> entries;
	while(at < form.count() && form.at(at).kind() == Kind::Keyword) {
		if(at + 1 >= form.count())
			failDefinition(form, definition,
			               "the key :" + notation::Lexer::excerpt(form.at(at).text()) + " has no value");
		const std::string_view key = form.at(at).text();
		if(std::ranges::find(entries, key, &MapEntry::key) != entries.end())
			failDefinition(form, definition, "the key :" + notation::Lexer::excerpt(key) + " twice");
		entries.push_back({key, form.at(at + 1)});
		at += 2;
	}
	return machine.heap.map(std::move(entries), form.place());
}

/// @brief Makes what compiles a closure of a function form into a global.
/// @param machine The machine.
/// @param global The global.
/// @param form The function form: `(any name doc? [params] body...)`.
/// @param context Who the code belongs to.
/// @return What compiles it.
std::function<void()> compileFunctionInto(Machine& machine, Global& global, const Value& form, CompileContext context) {
	return [&machine, &global, form, context = std::move(context)] {
		const std::uint64_t saved = std::exchange(machine.gensymCounter(), 0);
		const Code* code = Compiler(machine, context).function(form);
		machine.gensymCounter() = saved;
		auto* closure = machine.heap.make<ClosureObject>();
		closure->code = code;
		global.value = Value::object(Kind::Function, closure);
		global.state = Global::State::Ready;
	};
}

/// @brief Makes what compiles a `def`'s value into a global: worked out when it is first read.
/// @param machine The machine.
/// @param global The global.
/// @param form The value's form.
/// @param context Who the code belongs to.
/// @return What compiles it.
std::function<void()> compileValueInto(Machine& machine, Global& global, const Value& form, CompileContext context) {
	return [&machine, &global, form, context = std::move(context)] {
		const std::uint64_t saved = std::exchange(machine.gensymCounter(), 0);
		global.thunk = Compiler(machine, context).thunk(form);
		machine.gensymCounter() = saved;
		global.state = Global::State::Lazy;
	};
}

/// @brief Makes what compiles what a definition builds, a template.
/// @param machine The machine.
/// @param definition The definition.
/// @param data The template.
/// @param context Who the code belongs to.
/// @param code Whether it is code that gives what it builds, rather than a template.
/// @return What compiles it.
std::function<void()> compileDataInto(Machine& machine, Definition& definition, const Value& data,
                                      CompileContext context, bool code = false) {
	return [&machine, &definition, data, context = std::move(context), code] {
		const std::uint64_t saved = std::exchange(machine.gensymCounter(), 0);
		Compiler compiler(machine, context);
		definition.data = code ? compiler.thunk(data) : compiler.templateThunk(data);
		machine.gensymCounter() = saved;
	};
}

/// @brief Sets a global waiting to be compiled.
/// @param global The global.
/// @param pending What compiles it.
/// @param macro Whether it is a macro.
void setPending(Global& global, std::function<void()> pending, bool macro) {
	global.pending = std::move(pending);
	global.state = Global::State::Deferred;
	global.macro = macro;
	global.library = false;
	global.uses = {};
}

/// @brief Refuses a name no definition may have.
/// @param form The form.
/// @param name The name.
void checkName(const Value& form, const std::string& name) {
	if(Compiler::isSpecial(name))
		failDefinition(form, name,
		               "\"" + notation::Lexer::excerpt(name) + "\" is a form of the language, and can't be redefined");
	if(name.starts_with('%')) failDefinition(form, name, "a name starting with % is the language's own");
}

/// @brief Refuses an extension that doesn't say what it joins: `(add-hook hook function)`, `(advice target :how
/// function)`.
/// @param form The form.
/// @param definition What it defines, its words read.
void checkExtension(const Value& form, const Definition& definition) {
	const std::vector<std::string>& words = definition.targets;
	if(definition.kind != "advice") {
		if(words.size() != 2) failDefinition(form, definition.name, definition.kind + " takes a hook and a function");
		return;
	}
	if(words.size() != 3 || (words[1] != "before" && words[1] != "after" && words[1] != "around"))
		failDefinition(form, definition.name, "advice takes a target, :before, :after or :around, and a function");
}

/// @brief The name of an extension: its head and the words it joins, past any docstring.
/// @param form The form: `(add-hook hook function)`, `(advice target :how function)`.
/// @param head Its head.
/// @return The name: "add-hook after-save save-all".
std::string extensionName(const Value& form, const std::string& head) {
	std::string name = head;
	for(std::size_t at = 1; at < form.count(); ++at) {
		if(at >= 2 && !docAt(form, at).empty()) continue;
		if(form.at(at).text().empty()) failDefinition(form, "", head + " names what it joins, with words");
		name.append(" ").append(form.at(at).text());
	}
	return name;
}

/// @brief Refuses a definition form that misses items, or whose name no definition may have.
/// @param machine The machine.
/// @param form The form.
/// @param head Its head.
/// @param name What it defines.
void checkDefinable(const Machine& machine, const Value& form, const std::string& head, const std::string& name) {
	if(form.count() < leastItems(head)) failDefinition(form, name, head + " is missing what it defines");
	if(head == "defkey" || isExtensionWord(head)) return;
	checkName(form, name);
	// A host's function (an expression's `now`, a step's `set`) means the same in every file, a shared add-on's too
	if(const Global* existing = machine.findGlobal(name); existing && existing->host)
		failDefinition(
		    form, name,
		    "\"" + notation::Lexer::excerpt(name) +
		        "\" is the host's function, as the expressions have it: a definition of that name would change "
		        "it for every file, a shared add-on's too; name yours otherwise");
}

} // namespace

bool isDefinitionWord(std::string_view word) noexcept { return leastItems(word) != 0; }

bool isExtensionWord(std::string_view word) noexcept {
	return word == "add-hook" || word == "remove-hook" || word == "advice";
}

std::pair<std::string, std::string> definitionAddress(const Value& form) {
	const std::string head(headWord(form));
	if(head == "include")
		failDefinition(form, "",
		               "include is read with the file an app loads from its folder: no entry of a program, so a "
		               "revision can't add one");
	if(head == "ns")
		failDefinition(form, "",
		               "ns is read with the file an app loads from its folder: no entry of a program, so a revision "
		               "can't add one");
	if(head.empty() || form.count() < 2)
		failDefinition(form, "", "a program's top level holds definitions, each with a name");
	if(head == "defkey") {
		if(form.at(1).text().empty()) failDefinition(form, "", "defkey takes a key first");
		return {head, head + " " + std::string(form.at(1).text())};
	}
	if(isExtensionWord(head)) return {head, extensionName(form, head)};
	if(form.at(1).kind() != Kind::Symbol) failDefinition(form, "", head + " takes a name first");
	if(head == "defpart" || head == "defdefaults")
		return {head, (head == "defpart" ? "part." : "defaults.") + std::string(form.at(1).text())};
	if(const std::string_view section = sectionOfForm(head); !section.empty()) {
		if(form.at(1).text().contains('.')) failDefinition(form, "", head + " takes a name without a dot");
		return {head, std::string(section) + "." + std::string(form.at(1).text())};
	}
	if(form.at(1).text() == namespaceEntry) // where a file's ns form is kept
		failDefinition(form, "", "\"ns\" is a file's namespace form, and can't be defined");
	return {head, std::string(form.at(1).text())};
}

Global* CellIndex::find(std::string_view name) const {
	if(slots_.empty()) return nullptr;
	const std::size_t mask = slots_.size() - 1;
	for(std::size_t slot = std::hash<std::string_view>{}(name)&mask;; slot = (slot + 1) & mask)
		if(Global* cell = slots_[slot]; !cell || cell->name == name) return cell;
}

void CellIndex::add(Global& cell) {
	if((size_ + 1) * 4 > slots_.size() * 3) { // a quarter free keeps every search short
		std::vector<Global*> old(std::max<std::size_t>(slots_.size() * 2, 512), nullptr);
		old.swap(slots_);
		for(Global* moved : old)
			if(moved) place(*moved);
	}
	place(cell);
	++size_;
}

void CellIndex::place(Global& cell) noexcept {
	const std::size_t mask = slots_.size() - 1;
	std::size_t slot = std::hash<std::string_view>{}(cell.name) & mask;
	while(slots_[slot]) slot = (slot + 1) & mask;
	slots_[slot] = &cell;
}

Global& Machine::global(std::string_view name) {
	if(Global* found = findGlobal(name)) return *found;
	return addCell(globalCells_, globals_, name);
}

Global* Machine::findGlobal(std::string_view name) {
	if(Global* found = std::as_const(*this).findGlobal(name)) return found;
	return makeLazyNative(name) ? std::as_const(*this).findGlobal(name) : nullptr;
}

Global* Machine::findGlobal(std::string_view name) const { return globals_.find(name); }

void Machine::defineNative(std::string_view name, NativeFunction function, bool spread) {
	auto* native = heap.make<NativeObject>();
	native->name = std::string(name);
	native->function = function;
	native->spread = spread;
	defineLanguageValue(name, Value::object(Kind::Native, native));
}

void Machine::defineLanguageValue(std::string_view name, const Value& value) {
	for(Global* cell : {&global(name), &languageGlobal(name)}) {
		cell->value = value;
		cell->state = Global::State::Ready;
		cell->library = true;
	}
}

Global& Machine::languageGlobal(std::string_view name) {
	if(Global* found = findLanguageGlobal(name)) return *found;
	return addCell(languageCells_, language_, name);
}

Global* Machine::findLanguageGlobal(std::string_view name) {
	if(Global* found = std::as_const(*this).findLanguageGlobal(name)) return found;
	return makeLazyNative(name) ? std::as_const(*this).findLanguageGlobal(name) : nullptr;
}

Global* Machine::findLanguageGlobal(std::string_view name) const { return language_.find(name); }

void Machine::defineLazyNatives(std::span<const LazyNative> natives) {
	for(std::span<const LazyNative>& table : lazyNatives_)
		if(table.empty()) {
			table = natives;
			return;
		}
	throw std::logic_error("Machine::lazyNatives_ has room for no more tables");
}

std::vector<std::string> Machine::globalNames() const {
	std::vector<std::string> names;
	names.reserve(globals_.size());
	for(const Global* cell : globals_.slots()) // a cell is made for a name only used, too: those name nothing yet
		if(cell && cell->state != Global::State::Undefined) names.emplace_back(cell->name);
	for(const std::span<const LazyNative> natives : lazyNatives_)
		for(const LazyNative& native : natives) names.emplace_back(native.name);
	return names;
}

bool Machine::makeLazyNative(std::string_view name) {
	for(const std::span<const LazyNative> natives : lazyNatives_) {
		const auto entry = std::ranges::lower_bound(natives, name, {}, &LazyNative::name);
		if(entry == natives.end() || entry->name != name) continue;
		NativeObject* native = &lazyMade_.emplace_back(); // a global lasts, wherever its first use falls
		native->name = std::string(name);
		native->function = entry->function;
		const auto ready = [native](Global& cell) {
			cell.value = Value::object(Kind::Native, native);
			cell.state = Global::State::Ready;
			cell.library = true;
		};
		if(!globals_.find(name)) ready(addCell(globalCells_, globals_, name));
		if(!language_.find(name)) ready(addCell(languageCells_, language_, name));
		return true;
	}
	return false;
}

void Machine::definePrimitive(const std::string& name, Primitive primitive) {
	auto* native = heap.make<NativeObject>();
	native->name = name;
	native->host = std::move(primitive);
	Global& cell = global(name);
	cell.value = Value::object(Kind::Native, native);
	cell.state = Global::State::Ready;
	cell.macro = false;
	cell.library = false;
	cell.host = native->host.reserved;
	cell.pending = nullptr; // a library entry's, which this replaces
}

bool Machine::isDefinitionForm(const Value& form) { return isDefinitionWord(headWord(form)); }

Definition& Machine::define(const Value& form, const std::string& author, const AuthorSet* authors, bool strict) {
	const std::string head(headWord(form));
	const auto [kind, name] = definitionAddress(form);
	checkDefinable(*this, form, head, name);
	Definition& made = addDefinition(form, kind, name, author, strict);
	made.authors = authors ? authors : authorSet(author);
	const CompileContext context{name, author, made.authors, false, false, namespaces_.fileAliases(form.place().file)};
	made.doc = docAt(form, 2);
	if(head == "defn" || head == "defmacro" || head == "defview") {
		made.global = &global(name);
		CompileContext code = context;
		code.view = head == "defview";
		setPending(*made.global, compileFunctionInto(*this, *made.global, form, std::move(code)), head == "defmacro");
		made.global->view = head == "defview";
	} else if(head == "def") {
		const std::size_t at = pastDoc(form, 2);
		if(at + 1 != form.count()) failDefinition(form, name, "def takes a name, maybe a docstring, and a value");
		made.global = &global(name);
		setPending(*made.global, compileValueInto(*this, *made.global, form.at(at), context), false);
	} else if(head == "defhook") {
		if(form.count() > 3 || (form.count() == 3 && form.at(2).kind() != Kind::String))
			failDefinition(form, name, "defhook takes a name, and maybe a docstring");
		made.doc = form.count() == 3 ? std::string(form.at(2).text()) : "";
		made.global = &global(name); // its value is its name, so `(run-hooks after-save)` reads as it means
		setPending(*made.global, compileValueInto(*this, *made.global, heap.string(name), context), false);
	} else {
		defineVocabulary(made, form, context);
	}
	return made;
}

Definition& Machine::addDefinition(const Value& form, const std::string& kind, const std::string& name,
                                   const std::string& author, bool strict) {
	const auto taken = definitionNames_.find(name);
	if(strict && taken != definitionNames_.end())
		failDefinition(form, name,
		               "\"" + notation::Lexer::excerpt(name) + "\" is defined twice: at " +
		                   describePlace(definitions_[taken->second]->place) + " and at " +
		                   describePlace(form.place()));
	auto definition = std::make_unique<Definition>();
	definition->kind = kind;
	definition->name = name;
	definition->author = author;
	definition->place = form.place();
	Definition& made = *definition;
	if(taken != definitionNames_.end()) {
		definitions_[taken->second] = std::move(definition);
		compiled_ = std::min(compiled_, taken->second);
	} else {
		definitionNames_.emplace(name, definitions_.size());
		definitions_.push_back(std::move(definition));
	}
	return made;
}

void Machine::forgetDefinition(std::string_view name) {
	const auto found = definitionNames_.find(name);
	if(found == definitionNames_.end()) return;
	const std::size_t at = found->second;
	if(Global* cell = definitions_[at]->global; cell && !cell->library && !cell->host) {
		cell->state = Global::State::Undefined;
		cell->value = Value();
		cell->thunk = nullptr;
		cell->macro = false;
		cell->view = false;
		cell->pending = nullptr;
	}
	definitions_.erase(definitions_.begin() + static_cast<std::ptrdiff_t>(at));
	definitionNames_.erase(found);
	for(auto& [other, index] : definitionNames_)
		if(index > at) --index;
	compiled_ = std::min(compiled_, at);
}

void Machine::orderDefinitions(const std::vector<std::string>& names) {
	std::vector<std::unique_ptr<Definition>> ordered;
	ordered.reserve(definitions_.size());
	for(const std::string& name : names)
		if(const auto found = definitionNames_.find(name);
		   found != definitionNames_.end() && definitions_[found->second])
			ordered.push_back(std::move(definitions_[found->second]));
	for(auto& definition : definitions_)
		if(definition) ordered.push_back(std::move(definition));
	definitions_ = std::move(ordered);
	// The same names, one each, only in another order: each keeps its entry and takes its new place
	for(std::size_t at = 0; at < definitions_.size(); ++at) definitionNames_.find(definitions_[at]->name)->second = at;
	compiled_ = 0; // compilePending() passes over what is compiled
}

Value Machine::commandData(Definition& definition, const Value& form, const CompileContext& context) {
	std::size_t at = pastDoc(form, 2);
	const Value data = optionsOf(*this, form, at, definition.name);
	if(at >= form.count() || form.at(at).kind() != Kind::Vector)
		failDefinition(form, definition.name, "defcommand takes its parameters, a vector, before its body");
	std::vector<Value> function = {form.at(1)};
	for(std::size_t item = at; item < form.count(); ++item) function.push_back(form.at(item));
	definition.global = &global(definition.name);
	const Value fn = listOf(*this, "fn", std::move(function), form.place());
	setPending(*definition.global, compileFunctionInto(*this, *definition.global, fn, context), false);
	return data;
}

Value Machine::customData(Definition& definition, const Value& form, const CompileContext& context) {
	definition.doc = docAt(form, 3);
	std::size_t at = pastDoc(form, 3);
	const Value data = optionsOf(*this, form, at, definition.name);
	if(at != form.count())
		failDefinition(form, definition.name, "defcustom takes a name, a value, maybe a docstring, and options");
	definition.global = &global(definition.name);
	setPending(*definition.global, compileValueInto(*this, *definition.global, form.at(2), context), false);
	return data;
}

Value Machine::screenData(const Definition& definition, const Value& form) {
	std::size_t at = pastDoc(form, 2);
	const Value options = optionsOf(*this, form, at, definition.name);
	if(at + 1 != form.count())
		failDefinition(form, definition.name, "defscreen holds one root node, after its options");
	const std::vector<Value> both = {options, form.at(at)};
	return heap.sequence(Kind::Vector, std::span<const Value>(both), form.place());
}

Value Machine::sectionData(Definition& definition, const Value& form) {
	const bool state = definition.kind == "defstate";
	std::size_t at = pastDoc(form, 2);
	if(state) { // (defstate name value "doc"? :type schema): the docstring may be the last item
		at = 3;
		if(at < form.count() && form.at(at).kind() == Kind::String) definition.doc = std::string(form.at(at++).text());
		const Value options = optionsOf(*this, form, at, definition.name);
		if(at != form.count())
			failDefinition(form, definition.name, "defstate takes a name, a value, maybe a docstring, and :type");
		for(std::size_t key = 0; key < options.count(); ++key)
			if(options.keyAt(key) != "type") failDefinition(form, definition.name, "defstate's only option is :type");
		const std::vector<Value> both = {form.at(2), options};
		return heap.sequence(Kind::Vector, std::span<const Value>(both), form.place());
	}
	if(at + 1 != form.count())
		failDefinition(form, definition.name, definition.kind + " takes a name, maybe a docstring, and one value");
	if(definition.kind == "defcomputed") // worked out as a `~form` is: a binding when it needs the running app
		return listOf(*this, "unquote", {form.at(at)}, form.place());
	return form.at(at);
}

Value Machine::componentData(Definition& definition, const Value& form) {
	const std::size_t at = pastDoc(form, 2);
	if(at + 1 >= form.count() || form.at(at).kind() != Kind::Map)
		failDefinition(form, definition.name,
		               "defcomponent takes a name, maybe a docstring, its parameters as a map of their defaults, and "
		               "a body that gives its node");
	const Value params = form.at(at);
	std::vector<Value> bindings; // each parameter is a name of the running app: `on` is "{{on}}"
	for(std::size_t key = 0; key < params.count(); ++key) {
		const Value name = heap.symbol(params.keyAt(key), form.place());
		if(name.text().empty() || name.text().contains('.') || Compiler::isSpecial(name.text()))
			failDefinition(form, definition.name, "a component's parameter is a plain name");
		bindings.push_back(name);
		bindings.push_back(listOf(*this, "quote", {name}, form.place()));
	}
	// :runsActions, the parameter whose items' `run` it runs (or true), before the body
	Value runsActions;
	std::size_t first = at + 1;
	while(first + 1 < form.count() && form.at(first).kind() == Kind::Keyword) {
		if(form.at(first).text() != "runsActions")
			failDefinition(form, definition.name, "defcomponent's only option is :runsActions");
		runsActions = form.at(first + 1);
		first += 2;
	}
	if(first >= form.count()) failDefinition(form, definition.name, "defcomponent needs a body that gives its node");
	std::vector<Value> body = {heap.string(definition.doc), listOf(*this, "quote", {params}, form.place()),
	                           listOf(*this, "quote", {runsActions}, form.place())};
	std::vector<Value> forms;
	for(std::size_t item = first; item < form.count(); ++item) forms.push_back(form.at(item));
	body.push_back(listOf(*this, "do", std::move(forms), form.place()));
	const Value made = listOf(*this, "%component", std::move(body), form.place());
	return listOf(*this, "let", {heap.sequence(Kind::Vector, std::move(bindings), form.place()), made}, form.place());
}

void Machine::defineVocabulary(Definition& definition, const Value& form, const CompileContext& context) {
	const std::string& kind = definition.kind;
	Value data;
	if(kind == "defcommand") {
		data = commandData(definition, form, context);
	} else if(kind == "defcustom") {
		data = customData(definition, form, context);
	} else if(kind == "defscreen") {
		data = screenData(definition, form);
	} else if(kind == "defcomponent") {
		CompileContext code = context;
		code.view = true;
		definition.pending = compileDataInto(*this, definition, componentData(definition, form), std::move(code), true);
		return;
	} else if(!sectionOfForm(kind).empty()) {
		data = sectionData(definition, form);
	} else if(kind == "defpart" || kind == "defdefaults") {
		std::size_t at = pastDoc(form, 2);
		data = optionsOf(*this, form, at, definition.name);
		if(at != form.count() || data.count() == 0)
			failDefinition(form, definition.name, kind + " takes a name, maybe a docstring, and :section value pairs");
	} else if(kind == "defkey") {
		const std::size_t at = pastDoc(form, 2);
		if(at + 1 != form.count())
			failDefinition(form, definition.name, "defkey takes a key, maybe a docstring, and what it runs");
		data = form.at(at);
	} else { // add-hook, remove-hook, advice: recorded, and the host runs them
		for(std::size_t item = 1; item < form.count(); ++item)
			if(item < 2 || docAt(form, item).empty()) definition.targets.emplace_back(form.at(item).text());
		definition.doc = docAt(form, 2);
		checkExtension(form, definition);
		return;
	}
	definition.pending = compileDataInto(*this, definition, data, context);
}

void Machine::compilePending(bool functionsOnly) {
	if(functionsOnly) { // compiled_ stays: a full compilePending() later still compiles the rest
		for(std::size_t at = compiled_; at < definitions_.size(); ++at)
			if(const Definition& definition = *definitions_[at]; definition.global && !definition.global->view)
				ensureCompiled(*definition.global);
		return;
	}
	for(; compiled_ < definitions_.size(); ++compiled_) {
		Definition& definition = *definitions_[compiled_];
		if(definition.global) ensureCompiled(*definition.global);
		if(definition.pending) std::exchange(definition.pending, nullptr)();
	}
}

void Machine::ensureCompiled(Global& cell) {
	if(cell.state != Global::State::Deferred) return;
	if(!cell.pending)
		throw Problem("\"" + notation::Lexer::excerpt(cell.name) + "\" is used while it is being compiled");
	const std::function<void()> pending = std::exchange(cell.pending, nullptr);
	/// A use after the compile failed says so, not that it is still being compiled.
	const auto failed = [&cell](const std::string& message, bool exhausted) {
		if(cell.state != Global::State::Deferred || cell.pending) return; // something else defined it meanwhile
		const std::string said =
		    "\"" + notation::Lexer::excerpt(cell.name) + "\" isn't defined: its definition failed: ";
		std::string why = message.starts_with(said) ? message : said + message; // said once, however often it is used
		cell.pending = [why = std::move(why), exhausted] { throw Problem(why, exhausted); };
	};
	try {
		pending();
	} catch(const LispError& error) {
		failed(error.message(), error.exhausted());
		throw;
	} catch(const Problem& problem) {
		failed(problem.message, problem.exhausted);
		throw;
	}
}

const Definition* Machine::definition(std::string_view name) const {
	const auto found = definitionNames_.find(name);
	return found == definitionNames_.end() ? nullptr : definitions_[found->second].get();
}

Value Machine::expand(Global& macro, std::span<const Value> arguments, Place place) {
	/// Keeps macro expansion on its own budget, until it ends.
	class OnMacroBudget {
	public:
		/// @brief Goes on the macro budget, unless an expansion around this one already did.
		/// @param machine The machine.
		explicit OnMacroBudget(Machine& machine) : machine_(machine), outer_(!machine.expanding_) {
			if(!outer_) return;
			saved_ = std::exchange(machine_.budget_.operations, machine_.macroOperations_);
			machine_.expanding_ = true;
		}
		/// @brief Goes back to the budget it was on.
		~OnMacroBudget() {
			if(!outer_) return;
			machine_.macroOperations_ = std::exchange(machine_.budget_.operations, saved_);
			machine_.expanding_ = false;
		}
		OnMacroBudget(const OnMacroBudget&) = delete;
		OnMacroBudget& operator=(const OnMacroBudget&) = delete;

	private:
		Machine& machine_;      ///< See the constructor.
		bool outer_;            ///< It is the one that went on the macro budget.
		std::size_t saved_ = 0; ///< The operations of the budget it was on.
	};
	const OnMacroBudget budget(*this);
	try {
		ensureCompiled(macro);
		spend(16); // an expansion costs something, however little it does
	} catch(const Problem& problem) {
		throw LispError(place.file ? *place.file : "", place.line, place.column, "", problem.message,
		                problem.exhausted);
	}
	try {
		const Value expansion = call(macro.value, arguments);
		return macro.library ? placedAtCall(*this, expansion, place, 0) : expansion;
	} catch(const LispError& error) {
		// A library macro's code has no place of its own to name: its error is the call's
		if(error.line() != 0) throw;
		throw LispError(place.file ? *place.file : "", place.line, place.column, error.definition(), error.message(),
		                error.exhausted());
	} catch(const Problem& problem) { // placing the expansion ran out of budget
		throw LispError(place.file ? *place.file : "", place.line, place.column, "", problem.message,
		                problem.exhausted);
	}
}

const AuthorSet* Machine::authorSet(const std::string& author) {
	std::vector<std::uint32_t> members;
	if(!author.empty()) {
		const auto known = std::ranges::find(authorNames_, author);
		members.push_back(static_cast<std::uint32_t>(known - authorNames_.begin()));
		if(known == authorNames_.end()) authorNames_.push_back(author);
	}
	const auto found = authorIndex_.find(members);
	if(found != authorIndex_.end()) return found->second;
	const AuthorSet* made = &authorSets_.emplace_back(AuthorSet{members});
	authorIndex_.emplace(std::move(members), made);
	return made;
}

const AuthorSet* Machine::unite(const AuthorSet* first, const AuthorSet* second) {
	if(first == second || second == noAuthors_) return first;
	if(first == noAuthors_) return second;
	const auto known = authorUnions_.find({first, second});
	if(known != authorUnions_.end()) return known->second;
	std::vector<std::uint32_t> members;
	std::ranges::set_union(first->authors, second->authors, std::back_inserter(members));
	const AuthorSet* made = nullptr;
	if(const auto found = authorIndex_.find(members); found != authorIndex_.end()) {
		made = found->second;
	} else {
		made = &authorSets_.emplace_back(AuthorSet{members});
		authorIndex_.emplace(std::move(members), made);
	}
	authorUnions_.emplace(std::make_pair(first, second), made);
	return made;
}

std::vector<std::string> Machine::authorNames(const AuthorSet* authors) const {
	std::vector<std::string> names;
	if(!authors) return names;
	names.reserve(authors->authors.size());
	for(const std::uint32_t author : authors->authors) names.push_back(authorNames_[author]);
	std::ranges::sort(names);
	return names;
}

namespace {

/// @brief A set's authors' names, sorted: worked out the first time, then kept with the set, which is interned and
/// lasts as long as the machine, as the names do.
/// @param set The set.
/// @param names The authors' names, by number.
/// @return Them.
const std::vector<std::string>& namesOf(const AuthorSet& set, const std::vector<std::string>& names) {
	if(set.names.size() != set.authors.size()) {
		set.names.clear();
		set.names.reserve(set.authors.size());
		for(const std::uint32_t author : set.authors) set.names.push_back(names[author]);
		std::ranges::sort(set.names);
	}
	return set.names;
}

} // namespace

const std::vector<std::string>& Machine::authorsThatRan() const { return namesOf(*ran_, authorNames_); }

void Machine::workOutDefinitions() {
	for(const auto& definition : definitions_) {
		if(!definition->global || definition->global->state != Global::State::Lazy) continue;
		try {
			static_cast<void>(force(*definition->global));
		} catch(const LispError& error) {
			if(!error.definition().empty()) throw;
			throw LispError(error.file(), error.line(), error.column(), definition->name, error.message(),
			                error.exhausted());
		}
	}
}

const std::vector<std::string>& Machine::authorsOnStack() const {
	return namesOf(frames_.empty() ? *noAuthors_ : *frames_.back().authors, authorNames_);
}

std::string describePlace(Place place) {
	const std::string text = place.file && !place.file->empty() ? *place.file + ": " : "";
	return text + "line " + std::to_string(place.line) + ", column " + std::to_string(place.column);
}

} // namespace affresco::lisp
