/// @file
/// The Launcher's command line (apps/ui/launcher/HostOptions.cpp): every option it takes, read into its place, and
/// every argument it doesn't know refused with the usage.

#include "../../apps/ui/launcher/HostOptions.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

/// The usage the Launcher prints for an argument it doesn't know.
constexpr const char* usage =
    "usage: affrescoui_launcher [file.screen.json] [--socket DIR] [--data DIR] [--mode default|acceptEdits|plan] "
    "[--auto-accept] [--plugin changes.json] [--usage] [--folder DIR] [--allow NAME[=PROGRAM ARG...]] [--ask TEXT] "
    "[--apps DIR] [--grant KEY] [--nrepl [PORT]] [--catalogue DIR [--trust-unsigned-catalogue]] "
    "[--device-site DIR] [--client NAME]\n"
    "       affrescoui_launcher --permissions APP\n"
    "       affrescoui_launcher --join LINK\n";

/// A command line read, and what it printed.
struct Read {
	std::optional<host::Options> options = std::nullopt; ///< The options, or std::nullopt if it was refused.
	std::string printed = {};                            ///< What it printed.
};

/// Reads a command line, the program's name put first.
/// @param arguments The arguments after it.
/// @return What it read.
Read readLine(const std::vector<const char*>& arguments) {
	std::vector<const char*> argv = {"affrescoui_launcher"};
	argv.insert(argv.end(), arguments.begin(), arguments.end());
	std::ostringstream printed;
	Read read;
	read.options = host::parseArguments(static_cast<int>(argv.size()), argv.data(), printed);
	read.printed = printed.str();
	return read;
}

/// The options of a command line that must be accepted.
/// @param read The command line read.
/// @return Its options, or the defaults when it was refused (a failed REQUIRE has ended the case then).
host::Options acceptedOptions(const Read& read) {
	REQUIRE(read.options.has_value());
	return read.options.has_value() ? *read.options : host::Options{};
}

/// Reads a command line that must be accepted.
/// @param arguments The arguments after the program's name.
/// @return Its options.
host::Options accepted(const std::vector<const char*>& arguments) { return acceptedOptions(readLine(arguments)); }

/// Checks that a command line is refused with the usage.
/// @param arguments The arguments.
void checkRefused(const std::vector<const char*>& arguments) {
	const Read read = readLine(arguments);
	CHECK_FALSE(read.options.has_value());
	CHECK(read.printed == usage);
}

} // namespace

TEST_CASE("host options: no argument opens the Launcher with the defaults") {
	const Read read = readLine({});
	CHECK(read.printed.empty());
	const host::Options options = acceptedOptions(read);
	CHECK(options.file.empty());
	CHECK(options.socketDir == affresco::Screen::defaultSocketDirectory());
	CHECK(options.dataDir == affresco::Screen::defaultDataDirectory());
	CHECK_FALSE(options.mode);
	CHECK_FALSE(options.usage);
	CHECK_FALSE(options.editor);
	CHECK(options.editorPort == 0);
	CHECK_FALSE(options.trustUnsignedCatalogue);
	CHECK(options.deviceSite.empty());
}

TEST_CASE("host options: every option that takes a value goes to its place, the lists in order") {
	const Read read = readLine({"app/index.screen.json",
	                            "--socket",
	                            "out/s",
	                            "--data",
	                            "data",
	                            "--plugin",
	                            "a.json",
	                            "--plugin",
	                            "b.json",
	                            "--folder",
	                            "work",
	                            "--allow",
	                            "git",
	                            "--allow",
	                            "shell",
	                            "--ask",
	                            "hello",
	                            "--apps",
	                            "apps",
	                            "--grant",
	                            "audio",
	                            "--grant",
	                            "program:git",
	                            "--catalogue",
	                            "catalogue",
	                            "--device-site",
	                            "site",
	                            "--mode",
	                            "plan"});
	CHECK(read.printed.empty());
	const host::Options options = acceptedOptions(read);
	CHECK(options.file == "app/index.screen.json");
	CHECK(options.socketDir == "out/s");
	CHECK(options.dataDir == "data");
	CHECK(options.plugins == std::vector<std::string>{"a.json", "b.json"});
	CHECK(options.folder == "work");
	CHECK(options.allowed == std::vector<std::string>{"git", "shell"});
	CHECK(options.ask == "hello");
	CHECK(options.apps == "apps");
	CHECK(options.grants == std::vector<std::string>{"audio", "program:git"});
	CHECK(options.catalogue == "catalogue");
	CHECK(options.deviceSite == "site");
	CHECK((options.mode == affresco::Mode::Plan));
	CHECK(options.forget.empty());
}

TEST_CASE("host options: the switches, and the last of --mode and --auto-accept wins") {
	const host::Options read = accepted({"--usage", "--trust-unsigned-catalogue", "--mode", "plan", "--auto-accept"});
	CHECK(read.usage);
	CHECK(read.trustUnsignedCatalogue);
	CHECK((read.mode == affresco::Mode::AcceptEdits));
	const host::Options later = accepted({"--auto-accept", "--mode", "default"});
	CHECK((later.mode == affresco::Mode::Default));
}

TEST_CASE("host options: --permissions names the app to forget, and a later file is the app") {
	const host::Options read = accepted({"--permissions", "flow", "first", "second"});
	CHECK(read.forget == "flow");
	CHECK(read.file == "second");
}

TEST_CASE("host options: --join takes a link in place of an app") {
	const char* const link = "http://192.168.1.4:7000/device.html#code";
	CHECK(accepted({"--join", link}).join == link);
	CHECK(accepted({}).join.empty());
	checkRefused({"--join"});
	checkRefused({"--join", link, "app"});
	checkRefused({"app", "--join", link});
	checkRefused({"--permissions", "flow", "--join", link});
}

TEST_CASE("host options: --nrepl takes a port only when the next argument is one") {
	const host::Options alone = accepted({"app", "--nrepl"});
	CHECK(alone.editor);
	CHECK(alone.editorPort == 0);
	const host::Options port = accepted({"--nrepl", "7888", "app"});
	CHECK(port.editorPort == 7888);
	CHECK(port.file == "app");
	const host::Options highest = accepted({"--nrepl", "65535"});
	CHECK(highest.editorPort == 65535);
	// Not a port: --nrepl takes one argument, and the next is read on its own (here, the app)
	for(const char* next : {"65536", "-1", "12a", "app", "+80", " 80"}) {
		const host::Options read = accepted({"--nrepl", next});
		CHECK(read.editor);
		CHECK(read.editorPort == 0);
		CHECK(read.file == next);
	}
	checkRefused({"--nrepl", "--bogus"});
}

TEST_CASE("host options: an unknown option, a missing value or an unknown mode prints the usage") {
	checkRefused({"--bogus"});
	checkRefused({"--help"});
	checkRefused({"app", "--socket"});
	checkRefused({"--data"});
	checkRefused({"--mode"});
	checkRefused({"--mode", "wrong"});
	checkRefused({"--mode", "Plan"});
	checkRefused({"--trust-unsigned-catalogue", "--zzz"});
	checkRefused({"--grant"});
	checkRefused({"--socket=out/s"});
	checkRefused({"--", "app"});
}

TEST_CASE("host options: a single dash or any text without two dashes is the app") {
	const host::Options read = accepted({"-x"});
	CHECK(read.file == "-x");
	const host::Options value = accepted({"--ask", "--usage"});
	CHECK(value.ask == "--usage");
	CHECK_FALSE(value.usage);
}

TEST_CASE("host options: --apps DIR is the Launcher's apps folder, absolute; else AffrescoUI in the home folder") {
	host::Options options;
	options.apps = "out/apps";
	CHECK(host::appsFolder(options) == std::filesystem::absolute("out/apps"));
	options.apps.clear();
	if(host::environmentHas("HOME") || host::environmentHas("USERPROFILE"))
		CHECK(host::appsFolder(options).filename() == "AffrescoUI");
	CHECK_FALSE(host::environmentHas("AFFRESCOUI_NO_SUCH_VARIABLE_IS_SET"));
}
