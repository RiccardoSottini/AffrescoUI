#pragma once

/// @file
/// Cases of an area's work (`work.cases.lisp`): a command, what it leaves done on the memory infrastructure, and the
/// evidence that work is safe to hand over twice and to stop anywhere (RFC 0009 sections 10.5 and 12.7).

#include <affresco/server/Cases.hpp>
#include <affresco/server/Works.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace affresco::server {

/// What a case's work runs on.
struct WorkGround {
	std::vector<std::string> answers;                              ///< The files of its connections' answers.
	Faults faults{.deliverTwice = true, .stopBetweenSteps = true}; ///< What goes wrong on purpose.
};

/// Plays a case: its command, then everything that waits, the clock moved on to each next try.
/// @param program The server. @param played The case (readCases()): `:expect` a map with any of `:calls` (how often
/// each operation of a connection was called), `:records` (some fields of records, by id) and `:logs` (lines).
/// @param ground What it runs on.
/// @return How it came out.
/// @throws ProgramError If a file of answers can't be read.
[[nodiscard]] CaseOutcome playWork(const std::shared_ptr<const Program>& program, const Case& played,
                                   const WorkGround& ground);

/// What a piece of evidence says.
struct Evidence {
	std::string verdict;              ///< `sampled`, `broken` or `unknown`. Never a proof.
	std::size_t tried = 0;            ///< The cases it was tried on.
	std::string line;                 ///< What it found, in a sentence: the case that fails, or what wasn't reached.
	std::vector<std::string> reached; ///< The workers, jobs and workflows the cases ran.
	std::vector<std::string> missed;  ///< Those no case ran.
};

/// Tries whether every worker is safe to run twice, and every workflow to stop anywhere: each case is played as it
/// should go, then with every message handed over twice and every workflow stopped after each step, both before and
/// after the step is kept. The records must end the same, and nothing may be done elsewhere more often
/// (Answers::effects()).
/// @param program The server. @param cases The cases. @param answers The files of its connections' answers.
/// @return What it found.
/// @throws ProgramError As playWork().
[[nodiscard]] Evidence twiceAndStopped(const std::shared_ptr<const Program>& program, const std::vector<Case>& cases,
                                       const std::vector<std::string>& answers);

} // namespace affresco::server
