#pragma once

/// @file
/// What a review of a server program is shown, and how strong each piece of it is (RFC 0009 section 10.5): gather()
/// tries the program a change proposes, and again() runs one failure once more from the line that names it.

#include <affresco/evidence/Reads.hpp>
#include <affresco/server/Cases.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::evidence {

class Runs;

/// How strong a piece of evidence is. It never says more than was done.
enum class Verdict : std::uint8_t {
	Proven,  ///< Decided for every case there can be.
	Bounded, ///< Every case up to a size the piece states. Never a proof.
	Sampled, ///< A stated number of cases, written, recorded or generated. Never a proof.
	Broken,  ///< A case fails: the piece holds the smallest one found, and the line that runs it again.
	Unknown  ///< It couldn't be judged, and the piece says why.
};

/// A verdict's word. @param verdict It. @return `proven`, `bounded`...
[[nodiscard]] std::string_view nameOf(Verdict verdict) noexcept;

/// One of the cases or rules a piece is made of, kept so that a later change needn't try it again.
struct Part {
	std::string name;                   ///< The case's sentence, or the rule.
	std::string of;                     ///< A hash of the cases it was tried on, or "".
	Verdict verdict = Verdict::Unknown; ///< How strong it is.
	std::string line;                   ///< What it found, in a sentence, or "".
	std::set<std::string> read;         ///< The definitions it read (Reads::of()).
};

/// One piece of evidence.
struct Piece {
	std::string name;                   ///< `cases`, `watching`, `states`, `replay`, `twice` or `scenarios`.
	Verdict verdict = Verdict::Unknown; ///< How strong it is.
	std::string line;                   ///< What it found, in a sentence with its numbers.
	std::size_t tried = 0;              ///< What was tried now: cases, recorded runs, or calls of a walk.
	std::size_t carried = 0;            ///< What wasn't, as it reads nothing the change touches.
	std::uint64_t seed = 0;             ///< What new ids came from: the same seed gives the same piece.
	std::string again;                  ///< Broken: what `affrescoui evidence <app> --again` takes. Else "".
	std::vector<std::string> missed;    ///< What nothing tried: rules no case watches, workers no case reaches.
	std::vector<Part> parts;            ///< What it is made of.
	json details = json::object();      ///< More to show: `states` has `lives`, each with its `mermaid`.

	/// It as a review keeps it. @return `{"name", "verdict", "line", ...}`.
	[[nodiscard]] json toJson() const;
	/// Reads one kept. @param kept toJson()'s. @return It. @throws DocumentError If it isn't one.
	[[nodiscard]] static Piece fromJson(const json& kept);
};

/// How much a piece may cost. Whatever ends first ends it, and its verdict says what was done until then.
struct Budget {
	std::int64_t ms = 3000;    ///< Real time for one piece.
	std::size_t calls = 20000; ///< Calls of the server for one piece.
};

/// What evidence is asked of.
struct Question {
	std::shared_ptr<const server::Program> before; ///< The program that runs now, or nullptr: nothing is carried over.
	std::shared_ptr<const server::Program> after;  ///< The program proposed. Required.
	std::vector<server::Case> cases;               ///< The cases of its rules (server::readCases()).
	std::vector<server::Case> workCases;           ///< The cases of its work.
	std::vector<std::string> answers;              ///< The files of its connections' answers.
	const Runs* runs = nullptr;                    ///< The recorded runs, or nullptr.
	std::vector<Piece> earlier;                    ///< What gather() said of `before`, to carry over from.
	std::uint64_t seed = 7;                        ///< Where new ids come from.
	Budget budget{};                               ///< What each piece may cost.
	/// The pieces wanted, by name; empty: all of them.
	std::set<std::string> only{};
	/// Plays the whole app's scenarios on the proposed program, where there are clients to play; none: the piece is
	/// `unknown`.
	std::function<Piece(const Question&)> scenarios{};
};

/// Gathers the evidence of a program, or of a change to one. It reaches nothing real: stores in memory, a clock that
/// stands still, connections that answer what a file says.
/// @param question What is asked.
/// @return The pieces, in the order a review shows them. A piece that fails to run is `unknown`, and says why.
[[nodiscard]] std::vector<Piece> gather(const Question& question);

/// Runs one failure again. @param question The program, the cases and the runs it was found with; `before`, `earlier`
/// and `budget` aren't read. @param line Piece::again.
/// @return The piece: Broken if it still fails, with what happened; else Sampled, over that one case.
/// @throws DocumentError If the line isn't one.
[[nodiscard]] Piece again(const Question& question, const std::string& line);

} // namespace affresco::evidence
