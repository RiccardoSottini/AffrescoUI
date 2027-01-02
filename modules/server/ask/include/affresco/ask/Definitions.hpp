#pragma once

/// @file
/// A program read cheaply, for whoever would change it or is asked about it (RFC 0009 section 8): words in and the
/// definitions that match out, one definition by its address, what changed between two versions. An agent never needs
/// the whole program to change one part of it.
///
/// Whoever reads does so as themselves. Those who may change the program or review its changes read its text. Anyone
/// else is told of what their contract offers, by name, sentence and address, and of nothing else.

#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::ask {

/// A definition, as a list names it.
struct Named {
	std::string address; ///< `/server/program/menu/controller.lisp/setPrice`.
	std::string kind;    ///< Its word: `defcommand`, `defn`.
	std::string name;    ///< Its name.
	std::string about;   ///< Its sentence, or "".

	/// It as data. @return `{"address", "kind", "name", "about"}`.
	[[nodiscard]] json toJson() const;
};

/// Whether a viewer reads the program's text. @param program The program. @param viewer Who. @return Whether they do.
[[nodiscard]] bool keeps(const server::Program& program, const server::Viewer& viewer);

/// The definitions of a program, as one viewer sees them.
class Definitions {
public:
	static constexpr std::size_t mostWords = 500;                   ///< The longest words looked for, in bytes.
	static constexpr std::size_t mostFound = 50;                    ///< The most definitions a find gives.
	static constexpr std::size_t mostText = std::size_t{64} << 10U; ///< The longest text given of one.

	/// Reads them. @param program The program. @param viewer Who reads.
	Definitions(const server::Program& program, const server::Viewer& viewer);

	/// All of them. @return They, in the order of their addresses.
	[[nodiscard]] const std::vector<Named>& all() const noexcept { return all_; }
	/// Those that words fit best: "where is a price changed?". A word counts in a name, then in a sentence, then in the
	/// text of a definition, or in what the contract says of it.
	/// @param words The words: anything. @param most The most to give. @return They, the best first.
	[[nodiscard]] std::vector<Named> find(std::string_view words, std::size_t most = 8) const;
	/// One, by its address. @param address It.
	/// @return `{"address", "kind", "name", "about"}`, with `text` for whoever reads the program, or `offers` (what the
	/// contract says of it) for anyone else; std::nullopt if there is none for them.
	[[nodiscard]] std::optional<json> one(std::string_view address) const;

private:
	bool keeps_;                     ///< Whether the viewer reads its text.
	std::vector<Named> all_;         ///< See all().
	std::vector<std::string> texts_; ///< The text of each, where it may be read.
	std::vector<json> offers_;       ///< What a contract says of each, where it may not.
};

/// What changed between two versions of a program: the definitions, never their text.
/// @param before The `program` of the older document. @param after The newer one's.
/// @return `[{"address", "change": "added" | "removed" | "changed", "kind", "name", "about"}]`, by address.
[[nodiscard]] json changedBetween(const json& before, const json& after);

} // namespace affresco::ask
