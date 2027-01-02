#pragma once

/// @file
/// The evidence of an app as its files hold it: its server, the cases written beside it, and what a person reads of
/// the pieces. `affrescoui evidence` is this and a command line.

#include <affresco/evidence/Evidence.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace affresco::evidence {

/// An app's server, with its cases.
struct App {
	std::filesystem::path server;                   ///< Its entry file.
	std::shared_ptr<const server::Program> program; ///< It. The commit is a digest of what its files hold.
	std::vector<server::Case> cases;                ///< Of every `access.cases.lisp`, beside or below the entry file.
	std::vector<server::Case> workCases;            ///< Of every `work.cases.lisp`.
	std::vector<std::string> answers;               ///< What other systems answer: files of `infrastructure/cases/`.
};

/// Reads one. @param given The app's folder, its `app.lisp`, or the server's own entry file. @return It.
/// @throws server::ProgramError If the app can't be read or has no server, or the server or a file of cases isn't
/// right.
/// @throws DocumentError If a file of answers can't be read.
[[nodiscard]] App readApp(const std::filesystem::path& given);

/// What to ask of an app, or of a change to it. @param after The app. @param before As it was, or nullptr.
/// @return The question, with nothing recorded and nothing earlier.
[[nodiscard]] Question questionOf(const App& after, const App* before = nullptr);

/// The pieces as a person reads them in a terminal: a line for each with its verdict, the lives of the records, and the
/// line that runs each failure again. @param pieces They. @return The text.
[[nodiscard]] std::string print(const std::vector<Piece>& pieces);

} // namespace affresco::evidence
