#pragma once
/// @file
/// The commands of `affrescoui_convert`, for apps written in JSON (deprecated/README.md).

#include "Cli.hpp"

#include <span>
#include <string_view>

namespace affresco::cli {

/// `value`: one value written in the other notation.
/// @param args The arguments.
/// @return How it ended.
Exit convertValue(std::span<const std::string_view> args);

/// `fmt`: lays out a JSON file.
/// @param args The arguments.
/// @return How it ended.
Exit formatJson(std::span<const std::string_view> args);

/// `ids`: gives readable ids to the nodes of a JSON screen that have none.
/// @param args The arguments.
/// @return How it ended.
Exit nameScreenNodes(std::span<const std::string_view> args);

/// `strings extract` and `strings split`: move a JSON app's text to one language file per language.
/// @param args The arguments.
/// @return How it ended.
Exit moveStrings(std::span<const std::string_view> args);

/// `migrate`: rewrites version 1 files as version 2, keeping everything else as written.
/// @param args The arguments.
/// @return How it ended.
Exit migrateFiles(std::span<const std::string_view> args);

/// `lisp-binding`: writes an expression's text as the Lisp form a program writes for it; with `--prove`, translates
/// every such text in some JSON files, builds each back and compares the parsed trees.
/// @param args The texts, or `--prove` (and `--verbose`) and files or folders.
/// @return Success, or Problems if one can't be translated or proven.
Exit lispBinding(std::span<const std::string_view> args);

} // namespace affresco::cli
