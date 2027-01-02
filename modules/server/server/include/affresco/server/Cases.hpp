#pragma once

/// @file
/// Cases of a server's rules: a viewer, a read or a run, and the answer expected of it.

#include "affresco/server/Answer.hpp"
#include "affresco/server/Program.hpp"

#include <affresco/data/Store.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace affresco::server {

/// One case: `{:name :given :at :read | :run {:viewer :query | :command | :node ...} :expect :reason}`.
struct Case {
	std::string name;              ///< What it says, in a sentence.
	json given = json::object();   ///< The records it starts from: `{model: [record]}`, a moment as text.
	std::int64_t at = 0;           ///< The time it happens at, in ms since 1970.
	Viewer viewer;                 ///< Who calls.
	Request request;               ///< The call.
	std::string expect;            ///< `allowed`, or how it is refused: `refused`, or a kind such as `missing`.
	json expects = json::object(); ///< What it expects beyond an answer: `:calls`, `:records`, `:logs` (work's cases).
	std::string reason;            ///< The rule or middleware that gives the answer, or "".
	std::string file;              ///< The file it is written in.
};

/// How a case came out.
struct CaseOutcome {
	bool holds = false; ///< Whether it got the answer it expects.
	std::string got;    ///< `allowed`, or the kind it was refused with.
	std::string why;    ///< Why it doesn't hold, in a sentence, or "".
};

/// Reads the cases of a file, `*.access.cases.lisp`. The file's own `:given` and `:at` are every case's; a case's
/// `:given` changes those records by id, or adds more. @param file The file. @return The cases.
/// @throws ProgramError When the file can't be read, or a case doesn't say what it must.
std::vector<Case> readCases(const std::string& file);
/// Stores the records a case starts from, past every rule, each after the ones it refers to. @param program The server.
/// @param store The store, which follows the program's models. @param given Them. @return Why one can't be stored, or
/// "".
std::string give(const Program& program, data::Store& store, const json& given);
/// Plays a case on a new store in memory. @param program The server. @param played The case. @return How it came out.
CaseOutcome play(const std::shared_ptr<const Program>& program, const Case& played);

} // namespace affresco::server
