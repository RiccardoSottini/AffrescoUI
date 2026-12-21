/// @file
/// detail::takeOut() (TakeOut.hpp): a stretch of main taken out of a later document by a three-way merge, refused
/// for a data model later commits changed too.

#include "layers/TakeOut.hpp"

#include "review/Merge.hpp"

#include <set>

namespace affresco::vcs::detail {

namespace {

/// A data model of a document, by name.
/// @param document The document.
/// @param name The model's name.
/// @return It, or null if the document has none by that name.
json modelOf(const json& document, const std::string& name) {
	const auto models = document.find("models");
	if(models == document.end() || !models->is_object() || !models->contains(name)) return json();
	return (*models)[name];
}

/// Finds a model the stretch changed that a later commit changed too.
/// @param after The document after the stretch.
/// @param now The later document.
/// @param before The document before the stretch.
/// @return The model's name, or "" if there is none.
std::string changedModel(const json& after, const json& now, const json& before) {
	std::set<std::string> names;
	for(const json* side : {&after, &before})
		if(const auto models = side->find("models"); models != side->end() && models->is_object())
			for(const auto& [name, model] : models->items()) names.insert(name);
	for(const std::string& name : names) {
		const json was = modelOf(after, name), is = modelOf(now, name), had = modelOf(before, name);
		if(was == had || is.is_null()) continue; // the stretch left it alone, or a later change removed it
		if(!merge(was, is, had).clean()) return name;
	}
	return {};
}

} // namespace

TakenOut takeOut(const json& after, const json& now, const json& before, const MergeOptions& settle) {
	TakenOut taken;
	taken.model = changedModel(after, now, before);
	if(taken.model.empty()) taken.merged = merge(after, now, before, settle);
	return taken;
}

} // namespace affresco::vcs::detail
