#pragma once

/// @file
/// A space's program: what its files may say, and the server program they make.

#include <affresco/server/Program.hpp>
#include <affresco/spaces/Spaces.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace affresco::spaces {

/// The files of a space, by name.
using Files = std::map<std::string, std::string>;

inline constexpr const char* ownFile = "space.lisp"; ///< The file a space's program has besides its people's.
inline constexpr const char* aloneRole = "me";       ///< The role of whoever has a space of their own, in it.
inline constexpr const char* aloneName = "my";       ///< What everyone calls their own space.

/// Reads files as they were sent. @param given `{"prep.lisp": "(ns ...)"}`. Untrusted. @param limits The limits.
/// @return They. @throws server::ProgramError If they aren't files, or are too many or too large.
[[nodiscard]] Files filesIn(const json& given, const Limits& limits);
/// Reads the files of a folder; what isn't a plain file of its own is refused, and cases are left out.
/// @param folder The folder. @param limits The limits. @return They. @throws server::ProgramError As filesIn().
[[nodiscard]] Files filesOf(const std::filesystem::path& folder, const Limits& limits);
/// They as JSON. @param files They. @return `{"prep.lisp": "(ns ...)"}`.
[[nodiscard]] json asJson(const Files& files);

/// What a space's program is built with.
struct Making {
	std::string name;            ///< What its people call it: `kitchen`, `my`.
	std::string role;            ///< Their role in it.
	const server::Program* with; ///< The shared server's program: it names what that offers them, and only that.
	std::vector<std::string> as; ///< Their roles there.
	std::string commit;          ///< The version it is.
};

/// Builds a space's program, or says everything that a space may not say: it keeps records, asks, does and hears, and
/// has no word about anyone else. @param files Its files. @param making What with. @param limits The limits.
/// @return It.
/// @throws server::ProgramError With what is wrong, at its place in its people's files.
[[nodiscard]] std::shared_ptr<const server::Program> build(const Files& files, const Making& making,
                                                           const Limits& limits);

/// A space's program as a change of the shared server's, for its owner to propose: its files in an area there, its work
/// run as its people's role, and a rule that lets them, and nobody else, do what the space did. Its records stay.
/// @param files Its files. @param area The area. @param making What it is built with. @param own What they build.
/// @return `{"message", "revision": {"set": {"/server/program/kitchen/prep.lisp/addPrep": "(defcommand ...)"}}}`.
/// @throws server::ProgramError If the server has no such area, or something of one of its names.
[[nodiscard]] json adopted(const Files& files, const std::string& area, const Making& making,
                           const server::Program& own);

} // namespace affresco::spaces
