/// @file
/// Globals and definitions (Machine.hpp): what the definition forms mean, and who wrote what.

#include "compiler/Compiler.hpp"
#include "machine/Definitions.hpp"
#include "machine/DefinitionsParts.hpp"
#include "machine/Machine.hpp"

#include <affresco/lisp/Program.hpp>
#include <affresco/notation/Lexer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <functional>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// The forms that define one member of a section of the document, and that section.
constexpr std::array<std::pair<std::string_view, std::string_view>, 8> sectionForms{{{"defstate", "state"},
                                                                                     {"defcomputed", "computed"},
                                                                                     {"defstyle", "styles"},
                                                                                     {"defcomponent", "components"},
                                                                                     {"defmenu", "menus"},
                                                                                     {"deftokens", "tokens"},
                                                                                     {"defform", "forms"},
                                                                                     {"defmaterial", "materials"}}};

/// Adds a cell.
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

/// Tells whether a form was written where a program can see it: read from a program's text, not made by code
/// or read from the language's own (Library.cpp reads an entry as "<library>").
/// @param form The form.
/// @return true if so.
bool isWrittenByProgram(const Value& form) noexcept {
	const Place place = form.place();
	return place.line != 0 && place.file && *place.file != "<library>";
}

/// A library macro's expansion, each list and vector the macro made given the call's place, so that an error in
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

/// The definition forms, besides the sections' (sectionForms), and how many items they need at least.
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

/// The definition forms that hold code or data of their own, and how many items they need at least.
/// @param head A form's head.
/// @return The least items, or 0 if it is no such form.
std::size_t leastItems(std::string_view head) noexcept {
	if(!sectionOfForm(head).empty()) return 3;
	// NOLINTNEXTLINE(readability-qualified-auto): std::array's iterator is a pointer only in some standard libraries
	const auto found = std::ranges::find(definitionForms, head, &std::pair<std::string_view, std::size_t>::first);
	return found == definitionForms.end() ? 0 : found->second;
}

} // namespace

[[noreturn]] void failDefinition(const Value& form, const std::string& definition, const std::string& message) {
	const Place place = form.place();
	throw LispError(place.file ? *place.file : "", place.line, place.column, definition, message);
}

std::string docAt(const Value& form, std::size_t at) {
	if(at + 1 >= form.count() || form.at(at).kind() != Kind::String) return "";
	return std::string(form.at(at).text());
}

std::size_t pastDoc(const Value& form, std::size_t at) {
	return at + 1 < form.count() && form.at(at).kind() == Kind::String ? at + 1 : at;
}

Value listOf(Machine& machine, std::string_view name, std::vector<Value> items, Place place) {
	items.insert(items.begin(), machine.heap.symbol(name, place));
	return machine.heap.sequence(Kind::List, std::move(items), place);
}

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

std::function<void()> compileValueInto(Machine& machine, Global& global, const Value& form, CompileContext context) {
	return [&machine, &global, form, context = std::move(context)] {
		const std::uint64_t saved = std::exchange(machine.gensymCounter(), 0);
		global.thunk = Compiler(machine, context).thunk(form);
		machine.gensymCounter() = saved;
		global.state = Global::State::Lazy;
	};
}

void setPending(Global& global, std::function<void()> pending, bool macro) {
	global.pending = std::move(pending);
	global.state = Global::State::Deferred;
	global.macro = macro;
	global.library = false;
	global.uses = {};
}

namespace {

/// Refuses a name no definition may have.
/// @param form The form.
/// @param name The name.
void checkName(const Value& form, const std::string& name) {
	if(Compiler::isSpecial(name))
		failDefinition(form, name,
		               "\"" + notation::Lexer::excerpt(name) + "\" is a form of the language, and can't be redefined");
	if(name.starts_with('%')) failDefinition(form, name, "a name starting with % is the language's own");
}

/// The name of an extension: its head and the words it joins, past any docstring.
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

/// Refuses a definition form that misses items, or whose name no definition may have.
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

/// Refuses a top-level form of a program that is no definition: `include` and `ns`, which only a file an app
/// loads from its folder holds, and a form without a name.
/// @param form The form.
/// @param head Its head's word.
void checkDefinitionForm(const Value& form, std::string_view head) {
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
}

} // namespace

bool isDefinitionWord(std::string_view word) noexcept { return leastItems(word) != 0; }

bool isExtensionWord(std::string_view word) noexcept {
	return word == "add-hook" || word == "remove-hook" || word == "advice";
}

std::pair<std::string, std::string> definitionAddress(const Value& form) {
	const std::string head(headWord(form));
	checkDefinitionForm(form, head);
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
	// A use after the compile failed says so, not that it is still being compiled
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
	// Keeps macro expansion on its own budget, until it ends
	class OnMacroBudget {
	public:
		// Puts the machine on the macro budget, unless an expansion around this one already did
		explicit OnMacroBudget(Machine& machine) : machine_(machine), outer_(!machine.expanding_) {
			if(!outer_) return;
			saved_ = std::exchange(machine_.budget_.operations, machine_.macroOperations_);
			machine_.expanding_ = true;
		}
		// Goes back to the budget it was on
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

namespace {

/// A set's authors' names, sorted: worked out the first time, then kept with the set, which is interned and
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
