/// @file
/// The table of def-forms (DefForms.hpp): built once from the language's own, and again when a module adds some. A
/// reader takes the table as it stands, without a lock; one replaced is kept, as a form handed out must last.

#include "affresco/notation/DefForms.hpp"

#include "affresco/notation/Words.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <iterator>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::notation {

namespace {

/// The places of the table: a power of two, at least twice maxDefForms, so that a search ends soon.
constexpr std::size_t places = 256;

/// The most def-forms there may be.
constexpr std::size_t maxDefForms = places / 2;

/// Every def-form, and where each word is. In arrays, so that a reader, which is noexcept, can make the first one.
struct Table {
	std::array<const DefForm*, maxDefForms> forms{}; ///< In the order registered; null after the last.
	std::size_t count = 0;                           ///< How many there are.
	std::array<const DefForm*, places> found{};      ///< By word: a form is at placeOf() its word, or right after.

	/// The forms there are. @return They, in the order registered.
	[[nodiscard]] std::span<const DefForm* const> all() const noexcept { return std::span(forms).first(count); }
};
static_assert(std::size(languageDefForms) <= maxDefForms);

/// Where a search for a word starts: a program's words are short, and few share a length and these three letters.
/// @param word The word, not empty.
/// @return The place.
std::size_t placeOf(std::string_view word) noexcept {
	const auto letter = [&](std::size_t at) { return static_cast<std::size_t>(static_cast<unsigned char>(word[at])); };
	const std::size_t size = word.size();
	return (size * 31 + letter(size - 1) * 7 + letter(size / 2) * 13 + letter(size - size / 3 - 1) * 3) % places;
}

/// Adds a form to a table, after those of the same word.
/// @param table The table, which has room for it (check()).
/// @param form The form.
void add(Table& table, const DefForm& form) noexcept {
	std::size_t at = placeOf(form.name);
	while(table.found[at] != nullptr) at = (at + 1) % places;
	table.found[at] = &form;
	table.forms[table.count++] = &form;
}

/// The language's own forms, in a table.
/// @return It.
const Table* languageTable() noexcept {
	static const Table table = [] {
		Table made;
		for(const DefForm& form : languageDefForms) add(made, form);
		return made;
	}();
	return &table;
}

/// The table there is now.
/// @return Where it is held.
std::atomic<const Table*>& current() noexcept {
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
	if(table.count >= maxDefForms) refuse("is one too many");
	for(const DefForm* other : table.all()) {
		if(other->name != form.name) continue;
		if(other->documents.meets(form.documents))
			refuse("is \"" + std::string(other->owner) + "\"'s already, in the same kind of document");
		if(other->address != form.address || other->prefix != form.prefix)
			refuse("has another address than in the other kinds of document");
	}
}

} // namespace

const DefForm* defForm(std::string_view word) noexcept {
	return find(word, [](const DefForm&) noexcept { return true; });
}

const DefForm* defForm(std::string_view word, DocumentKind document) noexcept {
	return find(word, [document](const DefForm& form) noexcept { return form.documents.contains(document); });
}

std::vector<const DefForm*> defForms() {
	const std::span<const DefForm* const> all = current().load(std::memory_order_acquire)->all();
	return {all.begin(), all.end()};
}

void registerDefForms(std::span<const DefForm> forms) {
	static std::mutex adding;
	static std::vector<std::unique_ptr<const Table>> kept; // for good: a reader may hold one
	const std::scoped_lock lock(adding);
	const Table& before = *current().load(std::memory_order_acquire);
	auto made = std::make_unique<Table>(before);
	for(const DefForm& form : forms) {
		if(std::ranges::contains(before.all(), &form)) continue;
		check(*made, form);
		add(*made, form);
	}
	if(made->count == before.count) return;
	current().store(made.get(), std::memory_order_release);
	kept.push_back(std::move(made));
}

} // namespace affresco::notation
