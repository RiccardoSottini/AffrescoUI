/// @file
/// The table of def-forms (DefForms.hpp): built once from the language's own, and again when a module adds some. A
/// reader takes the table as it stands, without a lock; one replaced is kept, as a form handed out must last.

#include "affresco/notation/DefForms.hpp"

#include "affresco/notation/Words.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

namespace affresco::notation {

namespace {

/// The places of the table: a power of two, at least twice maxDefForms, so that a search ends soon.
constexpr std::size_t places = 256;

/// The most def-forms there may be.
constexpr std::size_t maxDefForms = places / 2;

/// Every def-form, and where each word is.
struct Table {
	std::vector<const DefForm*> forms;          ///< In the order registered.
	std::array<const DefForm*, places> found{}; ///< By word: a form is at placeOf() its word, or right after.
};

/// Where a search for a word starts: a program's words are short, and few share a length and these three letters.
/// @param word The word, not empty.
/// @return The place.
std::size_t placeOf(std::string_view word) noexcept {
	const auto letter = [&](std::size_t at) { return static_cast<std::size_t>(static_cast<unsigned char>(word[at])); };
	const std::size_t size = word.size();
	return (size * 31 + letter(size - 1) * 7 + letter(size / 2) * 13 + letter(size - size / 3 - 1) * 3) % places;
}

/// Adds a form to a table, after those of the same word.
/// @param table The table.
/// @param form The form.
void add(Table& table, const DefForm& form) {
	std::size_t at = placeOf(form.name);
	while(table.found[at] != nullptr) at = (at + 1) % places;
	table.found[at] = &form;
	table.forms.push_back(&form);
}

/// The language's own forms, in a table.
/// @return It.
const Table* languageTable() {
	static const Table table = [] {
		Table made;
		for(const DefForm& form : languageDefForms) add(made, form);
		return made;
	}();
	return &table;
}

/// The table there is now.
/// @return Where it is held.
std::atomic<const Table*>& current() {
	static std::atomic<const Table*> table = languageTable();
	return table;
}

/// Finds the first form of a word that a test takes.
/// @tparam Test What tells whether a form is the one: (const DefForm&) → bool.
/// @param word The word.
/// @param test It.
/// @return The form, or nullptr.
template <class Test> const DefForm* find(std::string_view word, const Test& test) noexcept {
	if(word.empty()) return nullptr;
	const Table& table = *current().load(std::memory_order_acquire);
	for(std::size_t at = placeOf(word); table.found[at] != nullptr; at = (at + 1) % places)
		if(table.found[at]->name == word && test(*table.found[at])) return table.found[at];
	return nullptr;
}

/// Refuses a form that can't be added to a table.
/// @param table The table, with the forms before it.
/// @param form The form.
/// @throws std::logic_error Saying why.
void check(const Table& table, const DefForm& form) {
	const auto refuse = [&](const std::string& why) {
		throw std::logic_error("the def-form \"" + std::string(form.name) + "\" " + why);
	};
	if(!isPlainWord(form.name)) refuse("isn't a plain word");
	if(form.owner.empty() || form.sentence.empty()) refuse("needs its module's name and a sentence");
	if(form.takes.arguments && form.runs == DefRuns::Nothing) refuse("takes arguments, so it defines a function");
	if(table.forms.size() >= maxDefForms) refuse("is one too many");
	for(const DefForm* other : table.forms) {
		if(other->name != form.name) continue;
		if(other->documents.meets(form.documents))
			refuse("is \"" + std::string(other->owner) + "\"'s already, in the same kind of document");
		if(other->address != form.address || other->prefix != form.prefix)
			refuse("has another address than in the other kinds of document");
	}
}

} // namespace

const DefForm* defForm(std::string_view word) noexcept {
	return find(word, [](const DefForm&) { return true; });
}

const DefForm* defForm(std::string_view word, DocumentKind document) noexcept {
	return find(word, [document](const DefForm& form) { return form.documents.contains(document); });
}

std::vector<const DefForm*> defForms() { return current().load(std::memory_order_acquire)->forms; }

void registerDefForms(std::span<const DefForm> forms) {
	static std::mutex adding;
	static std::vector<std::unique_ptr<const Table>> kept; // for good: a reader may hold one
	const std::scoped_lock lock(adding);
	const Table& before = *current().load(std::memory_order_acquire);
	auto made = std::make_unique<Table>(before);
	for(const DefForm& form : forms) {
		if(std::ranges::find(before.forms, &form) != before.forms.end()) continue;
		check(*made, form);
		add(*made, form);
	}
	if(made->forms.size() == before.forms.size()) return;
	current().store(made.get(), std::memory_order_release);
	kept.push_back(std::move(made));
}

} // namespace affresco::notation
