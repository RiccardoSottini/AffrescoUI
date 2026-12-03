/// @file
/// @brief The change of a running program in place (Rebuild.hpp, Program::redefine()): the definitions that changed,
/// and those that use them, are defined again in the machine that ran the earlier version.

#include "program/Rebuild.hpp"

#include "machine/Definitions.hpp"
#include "machine/Namespaces.hpp"
#include "program/TopLevel.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::lisp {

namespace {

/// @brief Whether a name is one of the language's own globals (or a primitive defined before any program).
/// @param machine A machine that has loaded a program.
/// @param name The name.
/// @return true if so.
bool isLanguageName(const Machine& machine, std::string_view name) {
	static const std::set<std::string, std::less<>> language = [] {
		const std::vector<std::string> all = Interpreter().machine().globalNames();
		return std::set<std::string, std::less<>>(all.begin(), all.end());
	}();
	const Definition* definition = machine.definition(name);
	return language.contains(name) || (definition && definition->global && definition->global->host);
}

/// @brief The entries a redefinition defines again: those that changed, and those that use one that changed or went,
/// over and over, by the uses of the new version's build.
/// @param built The new version's build record.
/// @param seeds The names that changed or went.
/// @param names Each entry of the new version's place, by its name.
/// @param entries The new version's entries.
/// @param removed The names that went.
/// @return Each entry's: whether it is defined again.
std::vector<bool> redefined(const BuildRecord& built, std::vector<std::string> seeds,
                            const std::map<std::string, std::size_t>& names, const std::vector<Entry>& entries,
                            const std::vector<std::string>& removed) {
	std::vector<bool> again(names.size(), false);
	for(const std::string& name : seeds)
		if(const auto found = names.find(name); found != names.end()) again[found->second] = true;
	// The build's words of a name that went were left out: it isn't an entry now
	markNaming(entries, {removed.begin(), removed.end()}, again, seeds);
	while(!seeds.empty()) {
		const auto [first, last] = built.users.equal_range(seeds.back());
		seeds.pop_back();
		for(const auto& [used, user] : std::ranges::subrange(first, last)) {
			const std::string& name = built.definitions[user]->name;
			const auto found = names.find(name);
			if(found == names.end() || again[found->second]) continue;
			again[found->second] = true;
			seeds.push_back(name);
		}
	}
	return again;
}

/// @brief What a later version changes, by name.
struct InPlace {
	std::vector<std::string> changed; ///< The entries that changed or came.
	std::vector<std::string> removed; ///< Those that went.
};

/// @brief Whether an entry that changed or came can be defined in place.
/// @param machine The machine, which loaded the earlier version.
/// @param entry The entry.
/// @param had Whether the earlier version had it.
/// @return false where it may reach anywhere, is named as the language's, or is now another kind of definition.
bool changesInPlace(const Machine& machine, const Entry& entry, bool had) {
	const std::string kind = headOf(entry.text);
	return !reachesAnywhere(kind) && !isLanguageName(machine, entry.name) &&
	       (!had || machine.definition(entry.name)->kind == kind);
}

/// @brief Whether a definition that went can be taken away in place.
/// @param machine The interpreter's machine.
/// @param entry Its entry in the earlier version.
/// @return false for a macro gone (what it expanded into keeps its code, and its calls hold nothing of it) or a name
/// the language's.
bool removesInPlace(const Machine& machine, const Entry& entry) {
	return !isLanguageName(machine, entry.name) && !reachesAnywhere(headOf(entry.text));
}

/// @brief What a later version changes of the program an interpreter loaded, if it can be changed in place.
/// @param machine The interpreter's machine, which loaded the earlier version.
/// @param entries The later version's entries. @param names Their places, by name.
/// @param before The earlier version's entries. @param beforeNames Their places, by name.
/// @return The names that changed, then those that went; std::nullopt where only a new interpreter can be sure.
std::optional<InPlace> changeInPlace(const Machine& machine, const std::vector<Entry>& entries,
                                     const std::map<std::string, std::size_t>& names, const std::vector<Entry>& before,
                                     const std::map<std::string, std::size_t>& beforeNames) {
	for(const auto& definition : machine.definitions())
		if(!beforeNames.contains(definition->name) || isExtensionWord(definition->kind)) return std::nullopt; // advice
	InPlace change;
	for(const Entry& entry : entries) {
		const auto was = beforeNames.find(entry.name);
		const Entry* old = was == beforeNames.end() ? nullptr : &before[was->second];
		if(unchangedEntry(old, entry)) continue;
		if(!changesInPlace(machine, entry, old != nullptr)) return std::nullopt;
		change.changed.push_back(entry.name);
	}
	for(const Entry& entry : before)
		if(!names.contains(entry.name)) {
			if(!removesInPlace(machine, entry)) return std::nullopt;
			change.removed.push_back(entry.name);
		}
	return change;
}

/// @brief Defines again the entries marked, and takes away those that went, in a machine that loaded the program.
/// @param machine The machine.
/// @param entries The later version's entries.
/// @param again Which to define again.
/// @param removed The names that went.
/// @throws LispError If one doesn't read, define or compile: the machine is then half changed.
void defineAgain(Machine& machine, const std::vector<Entry>& entries, const std::vector<bool>& again,
                 const std::vector<std::string>& removed) {
	for(const std::string& name : removed) machine.forgetDefinition(name);
	for(std::size_t at = 0; at < entries.size(); ++at) {
		if(!again[at]) continue;
		const Entry& entry = entries[at];
		machine.heap.setBudget(nullptr); // reading is bounded by the text's size, as load()'s
		const std::optional<Value> read = readEntry(machine.heap, entry.text, entry.file, entry.line, entry.column);
		machine.heap.setBudget(&machine.budget());
		if(!read || definitionAddress(*read).second != entry.name)
			throw LispError(entry.file, entry.line, entry.column, entry.name, "an entry's text defines its own name");
		static_cast<void>(machine.define(*read, entry.author, machine.authorSet(entry.author), false));
	}
	machine.compilePending(true);
	machine.workOutDefinitions();
	std::vector<std::string> order; // load()'s: the macros, then the rest, each in the order of the entries
	for(const bool macros : {true, false})
		for(const Entry& entry : entries)
			if((machine.definition(entry.name)->kind == "defmacro") == macros) order.push_back(entry.name);
	machine.orderDefinitions(order);
}

/// @brief A machine's budget, as it was, back however a change ends.
class RestoredBudget {
public:
	/// @brief Keeps the budget, and gives the machine another. @param machine The machine. @param budget The other.
	RestoredBudget(Machine& machine, const Budget& budget) : machine_(machine), saved_(machine.budget()) {
		machine.budget() = budget;
	}
	RestoredBudget(const RestoredBudget&) = delete;
	RestoredBudget& operator=(const RestoredBudget&) = delete;
	RestoredBudget(RestoredBudget&&) = delete;
	RestoredBudget& operator=(RestoredBudget&&) = delete;
	/// @brief Puts it back.
	~RestoredBudget() {
		machine_.heap.setBudget(&machine_.budget());
		machine_.budget() = saved_;
	}

private:
	Machine& machine_; ///< The machine.
	Budget saved_;     ///< Its budget.
};

} // namespace

bool Program::redefine(Interpreter& interpreter, const Program& before, const BuildRecord& built, const Limits& limits,
                       std::size_t* bytesLeft) const {
	Machine& machine = interpreter.machine();
	// With the same ns forms, the aliases the machine's code was compiled with are this version's too
	if(before.namespaces_ != namespaces_ || machine.namespaces().programless() != namespaces_.empty() ||
	   machine.definitions().size() != before.entries_.size())
		return false;
	std::optional<InPlace> change = changeInPlace(machine, entries_, names_, before.entries_, before.names_);
	if(!change) return false;
	if(change->changed.empty() && change->removed.empty()) return true;
	std::vector<std::string> seeds = change->changed;
	seeds.insert(seeds.end(), change->removed.begin(), change->removed.end());
	const std::vector<bool> again = redefined(built, std::move(seeds), names_, entries_, change->removed);
	const RestoredBudget restore(machine, limits.budget);
	return leavingAsLispError(machine, [&] {
		if(!namespaces_.empty())
			if(const DefinitionsByFile definedIn = definitionsByFile(entries_);
			   definedIn != definitionsByFile(before.entries_))
				applyNamespaces(machine, namespaces_, definedIn); // what each file's namespace holds, as load() has it
		defineAgain(machine, entries_, again, change->removed);
		if(bytesLeft) *bytesLeft = machine.budget().bytes;
		countRedefinition(static_cast<std::size_t>(std::ranges::count(again, true)));
		return true;
	});
}
} // namespace affresco::lisp
