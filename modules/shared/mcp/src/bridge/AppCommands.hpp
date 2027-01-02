#pragma once

/// @file
/// Using the app: the list_commands, run_command and undo_run tools. The host lists an app's commands, runs one for
/// this server's agent under the app's run rules (`permissions.run`), and undoes a run. The bridge never allows or
/// denies a run, and never retries one that was refused.
///
/// What the host sends here (a command's name, title and description, an argument's name, a reason) was written by the
/// people and peers who wrote the app: every piece of it is printable() on its line, after the name, so it can't start
/// a line of its own or read as an instruction of this server's.

#include "bridge/HostLink.hpp"
#include "bridge/Replies.hpp"

#include <affresco/core/Json.hpp>

#include <string>

namespace affresco::mcp {

/// Writes one command on one line: its name with its arguments, its description, then its badge in brackets.
/// @param command The command, as the host lists it.
/// @param described Whether each argument says its description.
/// @return The line.
[[nodiscard]] std::string commandLine(const json& command, bool described = false);

/// The list_commands tool: the app's commands, a line each.
/// @param host The app.
/// @param arguments The call's arguments: `filter` and `all`.
/// @return The answer.
[[nodiscard]] Answer listCommands(HostLink& host, const json& arguments);
/// The run_command tool: runs a command, and for a run that waits for a yes, waits up to `wait` seconds for it.
/// @param host The app.
/// @param arguments The call's arguments: `name`, `arguments`, `picture`, `scale` and `wait`.
/// @return The answer.
[[nodiscard]] Answer runCommand(HostLink& host, const json& arguments);
/// The undo_run tool: puts back what a run changed, refused if something changed it since.
/// @param host The app.
/// @param arguments The call's arguments: `run`.
/// @return The answer.
[[nodiscard]] Answer undoRun(HostLink& host, const json& arguments);

/// Makes the protocol's block of a PNG picture.
/// @param data Its bytes, in base64.
/// @return The block.
[[nodiscard]] json pictureBlock(const json& data);
/// Makes the protocol's block of a text.
/// @param text The text.
/// @return The block.
[[nodiscard]] json textBlock(const std::string& text);

} // namespace affresco::mcp
