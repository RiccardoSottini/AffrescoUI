#pragma once

/// @file
/// How a screen's files are read and where its data is kept: shared by Screen::fromFile() and
/// Screen::fromApp().

#include "ScreenIncludes.hpp"
#include "affresco/core/Json.hpp"

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <streambuf>
#include <string>
#include <string_view>

namespace affresco::detail {

/// Reads what is left in a stream, into a string sized once when the stream can say how much that is (a file),
/// so that a large file is neither copied twice nor grown step by step as `std::stringstream << rdbuf()` does.
/// @param in The stream's buffer, read from where it is.
/// @param most The most bytes read: a longer stream gives its first @p most.
/// @return The bytes read.
std::string readAll(std::streambuf& in, std::size_t most = std::numeric_limits<std::size_t>::max());

/// The name of a place's data in the data folder: a name the place chose (an app's id, a screen file's name),
/// bound to the first place that uses it, so that another place with the same name never gets its data or the
/// person's decisions. The record holds the place, absolute with its links followed; one without a record (new, or
/// kept before names were bound) is recorded as this place's. A place written in Lisp takes the data it had while it was
/// written in JSON; the place in JSON, opened again, then has data of its own.
/// @param recordOf Where a name's record is.
/// @param name The name the place chose.
/// @param location The place: an app's folder or a screen file.
/// @return @p name if it is this place's, else `<name>~<hash of the place>`, this place's own.
/// @throws ScreenError If all of its names are recorded as other places'.
std::string boundDataName(const std::function<std::filesystem::path(const std::string&)>& recordOf,
                          const std::string& name, const std::filesystem::path& location);

/// What fromFile() keeps of a screen file in the data folder, each after its name (stateLocation()):
/// "habits.history", "habits.state.json", ... Its `<name>.location` record is beside them.
inline constexpr std::array<std::string_view, 7> screenDataSuffixes = {
    ".history",         ".state.json", ".state.json.before-data.json", ".data.sqlite", ".data.sqlite-wal",
    ".data.sqlite-shm", ".usage.json"};

/// Where a screen file's data on disk is kept: its "persist" state and its history.
/// @param dataDirectory The data folder (Screen::defaultDataDirectory()).
/// @param screenFile The screen file.
/// @param suffix What is kept: ".state.json" or ".history".
/// @return In the data folder, the file's name without ".screen.json", then @p suffix: "habits.screen.json" gives
/// "habits.history". A folder's index screen is named after its folder: "flow/index.screen.json" gives "flow.history".
/// The name is the file's own while no other file has it (boundDataName(), recorded in "habits.location").
std::filesystem::path stateLocation(const std::filesystem::path& dataDirectory, const std::filesystem::path& screenFile,
                                    std::string_view suffix);

/// The name a change set records as its template: the screen file's name, with its folder for an index screen
/// ("flow/index.screen.json"), whose own name says nothing.
/// @param screenFile The screen file.
/// @return The name.
std::string templateName(const std::filesystem::path& screenFile);

} // namespace affresco::detail
