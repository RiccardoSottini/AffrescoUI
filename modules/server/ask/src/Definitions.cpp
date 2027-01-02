/// @file
/// A program read cheaply (Definitions.hpp).

#include "affresco/ask/Definitions.hpp"

#include <affresco/contract/Contract.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <functional>
#include <map>
#include <set>
#include <utility>

namespace affresco::ask {

namespace {

constexpr std::string_view root = "/server/program"; ///< What every address begins with.

/// Writes a part of a JSON Pointer. @param part It. @return It escaped.
std::string pointerPart(std::string_view part) {
	std::string escaped;
	for(const char c : part) {
		if(c == '~') escaped += "~0";
		else if(c == '/') escaped += "~1";
		else escaped += c;
	}
	return escaped;
}

/// Tells of every definition's text in a program. @param value A folder, a file or a text. @param at Its address.
/// @param found Given each address, name and text.
void eachText(const json& value, const std::string& at,
              const std::function<void(const std::string&, const std::string&, const std::string&)>& found) {
	if(!value.is_object()) return;
	for(const auto& [name, inner] : value.items()) {
		const std::string address = at + "/" + pointerPart(name);
		if(const auto* text = inner.get_ptr<const std::string*>()) found(address, name, *text);
		else eachText(inner, address, found);
	}
}

/// What a definition's text says of itself.
struct Heading {
	std::string kind;  ///< Its word.
	std::string about; ///< Its sentence.
};
/// Reads the first line of a definition: `(defn open-order "The table's open order, or a new one." [] ...`.
/// @param text The definition. @return Its word and its sentence, each "" if it has none.
Heading headingOf(std::string_view text) {
	Heading read;
	const std::size_t open = text.find('(');
	if(open == std::string_view::npos) return read;
	const auto blank = [&](std::size_t from) { return std::min(text.find_first_of(" \t\r\n", from), text.size()); };
	const auto word = [&](std::size_t from) { return std::min(text.find_first_not_of(" \t\r\n", from), text.size()); };
	const std::size_t end = blank(open);
	read.kind = text.substr(open + 1, end - open - 1);
	std::size_t at = word(blank(word(end)));
	if(at >= text.size() || text[at] != '"') return read;
	for(++at; at < text.size() && text[at] != '"'; ++at) {
		if(text[at] == '\\' && at + 1 < text.size()) ++at;
		read.about += text[at];
	}
	return read;
}

/// Words that say nothing of what is looked for.
constexpr auto passedOver = std::to_array<std::string_view>(
    {"the", "is",  "are", "was", "be",   "an",    "of",   "to",    "in",  "on",   "it", "its", "and",
	 "or",  "for", "by",  "how", "what", "where", "when", "which", "who", "does", "do", "can"});

/// A word without the ending that inflects it, so that `changed`, `changes` and `change` are one.
/// @param word It, in lower case. @return Its beginning.
std::string stemOf(std::string word) {
	for(const std::string_view ending : {"ing", "ed", "es", "s"})
		if(word.size() > ending.size() + 2 && word.ends_with(ending)) {
			word.resize(word.size() - ending.size());
			break;
		}
	if(word.size() > 3 && word.ends_with('e')) word.pop_back();
	return word;
}

/// The words of a text: `setPrice`, `set-price` and "set a price" have the same two. @param text It.
/// @return Their stems.
std::set<std::string> wordsIn(std::string_view text) {
	std::set<std::string> words;
	std::string word;
	const auto end = [&] {
		if(word.size() > 1 && !std::ranges::contains(passedOver, std::string_view(word))) words.insert(stemOf(word));
		word.clear();
	};
	bool small = false; // whether the letter before is a small one
	for(const char c : text) {
		const auto byte = static_cast<unsigned char>(c);
		const bool big = byte < 128 && std::isupper(byte) != 0;
		if((byte < 128 && std::isalnum(byte) == 0) || (big && small)) end();
		small = byte >= 128 || std::islower(byte) != 0 || std::isdigit(byte) != 0;
		if(byte >= 128 || std::isalnum(byte) != 0) word += static_cast<char>(byte < 128 ? std::tolower(byte) : byte);
	}
	end();
	return words;
}

/// What a kind of definition is called in a contract.
constexpr auto offeredKinds = std::to_array<std::pair<std::string_view, std::string_view>>(
    {{"commands", "defcommand"}, {"models", "defmodel"}, {"queries", "defquery"}, {"topics", "deftopic"}});

} // namespace

json Named::toJson() const { return {{"address", address}, {"kind", kind}, {"name", name}, {"about", about}}; }

bool keeps(const server::Program& program, const server::Viewer& viewer) {
	return !viewer.part && viewer.hasOneOf(program.keepers());
}

Definitions::Definitions(const server::Program& program, const server::Viewer& viewer)
    : keeps_(keeps(program, viewer)) {
	if(keeps_) {
		eachText(program.document().value("program", json::object()), std::string(root),
		         [&](const std::string& address, const std::string& name, const std::string& text) {
			         Heading heading = headingOf(text);
			         all_.push_back({address, std::move(heading.kind), name, std::move(heading.about)});
			         texts_.push_back(text);
		         });
		return;
	}
	std::map<std::string, std::pair<Named, json>> offered;
	for(const std::string& role : viewer.roles) {
		if(!program.roles().contains(role)) continue;
		const contract::Contract contract = contract::contractOf(program, role, !viewer.agent.empty());
		const json written = contract::toJson(contract);
		for(const auto& [key, kind] : offeredKinds) {
			const json& all = written.at(std::string(key));
			for(const auto& [name, says] : all.items())
				if(const server::Definition* one = program.find(kind, name))
					offered[one->address] = {{one->address, one->kind, one->name, one->about}, says};
		}
		for(const auto& [name, about] : contract.rules)
			for(const char* kind : {"defrule", "defmiddleware"})
				if(const server::Definition* one = program.find(kind, name))
					offered[one->address] = {{one->address, one->kind, one->name, about}, about};
	}
	for(auto& [address, one] : offered) {
		all_.push_back(std::move(one.first));
		offers_.push_back(std::move(one.second));
	}
}

std::vector<Named> Definitions::find(std::string_view words, std::size_t most) const {
	const std::set<std::string> wanted = wordsIn(words.substr(0, mostWords));
	std::vector<std::pair<int, std::size_t>> fits;
	for(std::size_t i = 0; i < all_.size(); ++i) {
		const std::set<std::string> name = wordsIn(all_[i].name);
		const std::set<std::string> about = wordsIn(all_[i].about);
		const std::set<std::string> text = wordsIn(keeps_ ? texts_[i] : offers_[i].dump());
		int score = 0;
		for(const std::string& word : wanted)
			score += (name.contains(word) ? 4 : 0) + (about.contains(word) ? 3 : 0) + (text.contains(word) ? 1 : 0);
		if(score > 0) fits.emplace_back(-score, i);
	}
	std::ranges::sort(fits);
	std::vector<Named> found;
	for(const auto& [score, i] : fits) {
		if(found.size() == std::min(most, mostFound)) break;
		found.push_back(all_[i]);
	}
	return found;
}

std::optional<json> Definitions::one(std::string_view address) const {
	const auto found = std::ranges::find(all_, address, &Named::address);
	if(found == all_.end()) return std::nullopt;
	const auto place = static_cast<std::size_t>(found - all_.begin());
	json one = found->toJson();
	if(!keeps_) {
		one["offers"] = offers_[place];
		return one;
	}
	one["text"] = texts_[place].substr(0, mostText);
	if(texts_[place].size() > mostText) one["cut"] = true;
	return one;
}

json changedBetween(const json& before, const json& after) {
	std::map<std::string, std::pair<std::string, std::string>> old;
	eachText(before, std::string(root),
	         [&](const std::string& address, const std::string& name, const std::string& text) {
		         old[address] = {name, text};
	         });
	std::map<std::string, json> changes;
	const auto note = [&](const std::string& address, const std::string& name, const std::string& text,
	                      const char* how) {
		Heading heading = headingOf(text);
		json change = Named{address, std::move(heading.kind), name, std::move(heading.about)}.toJson();
		change["change"] = how;
		changes[address] = std::move(change);
	};
	eachText(after, std::string(root),
	         [&](const std::string& address, const std::string& name, const std::string& text) {
		         const auto was = old.find(address);
		         if(was == old.end()) note(address, name, text, "added");
		         else if(was->second.second != text) note(address, name, text, "changed");
		         if(was != old.end()) old.erase(was);
	         });
	for(const auto& [address, was] : old) note(address, was.first, was.second, "removed");
	json list = json::array();
	for(auto& [address, change] : changes) list.push_back(std::move(change));
	return list;
}

} // namespace affresco::ask
