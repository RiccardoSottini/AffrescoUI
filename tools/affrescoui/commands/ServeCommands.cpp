/// @file
/// `affrescoui serve`, `grant`, `key` and `trace`: a server written in Lisp, run and looked into (apps/server/serve).

#include "Cli.hpp"
#include "Commands.hpp"

namespace affresco::cli {

namespace {

/// How a command of the server ended. @param code Its exit code. @return It, in this tool's.
Exit ended(int code) { return code == 0 ? Exit::Success : code == 2 ? Exit::Usage : Exit::Failure; }

/// `serve`: a server written in Lisp, served until it is told to stop (commands/ServeCommands.cpp).
/// @param args Its arguments.
/// @return Success once it has stopped politely.
Exit serveServer(std::span<const std::string_view> args) { return ended(serving::serveCommand(args)); }

} // namespace

Command serveCommand() {
	return {
	    "serve",
	    "<app> [--infrastructure NAME [--process NAME]] [--data FILE] [--outside FOLDER]... [--listen ADDRESS:PORT] "
	    "[--allow-remote] "
	    "[--url URL] [--proxy ADDRESS]... [--given FILE] [--answers FILE]... [--connection NAME=URL]... "
	    "[--private-host HOST]... [--no-record] [--lease SECONDS]",
	    "Run an app's server on this machine until it is told to stop: its records in one file beside the app, at "
	    "127.0.0.1:7420; --given: the records a new store begins with; --answers: what other systems answer, so "
	    "that no call leaves the process; --no-record: calls aren't kept for affrescoui evidence --runs; --proxy: "
	    "the address of the proxy in front, which says who calls; --lease: how long a process of several may be "
	    "silent before its work is taken up; --outside: a folder outside the app that its infrastructure may use",
	    serveServer};
}

namespace {

/// `grant`: who may enter an app's server.
/// @param args Its arguments.
/// @return Success once it is kept, listed or taken back.
Exit grantEntry(std::span<const std::string_view> args) { return ended(serving::grantCommand(args)); }

} // namespace

Command grantCommand() {
	return {
	    "grant",
	    "<app> --code ID | --token ID [--name NAME=VALUE]... [--role ROLE]... [--hours N] [--note TEXT] "
	    "[--agent NAME] | --list | --take-back PLACE [--data FILE]",
	    "Let someone enter an app's server: prints their code or token, once; --list says who may, --take-back ends "
	    "it; --agent: the token is an assistant's, who proposes for them and decides nothing",
	    grantEntry};
}

namespace {

/// `key`: the public keys people sign what they decide with.
/// @param args Its arguments.
/// @return Success once it is kept, listed or taken back.
Exit keyEntry(std::span<const std::string_view> args) { return ended(serving::keyCommand(args)); }

} // namespace

Command keyCommand() {
	return {"key", "<app> --person ID --add KEY | --person ID --take-back KEY | --list [--data FILE]",
	        "Say with which public key a person signs what they decide of an app that changes while it runs", keyEntry};
}

namespace {

/// `trace`: what a server did that wrote a record.
/// @param args Its arguments.
/// @return Success once it is printed.
Exit printTrace(std::span<const std::string_view> args) { return ended(serving::traceCommand(args)); }

} // namespace

Command traceCommand() {
	return {"trace", "<app> <record | trace> [--data FILE]",
	        "Tell what an app's server did that wrote a record: each call, the rules it met and who was told",
	        printTrace};
}

} // namespace affresco::cli
