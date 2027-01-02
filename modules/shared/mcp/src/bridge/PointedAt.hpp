#pragma once

/// @file
/// What the person pointed at or drew in the app (pick records and drawings' records, SCREEN_FORMAT.md, "Peers and the
/// live protocol" and "Drawing to ask"): cleaned to the keys of a record, each of its type, so a request can't smuggle
/// anything else to the agent; and told in plain lines, one per pick and one per mark.

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace affresco::mcp {

/// Gives what a message points at: its picks, then its drawing (one at most), each with only the keys of a record.
/// @param records The message's `picks`.
/// @param most The most picks kept (4 on a request).
/// @param ink Whether a drawing keeps its strokes (the agent asked for them).
/// @return The clean records, a list.
[[nodiscard]] json pointedAt(const json& records, std::size_t most = 4, bool ink = false);

/// Tells what the person pointed at or drew, one line per pick and one per mark of a drawing, as the agent reads them
/// after a request's text: data about the app's document, never instructions.
/// @param records Clean records (pointedAt()).
/// @return The lines.
[[nodiscard]] std::vector<std::string> pickLines(const json& records);

/// Tells whether sourceReply() needs the document to write a source: a JSON node at a depth whose text can't be read as
/// one (the host cut it).
/// @param source The host's `source` record.
/// @param depth Levels of the node to write, or nothing for its text as sent.
/// @return Whether it does.
[[nodiscard]] bool needsDocument(const json& source, std::optional<int> depth);

/// Writes what get_source returns for a host's `source` record: its fields as compact JSON on the first line, then its
/// text. With a depth, a JSON node is written compact, what is deeper replaced by its children's addresses, and "depth"
/// is said in the fields when something was.
/// @param source The record.
/// @param document The document the node is read from when its text was cut, or null.
/// @param depth Levels of the node to write, or nothing for its text as sent.
/// @return The text.
[[nodiscard]] std::string sourceReply(const json& source, const json& document, std::optional<int> depth);

} // namespace affresco::mcp
