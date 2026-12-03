#pragma once

/// @file
/// @brief The documents the `lsp` service has open with its server: their whole texts, synced from a screen's call or
/// read from the folder, at most a few hundred at once (the least recently used closes first).

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::services::lsp {

constexpr std::size_t largestText = std::size_t{8} << 20;    ///< Bytes of a document's text, at most 8 MiB.
constexpr long long largestPosition = std::int64_t{1} << 30; ///< A line or a column, at most.

/// @brief A document the server has open.
struct Document {
	std::string text;                    ///< Its text, as last sent.
	std::vector<std::size_t> lineStarts; ///< Where each of its lines starts.
	std::string languageId;              ///< Its LSP language.
	long long version = 1;               ///< The last version sent.
	std::uint64_t used = 0;              ///< When it was last used, to close the least recent.
};

/// @brief The open documents, by path relative to the folder. Main thread only.
class Documents {
public:
	/// @brief Sends a notification to the server; throws std::runtime_error if it can't.
	using Notify = std::function<void(std::string_view method, json params)>;

	/// @brief No document open yet.
	/// @param root The folder the paths are in.
	/// @param language The language a document opens in when its sync names none ("" for plaintext).
	/// @param notify Sends didOpen, didChange and didClose.
	Documents(std::filesystem::path root, std::string language, Notify notify);

	/// @brief Says whether the server takes documents (its textDocumentSync isn't None); if not, nothing is sent.
	/// @param sends Whether it does.
	void setSends(bool sends) noexcept { sends_ = sends; }

	/// @brief Opens a document with the server, or sends its new text: the one given, or else the file's.
	/// @param path The file, relative.
	/// @param text The call's `text`: a string, or anything else to read the file.
	/// @param language The call's `language`: a string, or anything else for the default.
	/// @return The version sent.
	/// @throws std::runtime_error If the text is too large, isn't UTF-8, or can't be read, or the server is busy.
	long long sync(const std::string& path, const json& text, const json& language);

	/// @brief Closes a document with the server.
	/// @param path The file, relative.
	void close(const std::string& path);

	/// @brief Whether a document is open.
	/// @param path The file, relative.
	/// @return Whether it is.
	[[nodiscard]] bool isOpen(std::string_view path) const { return documents_.contains(path); }

	/// @brief A position in an open document as the server counts it.
	/// @param path The file, relative.
	/// @param line The call's `line`, from 0 (0 if it isn't a whole number); past the last line, the last.
	/// @param column The call's `column`, in code points (0 if it isn't a whole number).
	/// @param utf16 Whether the server counts columns in UTF-16 units (else in code points).
	/// @return `{ "line", "character" }`.
	/// @throws std::out_of_range If the document isn't open.
	[[nodiscard]] json position(const std::string& path, const json& line, const json& column, bool utf16) const;

	/// @brief A server's column, in UTF-16 units, in code points, through an open document's line.
	/// @param path The file, relative.
	/// @param line The line, from 0.
	/// @param column The server's column.
	/// @return It in code points, or as given if the document isn't open or has no such line.
	[[nodiscard]] std::size_t codePoints(const std::string& path, std::size_t line, std::size_t column) const;

private:
	/// @brief A file's text, from the disk.
	/// @param path The file, relative.
	/// @return Its text.
	/// @throws std::runtime_error If it can't be read, is too large or isn't UTF-8.
	[[nodiscard]] std::string read(const std::string& path) const;

	/// @brief Opens a document with the server, closing the least recent first if too many are open.
	/// @param path The file, relative.
	/// @param text Its text.
	/// @param language The call's `language`: a string, or anything else for the default.
	/// @return The document, at version 1.
	Document& open(const std::string& path, std::string text, const json& language);

	/// @brief Finds where each of a document's lines starts.
	/// @param document The document; its lineStarts are set.
	static void index(Document& document);

	/// @brief Closes the document used least recently.
	void closeLeastRecent();

	std::filesystem::path root_;                             ///< See the constructor.
	std::string language_;                                   ///< See the constructor.
	Notify notify_;                                          ///< See the constructor.
	bool sends_ = true;                                      ///< See setSends().
	std::map<std::string, Document, std::less<>> documents_; ///< Open, by path.
	std::uint64_t clock_ = 0;                                ///< Counts the documents' uses.
};

} // namespace affresco::services::lsp
