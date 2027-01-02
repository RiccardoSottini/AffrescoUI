#pragma once

/// @file
/// The parts of comparing access that aren't rules (Access.hpp): signing in, roles, checks, routes and topics
/// (AccessLines.cpp), what a change writes in the records (AccessRecords.cpp), and what the server does by itself and
/// how it is served (AccessServer.cpp).

#include "Reach.hpp"

#include <affresco/server/Program.hpp>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace affresco::change {

/// Two versions of a program, with what their code reaches.
struct Versions {
	const server::Program& before; ///< The one that runs.
	const server::Program& after;  ///< The one proposed.
	const Reach& reachBefore;      ///< Of its code.
	const Reach& reachAfter;       ///< Of its code.

	/// Whether a definition is written the same in both, with everything its code reaches. @param name Its name.
	/// @return true if so.
	[[nodiscard]] bool same(const std::string& name) const {
		return reachBefore.digest(reachBefore.text(name)) == reachAfter.digest(reachAfter.text(name));
	}
};

/// Told of something let through that wasn't. @p proven is false when it can't be said that it lets more through.
using More = std::function<void(const std::string& line, bool proven)>;
/// Told of something that isn't let through any more.
using Less = std::function<void(const std::string& line)>;

/// The fields of the stored records that a change writes, by model.
using Written = std::map<std::string, std::set<std::string>, std::less<>>;

/// What a change writes in the records: by its migrations, or by taking them back, and where a field's type changes.
/// @param versions The two. @return The fields.
[[nodiscard]] Written writtenBy(const Versions& versions);

/// Compares what the records decide: what a change writes in them, which of them say who is what, and which of their
/// fields are private. @param versions The two. @param written writtenBy(). @param more See compareDoors().
/// @param less See there.
void compareRecords(const Versions& versions, const Written& written, const More& more, const Less& less);

/// The commands whose code is new or does something else. What they may write is for the rules to say; what they write
/// there, and whom they tell, isn't judged. @param versions The two. @return Their names.
[[nodiscard]] std::vector<std::string> newCode(const Versions& versions);

/// Compares what the server does by itself, as the role that the work names, the systems it calls, and what the
/// `defserver` says. @param versions The two. @param more See compareDoors(). @param less See there.
void compareServer(const Versions& versions, const More& more, const Less& less);

/// What a route or a piece of work does, besides what its role's rules decide: its own code and that of the functions
/// it calls, and which queries it asks. What a query of a model finds is for the rules to say, and a definition's own
/// sentence does nothing. @param program The program. @param reach Of its code. @param definition The definition.
/// @return It, written.
[[nodiscard]] std::string doneBy(const server::Program& program, const Reach& reach,
                                 const server::Definition& definition);

/// A list of names in a definition's keys. @param options The keys. @param key The key. @return They.
[[nodiscard]] std::set<std::string> namesIn(const json& options, const char* key);

/// Compares what decides besides the rules. @param versions The two. @param more Told what is more. @param less What is
/// less.
void compareDoors(const Versions& versions, const More& more, const Less& less);

/// Names as a sentence has them: `name, course and price`. @param names They. @return It.
[[nodiscard]] std::string listed(const std::vector<std::string>& names);
/// A word with its article: `a guest`, `an owner`. @param word It. @return Both.
[[nodiscard]] std::string withArticle(const std::string& word);
/// withArticle(), starting a sentence. @param word It. @return `A guest`.
[[nodiscard]] std::string someone(const std::string& word);

} // namespace affresco::change
