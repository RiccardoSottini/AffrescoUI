/// @file
/// The operations a document asks for, read from its steps and from its program's text (Requests.hpp).

#include "Requests.hpp"

#include "affresco/lisp/Document.hpp"
#include "affresco/lisp/Program.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace affresco::format {

namespace {

/// What stands for a value the app works out as it runs: a template, which no check reads.
constexpr const char* workedOut = "{{}}";

/// Reads the arguments written in a program's text, form by form: enough to name them, never their values.
class Text {
public:
	/// Reads from a place. @param text The definition's text. @param at Where to start.
	Text(std::string_view text, std::size_t at) : text_(text), at_(at) {}

	/// The names in the `:with {...}` of a call. @return The arguments, each worked out later; std::nullopt if they are
	/// made by code; an empty object if there are none.
	std::optional<json> arguments() {
		while(true) {
			const std::string_view word = next();
			if(word.empty() || word == ")") return json::object();
			if(word != ":with") continue;
			skipSpace();
			if(at_ >= text_.size() || text_[at_] != '{') return std::nullopt;
			++at_;
			return names();
		}
	}

private:
	/// The keys of a map whose `{` was read. @return They; std::nullopt if one isn't a keyword.
	std::optional<json> names() {
		json found = json::object();
		while(true) {
			const std::string_view key = next();
			if(key.empty() || key == "}") return found;
			if(!key.starts_with(':')) return std::nullopt;
			found[std::string(key.substr(1))] = workedOut;
			static_cast<void>(next()); // its value
		}
	}
	/// Reads one form: a word, a text, or everything between two brackets. @return It, or a closing bracket; "" at the
	/// end.
	std::string_view next() {
		skipSpace();
		const std::size_t start = at_;
		while(at_ < text_.size() && std::string_view("'`~@#^").contains(text_[at_]))
			++at_; // what is written before a form
		if(at_ >= text_.size()) return {};
		const char first = text_[at_];
		if(first == '"') skipText();
		else if(opens(first)) skipBrackets();
		else if(closes(first)) ++at_;
		else skipWord();
		return text_.substr(start, at_ - start);
	}
	/// Whether a character opens a list, a vector or a map. @param c It. @return true if it does.
	static bool opens(char c) { return c == '(' || c == '[' || c == '{'; }
	/// Whether a character closes one. @param c It. @return true if it does.
	static bool closes(char c) { return c == ')' || c == ']' || c == '}'; }
	/// Passes spaces, commas and comments.
	void skipSpace() {
		while(at_ < text_.size()) {
			const char c = text_[at_];
			if(c == ';') at_ = std::min(text_.find('\n', at_), text_.size());
			else if(c == ',' || std::isspace(static_cast<unsigned char>(c)) != 0) ++at_;
			else return;
		}
	}
	/// Passes a text in quotes.
	void skipText() {
		for(++at_; at_ < text_.size() && text_[at_] != '"'; ++at_)
			if(text_[at_] == '\\') ++at_;
		at_ = std::min(at_ + 1, text_.size());
	}
	/// Passes a word.
	void skipWord() {
		const std::size_t start = at_;
		while(at_ < text_.size() && !opens(text_[at_]) && !closes(text_[at_]) && text_[at_] != '"' &&
		      text_[at_] != ';' && text_[at_] != ',' && std::isspace(static_cast<unsigned char>(text_[at_])) == 0)
			++at_;
		if(at_ == start) ++at_;
	}
	/// Passes everything between a bracket and the one that closes it.
	void skipBrackets() {
		std::size_t open = 0;
		do {
			skipSpace();
			if(at_ >= text_.size()) return;
			const char c = text_[at_];
			if(c == '"') {
				skipText();
				continue;
			}
			if(opens(c)) ++open;
			if(closes(c)) --open;
			++at_;
		} while(open > 0);
	}

	std::string_view text_; ///< The text.
	std::size_t at_;        ///< Where it reads.
};

/// Collects the `request` steps of a value.
/// @param value It. @param at Its place. @param found Receives them.
void collectSteps(const json& value, const std::string& at, std::vector<RequestUse>& found) {
	if(value.is_object()) {
		const auto name = value.find("request");
		if(name != value.end() && name->is_string() && !name->get_ref<const std::string&>().contains("{{"))
			found.push_back({name->get<std::string>(), value.value("with", json::object()), at,
			                 value.contains("onDone") || value.contains("into")});
		for(const auto& [key, item] : value.items())
			if(item.is_structured()) collectSteps(item, std::string(at).append(".").append(key), found);
	} else if(value.is_array()) {
		for(std::size_t i = 0; i < value.size(); ++i)
			if(value[i].is_structured()) collectSteps(value[i], at + "[" + std::to_string(i) + "]", found);
	}
}

/// Collects the calls of `request` in a definition. @param text The definition. @param name The operation it names.
/// @param at The definition's place. @param found Receives them.
void collectCalls(const std::string& text, const std::string& name, const std::string& at,
                  std::vector<RequestUse>& found) {
	const std::string quoted = "\"" + name + "\"";
	const bool read = text.contains(":onDone") || text.contains(":into");
	bool any = false;
	for(std::size_t place = text.find(quoted); place != std::string::npos; place = text.find(quoted, place + 1)) {
		const std::size_t before = text.find_last_not_of(" \t\r\n,", place - 1);
		constexpr std::string_view word = "(request";
		if(before == std::string::npos || before + 1 < word.size() ||
		   std::string_view(text).substr(before + 1 - word.size(), word.size()) != word)
			continue;
		found.push_back({name, Text(text, place + quoted.size()).arguments(), at, read});
		any = true;
	}
	if(!any) found.push_back({name, std::nullopt, at, true}); // written another way: a macro's
}

/// Collects a program's calls of `request`. @param document The document. @param found Receives them.
void collectProgram(const json& document, std::vector<RequestUse>& found) {
	if(!lisp::hasProgram(document)) return;
	try {
		const auto built = lisp::builtProgram(document["program"]);
		for(const auto& [file, entries] : document["program"].items())
			for(const auto& [name, text] : entries.items()) {
				const auto calls = built->namedCalls.find(name);
				if(calls == built->namedCalls.end()) continue;
				const auto names = calls->second.texts.find("request");
				if(names == calls->second.texts.end()) continue;
				for(const std::string& operation : names->second)
					collectCalls(text.get_ref<const std::string&>(), operation, name, found);
			}
		// NOLINTNEXTLINE(bugprone-empty-catch): the build reports it
	} catch(const DocumentError&) {
	}
}

} // namespace

std::vector<RequestUse> requestsIn(const json& document) {
	static constexpr std::array<std::string_view, 6> values = {"state",   "services", "connections",
	                                                           "strings", "assets",   "program"};
	std::vector<RequestUse> found;
	if(!document.is_object()) return found;
	for(const auto& [key, value] : document.items())
		if(std::ranges::find(values, key) == values.end() && value.is_structured()) collectSteps(value, key, found);
	collectProgram(document, found);
	return found;
}

} // namespace affresco::format
