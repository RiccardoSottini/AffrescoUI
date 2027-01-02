#pragma once

/// @file
/// What makes each piece of evidence, and what they share: what a change touches, and what may be carried over.

#include <affresco/evidence/Evidence.hpp>
#include <affresco/evidence/Recorder.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::evidence {

/// A question with what is worked out of it once.
class Asked {
public:
	/// Works it out. @param question The question; outlives this.
	explicit Asked(const Question& question);

	/// The question. @return It.
	[[nodiscard]] const Question& question() const noexcept { return question_; }
	/// What the definitions of the proposed program read. @return It.
	[[nodiscard]] const Reads& after() const noexcept { return after_; }
	/// What a call reads, in both programs. @param request The call. @return Addresses.
	[[nodiscard]] std::set<std::string> readBy(const server::Request& request) const;
	/// What definitions read, in both programs. @param names Their names. @return Addresses.
	[[nodiscard]] std::set<std::string> readBy(const std::vector<std::string>& names) const;
	/// Whether the change can alter what reads some definitions. @param read They. @return true if so, or if there is
	/// no program before.
	[[nodiscard]] bool alters(const std::set<std::string>& read) const;
	/// What was found of a part before, where the change can't alter it. @param piece The piece. @param part The part's
	/// name. @param of What it was tried on (Part::of). @param read What it reads now.
	/// @return It, or nullptr if it must be tried.
	[[nodiscard]] const Part* carried(const std::string& piece, const std::string& part, const std::string& of,
	                                  const std::set<std::string>& read) const;
	/// A piece found of the program before. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Piece* earlier(const std::string& name) const;

private:
	const Question& question_;      ///< See question().
	Reads after_;                   ///< See after().
	std::optional<Reads> before_;   ///< The same of the program before.
	std::set<std::string> touched_; ///< What the change touches.
};

/// The time and the calls a piece has left.
class Left {
public:
	/// Starts now. @param budget What it has.
	explicit Left(const Budget& budget)
	    : until_(std::chrono::steady_clock::now() + std::chrono::milliseconds(budget.ms)), calls_(budget.calls) {}
	/// Takes one call. @return false if there is nothing left.
	bool take() {
		if(calls_ == 0 || std::chrono::steady_clock::now() >= until_) return false;
		--calls_;
		return true;
	}

private:
	std::chrono::steady_clock::time_point until_; ///< When its time is spent.
	std::size_t calls_;                           ///< The calls left.
};

/// Whether the written cases get their answers. @param asked What is asked. @return The piece `cases`.
[[nodiscard]] Piece casesPiece(const Asked& asked);
/// Whether the cases test the rules. @param asked What is asked. @return The piece `watching`.
[[nodiscard]] Piece watchingPiece(const Asked& asked);
/// Whether any calls break a rule that must hold. @param asked What is asked. @return The piece `states`.
[[nodiscard]] Piece statesPiece(const Asked& asked);
/// Whether recorded calls are answered as they were. @param asked What is asked. @return The piece `replay`.
[[nodiscard]] Piece replayPiece(const Asked& asked);
/// Whether work is safe to do twice and to stop. @param asked What is asked. @return The piece `twice`.
[[nodiscard]] Piece twicePiece(const Asked& asked);

/// A case that failed, once more. @param question The question. @param what What Piece::again holds after the name.
/// @return The piece.
[[nodiscard]] Piece caseAgain(const Question& question, const json& what);
/// A path that broke a rule, once more. @param question The question. @param what As caseAgain()'s. @return The piece.
[[nodiscard]] Piece statesAgain(const Question& question, const json& what);
/// A recorded call answered otherwise, once more. @param question The question. @param what As caseAgain()'s. @return
/// The piece.
[[nodiscard]] Piece replayAgain(const Question& question, const json& what);
/// Work that ended otherwise when done twice, once more. @param question The question. @param what As caseAgain()'s.
/// @return The piece.
[[nodiscard]] Piece twiceAgain(const Question& question, const json& what);

/// What a case is, to tell whether it is still the same. @param one The case. @return A hash.
[[nodiscard]] std::string caseKey(const server::Case& one);
/// A line that runs a failure again. @param piece The piece's name. @param what What it needs. @return It.
[[nodiscard]] std::string againLine(const std::string& piece, const json& what);
/// A number and its noun. @param count The number. @param noun The noun, one of them. @return `1 case`, `4,812 cases`.
[[nodiscard]] std::string counted(std::size_t count, const std::string& noun);
/// Names in a sentence. @param names They. @param last The word before the last. @return `a, b or c`.
[[nodiscard]] std::string listed(const std::vector<std::string>& names, const std::string& last);
/// What to say of what was carried over. @param count How many. @param noun Of what, or "" for some of
/// those just counted. @return `; 4 cases ...`, or "".
[[nodiscard]] std::string carriedWords(std::size_t count, std::string_view noun = "");
/// What to say of what there was no time for. @param count How many. @param noun Of what. @return It, or "".
[[nodiscard]] std::string leftOutWords(std::size_t count, std::string_view noun);

} // namespace affresco::evidence
