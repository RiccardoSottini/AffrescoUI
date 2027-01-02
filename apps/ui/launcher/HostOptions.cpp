/// @file
/// affrescoui_launcher's command line (HostOptions.hpp): each option by its name, in a table, so that adding one
/// is a line, and the usage printed for one it doesn't know.

#include "HostOptions.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <system_error>
#include <vector>

namespace host {

namespace {

/// An option, and what it does to the options: a switch is given nullptr, an option that takes a value its
/// value.
struct Option {
	std::string_view name;                         ///< Its name, "--" included.
	void (*read)(Options&, const char*) = nullptr; ///< Reads it.
};

/// The switches: each is one argument.
constexpr std::array<Option, 3> switches = {{
    {"--auto-accept", [](Options& options, const char*) { options.mode = affresco::Mode::AcceptEdits; }},
    {"--usage", [](Options& options, const char*) { options.usage = true; }},
    {"--trust-unsigned-catalogue", [](Options& options, const char*) { options.trustUnsignedCatalogue = true; }},
}};

/// The options that take any value, --mode aside: each is two arguments.
constexpr std::array<Option, 13> valued = {{
    {"--socket", [](Options& options, const char* value) { options.socketDir = value; }},
    {"--data", [](Options& options, const char* value) { options.dataDir = value; }},
    {"--plugin", [](Options& options, const char* value) { options.plugins.emplace_back(value); }},
    {"--folder", [](Options& options, const char* value) { options.folder = value; }},
    {"--allow", [](Options& options, const char* value) { options.allowed.emplace_back(value); }},
    {"--ask", [](Options& options, const char* value) { options.ask = value; }},
    {"--apps", [](Options& options, const char* value) { options.apps = value; }},
    {"--grant", [](Options& options, const char* value) { options.grants.emplace_back(value); }},
    {"--permissions", [](Options& options, const char* value) { options.forget = value; }},
    {"--catalogue", [](Options& options, const char* value) { options.catalogue = value; }},
    {"--device-site", [](Options& options, const char* value) { options.deviceSite = value; }},
    {"--client", [](Options& options, const char* value) { options.client = value; }},
    {"--join", [](Options& options, const char* value) { options.join = value; }},
}};

/// The option of a table with a name.
/// @param table The table.
/// @param name The name.
/// @return It, or nullptr if the table has none of that name.
template <std::size_t count> const Option* optionNamed(const std::array<Option, count>& table, std::string_view name) {
	const auto found = std::ranges::find(table, name, &Option::name);
	return found == table.end() ? nullptr : &*found;
}

/// Reads an option that takes a value.
/// @param options Where it goes.
/// @param arg The option.
/// @param value Its value, or nullptr if it is the last argument.
/// @return 2, or 0 if it isn't one, has no value, or is --mode with a mode it doesn't know.
int readValued(Options& options, std::string_view arg, const char* value) {
	if(value == nullptr) return 0;
	if(arg == "--mode") {
		const std::optional<affresco::Mode> mode = affresco::modeFromString(value);
		if(mode) options.mode = mode;
		return mode ? 2 : 0;
	}
	const Option* option = optionNamed(valued, arg);
	if(option == nullptr) return 0;
	option->read(options, value);
	return 2;
}

/// Reads --nrepl and the port after it, if the next argument is one.
/// @param options Where they go.
/// @param value The argument after --nrepl, or nullptr if it is the last.
/// @return How many arguments it took: 2 with a port (0 to 65535), else 1.
int readEditor(Options& options, const char* value) {
	options.editor = true;
	const std::string_view digits = value != nullptr ? std::string_view(value) : std::string_view();
	unsigned port = 0;
	const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
	if(digits.empty() || error != std::errc() || end != digits.data() + digits.size() || port > 65535U) return 1;
	options.editorPort = static_cast<std::uint16_t>(port);
	return 2;
}

/// Reads one argument of the command line.
/// @param options Where it goes.
/// @param arg The argument.
/// @param value The one after it, or nullptr if it is the last.
/// @return How many arguments it took: 1, or 2 for an option with a value; 0 if it isn't one.
int readArgument(Options& options, std::string_view arg, const char* value) {
	if(const Option* option = optionNamed(switches, arg)) {
		option->read(options, nullptr);
		return 1;
	}
	if(arg == "--nrepl") return readEditor(options, value);
	if(!arg.starts_with("--")) {
		options.file = arg;
		return 1;
	}
	return readValued(options, arg, value); // every other option takes a value
}

} // namespace

std::optional<Options> parseArguments(int argc, const char* const* argv, std::ostream& errors) {
	Options options;
	const auto wrong = [&errors] {
		errors << "usage: affrescoui_launcher [file.screen.lisp] [--socket DIR] [--data DIR] "
		          "[--mode default|acceptEdits|plan] [--auto-accept] [--plugin changes.json] [--usage] "
		          "[--folder DIR] [--allow NAME[=PROGRAM ARG...]] [--ask TEXT] [--apps DIR] [--grant KEY] "
		          "[--nrepl [PORT]] [--catalogue DIR [--trust-unsigned-catalogue]] [--device-site DIR] "
		          "[--client NAME]\n"
		          "       affrescoui_launcher --permissions APP\n"
		          "       affrescoui_launcher --join LINK\n";
		return std::nullopt;
	};
	for(int i = 1; i < argc;) {
		const int taken = readArgument(options, argv[i], i + 1 < argc ? argv[i + 1] : nullptr);
		if(taken == 0) return wrong();
		i += taken;
	}
	if(!options.join.empty() && (!options.file.empty() || !options.forget.empty())) return wrong();
	return options;
}

bool environmentHas(const char* name) {
#ifdef _WIN32
	std::size_t length = 0; // the size its value needs, 0 if it is not set
	return getenv_s(&length, nullptr, 0, name) == 0 && length > 0;
#else
	return std::getenv(name) != nullptr;
#endif
}

std::filesystem::path appsFolder(const Options& options) {
	if(!options.apps.empty()) return std::filesystem::absolute(options.apps);
#ifdef _WIN32
	const char* variable = "USERPROFILE";
#else
	const char* variable = "HOME";
#endif
	if(!environmentHas(variable)) return {};
#ifdef _WIN32
	std::size_t length = 0;
	std::vector<char> home(32768);
	if(getenv_s(&length, home.data(), home.size(), variable) != 0 || length == 0) return {};
	return std::filesystem::path(home.data()) / "AffrescoUI";
#else
	return std::filesystem::path(std::getenv(variable)) / "AffrescoUI"; // NOLINT(concurrency-mt-unsafe): at launch
#endif
}

} // namespace host
