#pragma once

/// @file
/// The small files the host keeps for the person beside an app's data (the lenses and the form they chose): where
/// they go, how they are read back (untrusted, capped) and written (atomically, under a name of their own, readable by
/// the person alone).

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace host {

/// Where an app keeps one of the person's files.
/// @param dataDirectory The data folder.
/// @param appId The app's id; empty for a document opened alone.
/// @param entry The app's screen file.
/// @param kind What the file holds, a plain word ("lenses", "forms").
/// @return `<data>/apps/<id>/<kind>.json`, or `<data>/<screen>.<kind>.json` for a document opened alone (either
/// notation's file gives the same name, and an `index` file its folder's).
[[nodiscard]] std::filesystem::path personFile(const std::filesystem::path& dataDirectory, const std::string& appId,
                                               const std::filesystem::path& entry, std::string_view kind);

/// Reads one of the person's files, if it is a regular file (not a link) of at most @p maxBytes.
/// @param file The file.
/// @param maxBytes The largest it may be.
/// @return Its text, or std::nullopt if it is refused or can't be read.
[[nodiscard]] std::optional<std::string> readPersonFile(const std::filesystem::path& file, std::size_t maxBytes);

/// Writes one of the person's files atomically (a new file renamed over the old), readable by the person alone, in
/// folders of their own.
/// @param file The file.
/// @param text What it holds.
/// @return false if it couldn't be written; the old file is then left as it was.
bool writePersonFile(const std::filesystem::path& file, std::string_view text);

} // namespace host
