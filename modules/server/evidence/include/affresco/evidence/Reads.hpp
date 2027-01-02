#pragma once

/// @file
/// Which definitions a definition depends on, and which a change touches: what lets evidence cost what a change
/// touches (RFC 0009 section 10.5).

#include <affresco/server/Program.hpp>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace affresco::evidence {

/// What each definition of a program names, read from the definitions' own text: never less than what it depends on.
///
/// A definition depends on every one it names, and on what those do; a model brings the rules about it; whatever is
/// called brings the middleware and the server's own definition. Code that works a name out as it runs, where a name
/// is expected, depends on everything.
class Reads {
public:
	/// Reads a program. @param program It.
	explicit Reads(const server::Program& program);

	/// Every definition some depend on, those themselves among them.
	/// @param names Definitions' names: a query, a command, a worker, a rule. One there isn't depends on nothing.
	/// @return Their addresses: `menu/service.lisp/take-portions`.
	[[nodiscard]] std::set<std::string> of(const std::vector<std::string>& names) const;
	/// What a call depends on: of(), the middleware that stands before it and the server's own definition.
	/// @param name What is called, or "" for anything: every middleware. @return Their addresses.
	[[nodiscard]] std::set<std::string> ofCall(const std::string& name) const;
	/// Whether what some definitions reach names a private field of a model it reaches, so that a call's arguments may
	/// hold one. @param name What is called. @return true if so.
	[[nodiscard]] bool namesPrivate(const std::string& name) const;
	/// Whether what a definition reaches uses a word, the models aside. @param name Its name. @param word `viewer`.
	/// @return true if so.
	[[nodiscard]] bool uses(const std::string& name, const std::string& word) const;
	/// The names a definition's own text holds: `it.total` is `it.total`, `it` and `total`. @param name Its name.
	/// @return They.
	[[nodiscard]] std::set<std::string> words(const std::string& name) const;
	/// Whether there is a definition of a name. @param name The name. @return true if so.
	[[nodiscard]] bool has(const std::string& name) const { return addresses_.contains(name); }
	/// Every definition. @return Their addresses.
	[[nodiscard]] std::set<std::string> all() const;

private:
	/// A definition as it is written.
	struct Written {
		std::string name;            ///< Its name.
		std::string kind;            ///< Its word: `defn`.
		std::set<std::string> words; ///< Every name in it: of definitions, fields, variables.
		std::set<std::string> names; ///< The definitions it names, whose answers or shapes its own depends on.
		bool computes = false;       ///< It works out a name where one is expected.
	};
	/// The definition a word names. @param word The word. @param before The word before it. @return Its name, or "".
	[[nodiscard]] std::string named(const std::string& word, const std::string& before) const;
	/// Adds what a word of a definition names. @param word The word. @param before The one before it, or a bracket.
	/// @param next The one after it, or nullptr if a form follows. @param written Gets it.
	void nameWith(const std::string& word, const std::string& before, const std::string* next, Written& written) const;
	/// Reads a definition. @param name Its name. @param text Its text. @return It.
	[[nodiscard]] Written writtenOf(const std::string& name, const std::string& text) const;
	/// Follows names. @param names Where from. @param rules Whether a model brings the rules about it, and a
	/// role the model that says who has it.
	/// @return The addresses reached.
	[[nodiscard]] std::set<std::string> follow(const std::vector<std::string>& names, bool rules) const;

	const server::Program* program_;                            ///< The program.
	std::map<std::string, Written> written_;                    ///< By address.
	std::multimap<std::string, std::string> addresses_;         ///< By name.
	std::map<std::string, std::string> ones_;                   ///< Models, by their word for one record.
	std::map<std::string, std::vector<std::string>> alongside_; ///< What naming a definition brings besides it.
};

/// The definitions two programs write differently, those only one of them has among them.
/// @param before A program. @param after Another. @return Their addresses. A file's `ns` counts as all of its file.
[[nodiscard]] std::set<std::string> touched(const server::Program& before, const server::Program& after);

/// Whether two sets share something. @param one A set. @param other Another. @return true if they do.
[[nodiscard]] bool meet(const std::set<std::string>& one, const std::set<std::string>& other);

} // namespace affresco::evidence
