/// @file
/// What a definition's code reaches by its names (Reach.hpp).

#include "Reach.hpp"

#include <affresco/core/Sha256.hpp>
#include <affresco/notation/Lexer.hpp>

#include <exception>
#include <vector>

namespace affresco::change {

namespace {

/// Whether a character ends a word. @param c It. @return true if so.
bool endsWord(char c) {
	return static_cast<unsigned char>(c) <= ' ' || std::string_view("()[]{}\"';`~@^,").contains(c);
}

/// The words of a piece of code, comments and texts among them: a word too many finds more, never less.
/// @param text The code. @param each Called with each.
void eachWord(std::string_view text, const std::function<void(std::string_view)>& each) {
	std::size_t from = 0;
	for(std::size_t at = 0; at <= text.size(); ++at) {
		if(at < text.size() && !endsWord(text[at])) continue;
		if(at > from) each(text.substr(from, at - from));
		from = at + 1;
	}
}

/// Whether code takes `data` whole, so that it may ask for any query: not where a sentence or a comment says the word.
/// @param code The code. @return true if so, and if the code can't be read.
bool takesData(const std::string& code) {
	try {
		notation::Lexer lexer(code, true);
		for(notation::Token token = lexer.next(); token.kind != notation::TokenKind::End; token = lexer.next()) {
			if(token.kind == notation::TokenKind::Word && (token.text == "data" || token.text.ends_with("/data")))
				return true;
			if(token.kind == notation::TokenKind::String && token.text.contains("{{") && token.text.contains("data"))
				return true; // an expression in a text
		}
		return false;
	} catch(const std::exception&) {
		return true;
	}
}

} // namespace

void eachDefinition(const json& program,
                    const std::function<void(const std::string&, const std::string&, const std::string&)>& each) {
	const auto file = [&](const std::string& name, const json& definitions) {
		if(!definitions.is_object()) return;
		for(const auto& [definition, text] : definitions.items())
			if(text.is_string()) each(name, definition, text.get_ref<const std::string&>());
	};
	if(!program.is_object()) return;
	for(const auto& [name, value] : program.items()) {
		if(name.ends_with(".lisp")) file(name, value);
		else if(value.is_object())
			for(const auto& [inner, definitions] : value.items())
				file(std::string(name).append("/").append(inner), definitions);
	}
}

Reach::Reach(const json& program, const server::Program& built) {
	std::map<std::string, std::string> spaces; // by file: its `ns` says which functions its words are
	eachDefinition(program, [&](const std::string& file, const std::string& name, const std::string& text) {
		if(name == "ns") spaces[file] = text;
	});
	eachDefinition(program, [&](const std::string& file, const std::string& name, const std::string& text) {
		if(name == "ns") return;
		texts_[name] += text + '\n' + spaces[file] + '\n';
		plain_.insert(name);
	});
	for(const char* kind :
	    {"defresource", "defsecret", "defmodel", "defquery", "defcommand", "defrole", "defrule", "defroute",
	     "defconnection", "defmiddleware", "deftopic", "defworker", "defjob", "defworkflow"})
		for(const server::Definition* definition : built.all(kind)) plain_.erase(definition->name);
	plain_.erase(built.server().name);
	for(const auto& [name, query] : built.queries()) queries_.insert(name);
}

const std::string& Reach::text(std::string_view name) const {
	static const std::string none;
	const auto found = texts_.find(name);
	return found == texts_.end() ? none : found->second;
}

std::map<std::string, std::string> Reach::of(const std::string& text) const {
	std::map<std::string, std::string> found;
	std::vector<std::string> next{text};
	const auto take = [&](std::string_view name) {
		const auto [at, first] = found.emplace(std::string(name), std::string());
		if(!first) return;
		at->second = this->text(name);
		next.push_back(at->second);
	};
	while(!next.empty()) {
		const std::string code = std::move(next.back());
		next.pop_back();
		if(takesData(code)) // whichever query it is asked for
			for(const std::string& query : queries_) take(query);
		eachWord(code, [&](std::string_view word) {
			if(const std::size_t slash = word.rfind('/'); slash != std::string_view::npos)
				word.remove_prefix(slash + 1);
			while(word.starts_with('#')) word.remove_prefix(1);
			if(plain_.contains(word)) take(word);
			if(!word.starts_with("data.")) return;
			const std::string_view query = word.substr(5, word.find('.', 5) - 5);
			if(queries_.contains(query)) take(query);
		});
	}
	return found;
}

std::string Reach::digest(const std::string& text) const {
	std::string all = text;
	for(const auto& [name, code] : of(text)) all.append(1, '\0').append(name).append(1, '\0').append(code);
	return sha256::hex(all);
}

} // namespace affresco::change
