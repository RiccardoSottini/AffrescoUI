/// @file
/// Counts what an operation asks for (Cost.hpp).

#include "Cost.hpp"

#include <algorithm>
#include <utility>

namespace affresco::graphql {

namespace {

constexpr std::size_t mostLevels = 64; ///< Selections inside one another, with the fragments put in.

/// An error of a limit. @param message What is too much. @param at Where. @return It.
Error tooMuch(std::string message, Location at) {
	Error error{.message = std::move(message), .locations = {at}};
	error.refusal.kind = server::RefusalKind::Limit;
	return error;
}

} // namespace

std::optional<Error> Counter::check(const std::vector<Selection>& selections) {
	try {
		(void)cost(selections, 1);
	} catch(const Stop& stop) {
		return stop.error;
	}
	return std::nullopt;
}

Counter::Cost Counter::cost(const std::vector<Selection>& selections, std::size_t level) {
	Cost all{.levels = 1};
	for(const Selection& selection : selections) {
		const Cost one = cost(selection, level);
		all.fields += one.fields;
		all.aliases += one.aliases;
		all.levels = std::max(all.levels, one.levels + 1);
		if(all.fields > Limits::fields)
			throw Stop(tooMuch("This asks for more than " + std::to_string(Limits::fields) + " fields.", selection.at));
		if(all.aliases > Limits::aliases)
			throw Stop(
			    tooMuch("This gives more than " + std::to_string(Limits::aliases) + " fields a name of their own.",
				        selection.at));
		if(level + one.levels > mostLevels) throw Stop(tooMuch("This nests too deeply.", selection.at));
	}
	return all;
}

Counter::Cost Counter::cost(const Selection& selection, std::size_t level) {
	if(level >= mostLevels) throw Stop(tooMuch("This nests too deeply.", selection.at));
	if(selection.kind == Selection::Kind::Spread) return fragment(selection, level);
	Cost made;
	if(!selection.selections.empty()) made = cost(selection.selections, level + 1);
	if(selection.kind == Selection::Kind::Inline) return made;
	++made.fields;
	if(!selection.alias.empty()) ++made.aliases;
	return made;
}

Counter::Cost Counter::fragment(const Selection& selection, std::size_t level) {
	const Fragment* found = document_.fragment(selection.name);
	if(!found) return {}; // validate() says so
	const auto [entry, isNew] = known_.try_emplace(selection.name);
	if(const std::optional<Cost>& known = entry->second) return *known;
	if(!isNew) {
		Error error{.message = "The fragment \"" + selection.name + "\" spreads itself.", .locations = {selection.at}};
		throw Stop(std::move(error));
	}
	const Cost made = cost(found->selections, level + 1);
	known_.insert_or_assign(selection.name, made);
	return made;
}

} // namespace affresco::graphql
