#pragma once

/// @file
/// The notations a document can be written in: JSON, and a Lisp notation (S-expressions) that is only another
/// spelling of the same JSON tree. Reading turns text into the tree, writing turns the tree into text; nothing is ever
/// evaluated.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::notation {

/// How a document is written.
enum class Notation {
	Json, ///< JSON, as every document was written before.
	Lisp  ///< S-expressions: `(column#list :gap 4 (label#title :text "Hello"))` (README.md).
};

/// Longest text read in the Lisp notation, in bytes: four times the largest file a screen includes (16 MiB), far
/// more than any screen, small enough that what it builds stays bounded.
inline constexpr std::size_t maxLispBytes = std::size_t{64} << 20;

/// Text that isn't a document in the Lisp notation, and where.
///
/// what() names the place: "AffrescoUI screen: board.screen.lisp: line 3, column 8: expected ')' to close the node
/// opened at line 1, column 1" (the file when it is known).
class NotationError : public DocumentError {
public:
	/// A problem at a place in the text.
	/// @param file The file the text is from, or "" if it isn't known.
	/// @param line Its line, from 1.
	/// @param column Its column, from 1, in characters.
	/// @param message What is wrong.
	NotationError(const std::string& file, std::size_t line, std::size_t column, const std::string& message);

	/// The line of the problem, from 1. @return It.
	[[nodiscard]] std::size_t line() const noexcept { return line_; }
	/// The column of the problem, from 1, in characters. @return It.
	[[nodiscard]] std::size_t column() const noexcept { return column_; }
	/// What is wrong, without the place. @return It.
	[[nodiscard]] const std::string& message() const noexcept { return message_; }

private:
	std::size_t line_;    ///< See line().
	std::size_t column_;  ///< See column().
	std::string message_; ///< See message().
};

/// The notation a file is written in, by its name: `.lisp` (for example `board.screen.lisp`) is the Lisp notation,
/// anything else JSON.
/// @param file The file.
/// @return Its notation.
[[nodiscard]] Notation notationOf(const std::filesystem::path& file);

/// The file of a document that is found by its name (an app's `app`, a feature's `feature`), in a folder:
/// `<name>.lisp`, or `<name>.json` where only that one is there, so that the refusal names it.
/// @param folder The folder.
/// @param name The document's name, without its extension.
/// @return The file; `<name>.lisp` if neither is there, so that the problem names what was looked for.
[[nodiscard]] std::filesystem::path namedDocument(const std::filesystem::path& folder, std::string_view name);

/// The notation of a map whose file isn't known, as a package that someone gave: Lisp when it starts with a comment
/// or its first key is a keyword (`{:format`), JSON otherwise.
/// @param text The text.
/// @return Its notation; reading it says whether it is a map at all.
[[nodiscard]] Notation notationIn(std::string_view text) noexcept;

/// Whether a file is a document found by this name, in either notation.
/// @param file The file.
/// @param name The document's name, without its extension.
/// @return Whether it is.
[[nodiscard]] bool isNamedDocument(const std::filesystem::path& file, std::string_view name);

/// A notation by its name, as the protocol and the command line give it.
/// @param name "json" or "lisp".
/// @return The notation, or std::nullopt for any other name.
[[nodiscard]] std::optional<Notation> notationNamed(std::string_view name) noexcept;

/// The name of a notation.
/// @param notation The notation.
/// @return "json" or "lisp".
[[nodiscard]] std::string_view nameOf(Notation notation) noexcept;

/// Reads a document, or any value, written in a notation.
/// @param text The text.
/// @param notation Its notation: JSON is read by parseUntrusted(), exactly as before.
/// @return The value.
/// @throws json::parse_error If JSON text isn't JSON.
/// @throws DocumentError If JSON text nests deeper than maxNesting or holds an overlong number; a NotationError (a
/// DocumentError) with the line and column if Lisp text isn't a value, nests deeper than maxNesting or is longer than
/// maxLispBytes.
[[nodiscard]] json read(std::string_view text, Notation notation);

/// Lets documents written in JSON be read, for the whole process: a screen, an app, a feature, a policy. Nobody writes
/// one any more, so readDocument() refuses them, and a program that opens apps never calls this. Two do: the converter of
/// `deprecated/`, with which this goes, and the tests that hand the engine a built document as a file.
/// @param allowed Whether they are read.
void readJsonDocuments(bool allowed) noexcept;

/// Whether documents written in JSON are read (readJsonDocuments()).
/// @return Whether they are; not unless a program asked.
[[nodiscard]] bool readsJsonDocuments() noexcept;

/// Refuses a document written in JSON, naming what writes it in Lisp, unless they are read (readJsonDocuments()).
/// @param file The document's file.
/// @throws DocumentError If it isn't a `.lisp` file.
void refuseJson(const std::filesystem::path& file);

/// Reads a document file's text: Lisp, by its name. The one function every reader of documents on disk goes through
/// (a screen, its includes, an app's entry and parts, the command-line tool). A file of data goes through readData().
/// @param text The file's text.
/// @param file The file.
/// @return The value.
/// @throws json::parse_error If JSON text isn't JSON, where documents written in it are read.
/// @throws DocumentError As refuseJson() and read() throw it; a NotationError names the file.
[[nodiscard]] json readDocument(std::string_view text, const std::filesystem::path& file);

/// Reads a file of data: records, a catalogue's index, a signed package. It may be JSON or Lisp, as its name says.
/// @param text The file's text.
/// @param file The file.
/// @return The value.
/// @throws json::parse_error If JSON text isn't JSON.
/// @throws DocumentError As read() throws it; a NotationError names the file.
[[nodiscard]] json readData(std::string_view text, const std::filesystem::path& file);

/// A screen file's text as JSON, for the readers that take a built document's text (Screen::fromString()). A JSON file
/// of another format (A2UI, an Adaptive Card) is given as it is; a screen of ours written in JSON is refused.
/// @param text The file's text.
/// @param file The file.
/// @return The JSON text.
/// @throws DocumentError As refuseJson() throws it, or if Lisp text isn't a value (a NotationError, naming the file).
[[nodiscard]] std::string jsonText(std::string_view text, const std::filesystem::path& file);

/// Writes a value in a notation.
///
/// JSON is written compactly, as the protocol and the history write it. Lisp is written canonically: the same value
/// always gives the same text, and reading it back gives the value, key order included.
/// @param value The value.
/// @param notation The notation.
/// @return The text.
/// @throws DocumentError If the value nests deeper than maxNesting.
[[nodiscard]] std::string write(const json& value, Notation notation);

/// Lays out a text in the Lisp notation canonically, keeping its comments and its `#_` discarded forms: a
/// comment on a line of its own stays before the member it stands before, and one that ends a line stays on that
/// member's line (one written between a key and its value moves to the value's line). Without comments, the text is
/// what write() writes of its value. Formatting twice changes nothing.
/// @param text The text.
/// @return The canonical text.
/// @throws NotationError If the text isn't one value in the Lisp notation.
[[nodiscard]] std::string format(std::string_view text);

} // namespace affresco::notation
