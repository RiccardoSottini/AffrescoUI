#pragma once

/// @file
/// The commands of a server: `serve`, `grant`, `key` and `trace`. The command-line tool and affrescoui_serve, the
/// server with no graphics, both have them.

#include <span>
#include <string_view>

namespace affresco::serving {

/// How each is used, a line each. @return The lines.
[[nodiscard]] std::string_view usage() noexcept;

/// `serve <app> [--infrastructure NAME [--process NAME]] [--data FILE] [--outside FOLDER]... [--listen
/// ADDRESS:PORT] [--allow-remote] [--url URL] [--given FILE] [--answers FILE]... [--connection NAME=URL]...
/// [--private-host HOST]... [--no-record]`: serves an app until SIGINT or SIGTERM. With `--answers`, calls to other
/// systems get the answers of these files, and none leaves the process;
/// `--outside` lets the app's infrastructure lead to a folder outside the app's (every command here takes it), and
/// `--allow-remote` lets it listen to other machines: without them an app that says so is refused, by the option;
/// `--connection` leads one elsewhere, and `--private-host` lets a host on a private network be called. On POSIX both
/// are blocked before anything starts a thread.
/// @param args What follows the command's name. @return The exit code: 0, 1 if it can't start, 2 for a wrong line.
[[nodiscard]] int serveCommand(std::span<const std::string_view> args);

/// `grant <app> --code ID | --token ID [--name NAME=VALUE]... [--role ROLE]... [--hours N] [--note TEXT] [--agent
/// NAME]`, `--list` or
/// `--take-back PLACE`, with `--data FILE`: who may enter an app's server. It may run beside the server.
/// @param args As for serveCommand(). @return The exit code.
[[nodiscard]] int grantCommand(std::span<const std::string_view> args);

/// `key <app> --person ID --add KEY`, `--take-back KEY` or `--list`: the public keys people sign their decisions with
/// (modules/server/change). It may run beside the server.
/// @param args As for serveCommand(). @return The exit code.
[[nodiscard]] int keyCommand(std::span<const std::string_view> args);

/// `trace <app> <record or trace> [--data FILE]`: every call that wrote a record, each as its sentences.
/// @param args As for serveCommand(). @return The exit code.
[[nodiscard]] int traceCommand(std::span<const std::string_view> args);

} // namespace affresco::serving
