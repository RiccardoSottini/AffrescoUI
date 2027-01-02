/// @file
/// `affrescoui serve`, `grant`, `key` and `trace`: a server written in Lisp, run and looked into (apps/server/serve).

#include "Cli.hpp"
#include "Commands.hpp"

namespace affresco::cli {

namespace {

/// How a command of the server ended. @param code Its exit code. @return It, in this tool's.
Exit ended(int code) { return code == 0 ? Exit::Success : code == 2 ? Exit::Usage : Exit::Failure; }

} // namespace

Exit serveServer(std::span<const std::string_view> args) { return ended(serving::serveCommand(args)); }

Exit grantEntry(std::span<const std::string_view> args) { return ended(serving::grantCommand(args)); }

Exit keyEntry(std::span<const std::string_view> args) { return ended(serving::keyCommand(args)); }

Exit printTrace(std::span<const std::string_view> args) { return ended(serving::traceCommand(args)); }

} // namespace affresco::cli
