#pragma once

/// @file
/// What a definition's code reaches by its names: a rule that calls a function is changed by whoever changes that
/// function, whatever file it is in.

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace affresco::change {

/// Follows names through a server's source: from a definition to the functions, constants and macros it names, and to
/// the queries it reads as `data.menu`, and on from those. Any word that is the name of one counts, so it can find more
/// than runs, and never less. `data` itself counts only in code: a sentence that says the word asks for nothing.
class Reach {
public:
	/// Reads a server's source. @param program The document's `program`: `{area: {file: {name: text}}}`.
	/// @param built What it builds.
	Reach(const json& program, const server::Program& built);

	/// What a text reaches. @param text Code. @return The definitions, by name: their texts.
	[[nodiscard]] std::map<std::string, std::string> of(const std::string& text) const;
	/// A hash of a text and of everything it reaches: the same twice only if it does the same.
	/// @param text Code. @return It.
	[[nodiscard]] std::string digest(const std::string& text) const;
	/// A definition's text, with the `ns` of its file, which says what its words are; for functions of one name in
	/// several files, all of them. @param name Its name. @return It, or "" if there is none.
	[[nodiscard]] const std::string& text(std::string_view name) const;

private:
	std::map<std::string, std::string, std::less<>> texts_; ///< See text().
	std::set<std::string, std::less<>> plain_;              ///< Functions, constants and macros: reached by a word.
	std::set<std::string, std::less<>> queries_;            ///< Reached as `data.<name>`.
};

/// The definitions of a server's source, in its order. @param program As Reach's.
/// @param each Called with the file (`menu/rules.lisp`), the name and the text.
void eachDefinition(const json& program,
                    const std::function<void(const std::string&, const std::string&, const std::string&)>& each);

} // namespace affresco::change
