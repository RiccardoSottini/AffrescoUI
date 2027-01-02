/// @file
/// affrescoui_serve: a server written in Lisp, served with no graphics (apps/server/README.md): what a container runs.
/// The command-line tool `affrescoui` has the same commands.

#include "Commands.hpp"

#include <iostream>
#include <string_view>
#include <vector>

/// Runs a command.
/// @param argc The argument count. @param argv The arguments.
/// @return The exit status.
// NOLINTNEXTLINE(bugprone-exception-escape): only running out of memory escapes, which ends the program anyway
int main(int argc, char** argv) {
	const std::vector<std::string_view> args(argv + 1, argv + argc);
	const std::span<const std::string_view> rest = std::span(args).subspan(args.empty() ? 0 : 1);
	if(!args.empty() && args[0] == "serve") return affresco::serving::serveCommand(rest);
	if(!args.empty() && args[0] == "grant") return affresco::serving::grantCommand(rest);
	if(!args.empty() && args[0] == "key") return affresco::serving::keyCommand(rest);
	if(!args.empty() && args[0] == "trace") return affresco::serving::traceCommand(rest);
	std::cerr << "usage: affrescoui_serve COMMAND\n" << affresco::serving::usage();
	return 2;
}
