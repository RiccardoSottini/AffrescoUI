/// @file
/// What definitions name, read from their text (Reads.hpp).

#include "affresco/evidence/Reads.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string_view>
#include <utility>

namespace affresco::evidence {

namespace {

using server::Program;

/// The words of the language that take a definition's name first.
constexpr std::array<std::string_view, 9> naming = {"record",  "insert",  "update-record", "delete", "run",
                                                    "request", "enqueue", "publish",       "start"};
/// The kinds whose lists hold those words as names of actions: `:may [read run]`.
constexpr std::array<std::string_view, 4> listing = {"defrule", "defmiddleware", "defserver", "defresource"};
/// Keys that name what a definition is about, or what a caller may do instead, and not what it reads.
constexpr std::array<std::string_view, 4> aside = {":instead", ":may", ":only", ":note"};

/// A word of a definition's text, or a bracket.
struct Token {
	/// What it is.
	enum class Kind : std::uint8_t {
		Word,  ///< `take-portions`, `:when`, `14`.
		Text,  ///< A text, without its quotes.
		Open,  ///< `(`, `[` or `{`.
		Close, ///< Their ends.
	};
	Kind kind = Kind::Word; ///< What it is.
	std::string text;       ///< It.
};

/// Whether a character ends a word. @param c It. @return true if so.
bool ends(char c) {
	return std::isspace(static_cast<unsigned char>(c)) != 0 || std::string_view("()[]{}\",;'`~@^").contains(c);
}

/// Reads the words of a definition, its comments left out. @param text The definition. @return They, in order.
std::vector<Token> tokensOf(std::string_view text) {
	std::vector<Token> tokens;
	std::size_t at = 0;
	while(at < text.size()) {
		const char c = text[at];
		if(c == ';') {
			at = std::min(text.find('\n', at), text.size());
		} else if(c == '"') {
			std::string said;
			for(++at; at < text.size() && text[at] != '"'; ++at) {
				if(text[at] == '\\') ++at;
				if(at < text.size()) said += text[at];
			}
			++at;
			tokens.push_back({Token::Kind::Text, std::move(said)});
		} else if(ends(c)) {
			if(std::string_view("([{").contains(c)) tokens.push_back({Token::Kind::Open, std::string(1, c)});
			if(std::string_view(")]}").contains(c)) tokens.push_back({Token::Kind::Close, std::string(1, c)});
			++at;
		} else {
			const std::size_t from = at;
			while(at < text.size() && !ends(text[at])) ++at;
			tokens.push_back({Token::Kind::Word, std::string(text.substr(from, at - from))});
		}
	}
	return tokens;
}

/// The place after the form that starts at a place. @param tokens The words. @param at The place. @return It.
std::size_t afterForm(const std::vector<Token>& tokens, std::size_t at) {
	std::size_t depth = 0;
	for(; at < tokens.size(); ++at) {
		if(tokens[at].kind == Token::Kind::Open) ++depth;
		if(tokens[at].kind == Token::Kind::Close && depth > 0) --depth;
		if(depth == 0) return at + 1;
	}
	return at;
}

/// Adds every name in a word: `it.total` holds `it`, `total` and itself. @param token The word. @param words Gets them.
void addWords(const Token& token, std::set<std::string>& words) {
	if(token.kind == Token::Kind::Text && token.text.contains(' ')) return; // a sentence
	std::string_view rest = token.text;
	while(token.kind == Token::Kind::Word && !rest.empty() && (rest.front() == ':' || rest.front() == '#'))
		rest.remove_prefix(1);
	words.emplace(rest);
	while(!rest.empty()) {
		const std::size_t end = std::min(rest.find_first_of("./"), rest.size());
		words.emplace(rest.substr(0, end));
		rest.remove_prefix(std::min(end + 1, rest.size()));
	}
}

/// The definition a word may name: `data.menu` is `menu`, `service/owed` is `owed`, `"payments.charge"` `payments`.
/// @param word The word, or a text where a name is expected. @return It.
std::string nameIn(std::string_view word) {
	while(!word.empty() && (word.front() == ':' || word.front() == '#')) word.remove_prefix(1);
	const std::size_t space = word.rfind('/');
	if(space != std::string_view::npos && space > 0 && space + 1 < word.size()) word.remove_prefix(space + 1);
	if(word.starts_with("data.")) word.remove_prefix(5);
	return std::string(word.substr(0, word.find('.')));
}

/// Goes through a program's definitions. @param program It. @param each Given the place of its file, its name and its
/// text.
template <typename Each> void definitionsOf(const Program& program, const Each& each) {
	const auto file = [&](const std::string& place, const json& definitions) {
		for(const auto& [name, text] : definitions.items())
			each(place, name, text.template get_ref<const std::string&>());
	};
	for(const auto& [area, files] : program.document()["program"].items()) {
		std::string place = area;
		place += '/';
		if(area.ends_with(".lisp")) { // at the server's root
			file(place, files);
			continue;
		}
		for(const auto& [name, definitions] : files.items()) {
			std::string of = place;
			of += name;
			of += '/';
			file(of, definitions);
		}
	}
}

/// Whether a file's entry is its `ns`. @param text The entry. @return true if so.
bool isNamespace(const std::string& text) {
	const std::vector<Token> tokens = tokensOf(text);
	return tokens.size() > 1 && tokens[0].text == "(" && tokens[1].text == "ns";
}

} // namespace

std::string Reads::named(const std::string& word, const std::string& before) const {
	const auto one = ones_.find(word); // `:returns order` names the model by its word for one
	if(before == ":returns" && one != ones_.end()) return one->second;
	const std::string is = nameIn(word);
	return addresses_.contains(is) ? is : std::string();
}

void Reads::nameWith(const std::string& word, const std::string& before, const std::string* next,
                     Written& written) const {
	const auto brings = [&](const std::string& is) {
		if(!is.empty()) written.names.insert(is);
		return !is.empty();
	};
	(void)brings(named(word, before));
	if(std::ranges::contains(listing, std::string_view(written.kind))) return;
	if(word == "data") written.computes = true; // the queries, as a value
	if(!std::ranges::contains(naming, std::string_view(word))) return;
	if(before != "(" || !next || !brings(named(*next, ""))) written.computes = true;
}

Reads::Written Reads::writtenOf(const std::string& name, const std::string& text) const {
	Written written{.name = name, .kind = "", .words = {}, .names = {}, .computes = false};
	const std::vector<Token> tokens = tokensOf(text);
	if(tokens.size() > 1) written.kind = tokens[1].text;
	const bool rule = written.kind == "defrule"; // what it is about comes to it, not the other way round
	for(std::size_t i = 2; i < tokens.size(); ++i) {
		const Token& token = tokens[i];
		if(token.kind == Token::Kind::Open || token.kind == Token::Kind::Close) continue;
		if(std::ranges::contains(aside, std::string_view(token.text)) || (rule && token.text == ":on")) {
			i = afterForm(tokens, i + 1) - 1;
			continue;
		}
		addWords(token, written.words);
		if(token.kind == Token::Kind::Text || token.text.starts_with(':')) continue;
		const bool follows = i + 1 < tokens.size() && tokens[i + 1].kind != Token::Kind::Open;
		nameWith(token.text, tokens[i - 1].text, follows ? &tokens[i + 1].text : nullptr, written);
	}
	return written;
}

Reads::Reads(const Program& program) : program_(&program) {
	std::vector<std::pair<std::string, std::pair<std::string, std::string>>> all;
	definitionsOf(program, [&](const std::string& place, const std::string& name, const std::string& text) {
		if(isNamespace(text)) return;
		addresses_.emplace(name, place + name);
		all.push_back({place + name, {name, text}});
	});
	for(const auto& [name, model] : program.models()) ones_.emplace(model.one, name);
	for(const auto& [address, definition] : all)
		written_.emplace(address, writtenOf(definition.first, definition.second));
	for(const server::Rule& rule : program.rules()) {
		if(!rule.models.empty()) {
			for(const std::string& model : rule.models) alongside_[model].push_back(rule.name);
			continue;
		}
		for(const auto& [model, definition] : program.models()) alongside_[model].push_back(rule.name);
	}
}

std::set<std::string> Reads::follow(const std::vector<std::string>& names, bool rules) const {
	std::set<std::string> found;
	std::set<std::string> seen(names.begin(), names.end());
	std::vector<std::string> left = names;
	const auto next = [&](const std::string& name) {
		if(addresses_.contains(name) && seen.insert(name).second) left.push_back(name);
	};
	while(!left.empty()) {
		const std::string name = std::move(left.back());
		left.pop_back();
		const auto [from, to] = addresses_.equal_range(name);
		for(auto address = from; address != to; ++address) {
			const Written& written = written_.at(address->second);
			if(!rules && written.kind == "defrole") continue; // who has a role is settled before a call
			if(written.computes) return all();
			found.insert(address->second);
			for(const std::string& word : written.names) next(word);
			const auto beside = alongside_.find(written.name);
			if(rules && beside != alongside_.end())
				for(const std::string& rule : beside->second) next(rule);
		}
	}
	return found;
}

std::set<std::string> Reads::of(const std::vector<std::string>& names) const { return follow(names, true); }

std::set<std::string> Reads::ofCall(const std::string& name) const {
	std::vector<std::string> names = {name};
	for(const server::Middleware& middleware : program_->middleware())
		if(name.empty() || middleware.only.empty() || middleware.only.contains(name)) names.push_back(middleware.name);
	std::set<std::string> found = of(names);
	const auto [from, to] = addresses_.equal_range(program_->server().name);
	for(auto address = from; address != to; ++address) found.insert(address->second);
	return found;
}

bool Reads::namesPrivate(const std::string& name) const {
	std::set<std::string> hidden;
	std::set<std::string> words;
	for(const std::string& address : follow({name}, false)) {
		const Written& written = written_.at(address);
		const auto model = program_->models().find(written.name);
		if(written.kind != "defmodel" || model == program_->models().end())
			words.insert(written.words.begin(), written.words.end());
		else hidden.insert(model->second.privateFields.begin(), model->second.privateFields.end());
	}
	return meet(hidden, words);
}

bool Reads::uses(const std::string& name, const std::string& word) const {
	return std::ranges::any_of(follow({name}, false), [&](const std::string& address) {
		const Written& written = written_.at(address);
		return written.kind != "defmodel" && written.words.contains(word);
	});
}

std::set<std::string> Reads::words(const std::string& name) const {
	std::set<std::string> words;
	const auto [from, to] = addresses_.equal_range(name);
	for(auto address = from; address != to; ++address)
		words.insert(written_.at(address->second).words.begin(), written_.at(address->second).words.end());
	return words;
}

std::set<std::string> Reads::all() const {
	std::set<std::string> found;
	for(const auto& [address, written] : written_) found.insert(address);
	return found;
}

std::set<std::string> touched(const server::Program& before, const server::Program& after) {
	std::map<std::string, std::string> then;
	std::map<std::string, std::string> spaces; // each file's ns
	definitionsOf(before, [&](const std::string& place, const std::string& name, const std::string& text) {
		(isNamespace(text) ? spaces[place] : then[place + name]) = text;
	});
	std::set<std::string> found;
	std::set<std::string> files;
	std::map<std::string, std::string> now;
	definitionsOf(after, [&](const std::string& place, const std::string& name, const std::string& text) {
		if(isNamespace(text)) {
			if(spaces[place] != text) files.insert(place);
			spaces.erase(place);
			return;
		}
		now[place + name] = text;
		const auto was = then.find(place + name);
		if(was == then.end() || was->second != text) found.insert(place + name);
	});
	for(const auto& [place, text] : spaces) files.insert(place);
	for(const auto* some : {&then, &now})
		for(const auto& [address, text] : *some) {
			if(!now.contains(address)) found.insert(address);
			if(files.contains(address.substr(0, address.rfind(".lisp/") + 6))) found.insert(address);
		}
	return found;
}

bool meet(const std::set<std::string>& one, const std::set<std::string>& other) {
	const std::set<std::string>& few = one.size() < other.size() ? one : other;
	const std::set<std::string>& many = one.size() < other.size() ? other : one;
	return std::ranges::any_of(few, [&](const std::string& item) { return many.contains(item); });
}

} // namespace affresco::evidence
