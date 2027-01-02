/// @file
/// The values an infrastructure's keys hold, read as data: nothing in them runs (Builder.hpp).

#include "Builder.hpp"

#include <affresco/notation/Notation.hpp>

#include <exception>
#include <optional>
#include <string>

namespace affresco::infrastructure {

using server::failAt;
using server::Form;

std::optional<std::string> literalOf(const server::Form& form) {
	std::optional<std::string> text = server::textOf(form);
	if(text && (text->contains("${") || text->contains("%{")))
		failAt(form, "", "a text here is only itself: a provider's tool would work out what is in ${...} or %{...}");
	return text;
}

json Builder::valueOf(const Form& form, int depth) {
	if(depth > SourceLimits::depth) failAt(form, "", "a value goes too deep, or names itself");
	if(std::optional<std::string> text = literalOf(form)) return *std::move(text);
	if(form.isWord()) return wordValue(form, depth);
	if(form.isKeyword()) return form.text.substr(1);
	if(form.starts('(')) return productValue(form, depth);
	if(form.starts('[')) {
		json list = json::array();
		for(const Form& item : server::inside(form)) list.push_back(valueOf(item, depth + 1));
		return list;
	}
	if(form.starts('{')) {
		json map = json::object();
		for(const server::Pair& member : server::membersOf(form, "")) {
			if(map.contains(member.name)) failAt(member.key, "", member.key.text + " is said twice");
			map[member.name] = valueOf(member.value, depth + 1);
		}
		return map;
	}
	try {
		if(json value = notation::read(form.text, notation::Notation::Lisp); value.is_number()) return value;
		// NOLINTNEXTLINE(bugprone-empty-catch): said below, with its place
	} catch(const std::exception&) {
	}
	failAt(form, "", "this isn't data: an infrastructure holds no code");
}

json Builder::wordValue(const Form& form, int depth) {
	if(form.text == "true") return true;
	if(form.text == "false") return false;
	if(form.text == "nil") return nullptr;
	const auto def = defs_.find(form.text);
	return def == defs_.end() ? json(form.text) : valueOf(def->second, depth + 1);
}

json Builder::productValue(const Form& form, int depth) {
	const std::vector<Form> items = server::inside(form);
	if(items.empty() || !items.front().isWord()) failAt(form, "", "expected a word first: (sqlite \"shop.sqlite\")");
	json product = {{"type", items.front().text}};
	std::size_t from = 1;
	if(from < items.size() && !items[from].isKeyword()) product["value"] = valueOf(items[from++], depth + 1);
	for(const server::Pair& pair : server::pairsOf(items, from, ""))
		product[pair.name] = valueOf(pair.value, depth + 1);
	if(from != items.size()) failAt(items[from], "", "expected a keyword and a value here");
	return product;
}

} // namespace affresco::infrastructure
