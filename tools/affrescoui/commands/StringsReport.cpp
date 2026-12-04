/// @file
/// @brief `affrescoui strings report` and `strings check`: what a screen still writes in place, and what its language
/// files hold, miss, and keep that nothing reads.

#include "Strings.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <set>

namespace affresco::cli::strings {

namespace {

/// @brief Which keys a value's expressions name, through every string in it.
struct KeysRead {
	std::set<std::string, std::less<>> exact;    ///< `t('a.b')`.
	std::set<std::string, std::less<>> prefixes; ///< `t('a.' + x)`.
	bool computed = false;                       ///< `t(x)`: any key may be read.

	/// @brief Reads a value.
	/// @param value The value.
	void read(const json& value) {
		if(value.is_string()) readText(value.get_ref<const std::string&>());
		else if(value.is_structured())
			for(const json& member : value) read(member);
	}

	/// @brief Reads a text.
	/// @param text The text.
	void readText(std::string_view text) {
		for(std::size_t at = text.find("t("); at != std::string_view::npos; at = text.find("t(", at + 2))
			if(!endsAWord(text, at)) readCall(text, at + 2);
	}

	/// @brief Tells whether a `t(` is the end of a longer name (`at(`, `x.t(`), so no call of `t`.
	/// @param text The text.
	/// @param at Where the `t` is.
	/// @return true if it is.
	static bool endsAWord(std::string_view text, std::size_t at) {
		return at > 0 && (std::isalnum(static_cast<unsigned char>(text[at - 1])) != 0 || text[at - 1] == '_' ||
		                  text[at - 1] == '.');
	}

	/// @brief Reads a call of `t`: a key in quotes, then `,` or `)` for the key itself, or more for a prefix; anything
	/// else computes the key.
	/// @param text The text.
	/// @param from Just after the call's `(`.
	void readCall(std::string_view text, std::size_t from) {
		const std::size_t i = text.find_first_not_of(' ', from);
		if(i == std::string_view::npos || (text[i] != '\'' && text[i] != '"')) {
			computed = true;
			return;
		}
		const std::size_t end = text.find(text[i], i + 1);
		if(end == std::string_view::npos) return;
		const std::string key(text.substr(i + 1, end - i - 1));
		const std::size_t next = text.find_first_not_of(' ', end + 1);
		if(next != std::string_view::npos && (text[next] == ',' || text[next] == ')')) exact.insert(key);
		else prefixes.insert(key);
	}

	/// @brief Whether a key is read.
	/// @param key The key.
	/// @return Whether it is.
	[[nodiscard]] bool has(const std::string& key) const {
		return exact.contains(key) ||
		       std::ranges::any_of(prefixes, [&](const std::string& prefix) { return key.starts_with(prefix); });
	}
};

/// @brief The text written in place in a screen, each with the file it is in.
using Literals = std::vector<std::pair<const OwnFile*, format::LiteralText>>;

/// @brief What's written in place in a screen: in each of its files, then in what its program builds.
/// @param app The screen.
/// @return The text found, with the file it is in.
Literals literalsWithProgram(const App& app) {
	auto literals = literalsOf(app);
	const json keep = stringsOf(app).value("keep", json::array());
	if(!app.program.document.is_null()) // what the program builds is read too, though no file holds it
		for(format::LiteralText& literal : format::literalTexts(app.program.document, app.vocabulary, keep))
			literals.emplace_back(&app.program, std::move(literal));
	return literals;
}

/// @brief Prints the report as one JSON object.
/// @param app The screen.
/// @param literals What's written in place.
/// @param coverage What the language files hold and miss.
/// @param clean Whether there is nothing to fix.
void printJson(const App& app, const Literals& literals, const Coverage& coverage, bool clean) {
	json found = json::array();
	for(const auto& [file, literal] : literals)
		found.push_back({{"file", shownName(app, *file)},
		                 {"at", literal.pointer},
		                 {"text", literal.text},
		                 {"key", literal.key},
		                 {"built", literal.built}});
	json languages = json::object();
	for(const auto& [language, keys] : coverage.languages) languages[language] = keys.size();
	std::cout << json{{"file", app.entry.string()},   {"ok", clean},
	                  {"literals", std::move(found)}, {"languages", std::move(languages)},
	                  {"missing", coverage.missing},  {"unused", coverage.computed ? json() : json(coverage.unused)}}
	                 .dump(1, '\t')
	          << '\n';
}

/// @brief Prints the report as lines of text.
/// @param app The screen.
/// @param literals What's written in place.
/// @param coverage What the language files hold and miss.
void printText(const App& app, const Literals& literals, const Coverage& coverage) {
	for(const auto& [file, literal] : literals)
		std::cout << std::format("{}: {}: {}{}\n", shownName(app, *file), literal.pointer, json(literal.text).dump(),
		                         literal.built ? " (text around an expression: rewrite it as a message)" : "");
	for(const auto& [language, keys] : coverage.languages)
		std::cout << std::format("{}: {} keys\n", language, keys.size());
	for(const auto& [language, keys] : coverage.missing)
		for(const std::string& key : keys) std::cout << std::format("{}: no '{}'\n", language, key);
	if(coverage.computed) std::cout << "some keys are computed, so unused keys can't be told\n";
	else
		for(const std::string& key : coverage.unused) std::cout << std::format("nothing reads '{}'\n", key);
	std::cout << std::format("{} texts written in place\n", literals.size());
}

} // namespace

Coverage coverageOf(const App& app) {
	Coverage coverage;
	for(const OwnFile& file : app.files) {
		const json section = file.document.value("strings", json::object());
		if(!section.is_object()) continue;
		for(const auto& [language, table] : section.items())
			if(isLanguage(language, table))
				for(const auto& [key, message] : table.items()) coverage.languages[language].insert(key);
	}
	std::set<std::string> every;
	for(const auto& [language, keys] : coverage.languages) every.insert(keys.begin(), keys.end());
	for(const auto& [language, keys] : coverage.languages)
		for(const std::string& key : every)
			if(!keys.contains(key)) coverage.missing[language].push_back(key);
	KeysRead read;
	for(const auto& [section, value] : app.merged.items())
		if(section != "strings") read.read(value);
	coverage.computed = read.computed;
	for(const std::string& key : every)
		if(!read.has(key)) coverage.unused.push_back(key);
	return coverage;
}

Exit report(const App& app, bool asJson, bool check) {
	const auto literals = literalsWithProgram(app);
	const Coverage coverage = coverageOf(app);
	const bool clean = literals.empty() && coverage.missing.empty() && (coverage.computed || coverage.unused.empty());
	if(asJson) printJson(app, literals, coverage, clean);
	else printText(app, literals, coverage);
	return check && !clean ? Exit::Problems : Exit::Success;
}

} // namespace affresco::cli::strings
