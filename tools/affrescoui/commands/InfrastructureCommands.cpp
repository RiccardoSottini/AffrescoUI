/// @file
/// `affrescoui map` and `affrescoui infrastructure plan`: where an app's server runs, as a picture, and what a change
/// of it would do (modules/server/infrastructure). Neither asks a provider anything.

#include "Cli.hpp"
#include "ServerFiles.hpp"

#include <affresco/infrastructure/Infrastructure.hpp>
#include <affresco/infrastructure/Map.hpp>
#include <affresco/infrastructure/Plan.hpp>
#include <affresco/infrastructure/Provided.hpp>

#include <array>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::cli {

namespace {

namespace fs = std::filesystem;

/// Reads where an app's server runs. @param app The app's folder, or its `app.lisp`. @param name The infrastructure's
/// name. @param program The server. @return It, checked. @throws std::exception With every error found.
infrastructure::Infrastructure whereOf(const fs::path& app, std::string_view name, const server::Program& program) {
	const fs::path folder = fs::is_directory(app) ? app : app.parent_path();
	const infrastructure::Found found = infrastructure::findInfrastructure(folder, name, program);
	return {found.source, program};
}

/// An app's server and where it runs, as files say them.
struct AppRunning {
	const server::Program program;              ///< The server.
	const infrastructure::Infrastructure where; ///< Where it runs.

	/// Reads both. @param app The app's folder, or its `app.lisp`. @param name The infrastructure's name.
	/// @throws std::exception If either is wrong, with every error found.
	AppRunning(const fs::path& app, std::string_view name)
	    : program(programOf(serverOf(app))), where(whereOf(app, name, program)) {}
	/// Reads the server of an app, and an infrastructure from a file of its own. @param app The app. @param file The
	/// file. @throws std::exception If either is wrong, with every error found.
	AppRunning(const fs::path& app, const fs::path& file)
	    : program(programOf(serverOf(app))), where(infrastructure::readInfrastructure(file), program) {}
};

/// Says an infrastructure's warnings on the error stream. @param where It.
void warn(const infrastructure::Infrastructure& where) {
	for(const auto& warning : where.warnings()) std::cerr << "warning: " << warning.text() << '\n';
}

/// `map`: where an app's server runs, as a Mermaid picture (commands/InfrastructureCommands.cpp).
/// @param args Its arguments.
/// @return Success once it is printed.
Exit runMap(std::span<const std::string_view> args) {
	const Arguments arguments(args, {}, {});
	if(arguments.positional().size() != 2) throw UsageError("expected an app and the name of an infrastructure");
	const AppRunning now(arguments.positional()[0], std::string_view(arguments.positional()[1]));
	warn(now.where);
	std::cout << infrastructure::mapOf(now.where, now.program);
	return Exit::Success;
}

} // namespace

Command mapCommand() {
	return {"map", "<app> <infrastructure>",
	        "Draw where an app's server runs, as a Mermaid diagram: its processes, its resources and who reaches which",
	        runMap};
}

namespace {

/// `infrastructure plan`: what an infrastructure, or a change of one, would make, change and take away; with `--write`,
/// the files its provider's tools apply (commands/InfrastructureCommands.cpp). It asks no provider.
/// @param args Its arguments.
/// @return Success once it is printed.
Exit runInfrastructure(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 2> valued = {"--before", "--write"};
	static constexpr std::array<std::string_view, 1> flags = {"--json"};
	const Arguments arguments(args, valued, flags);
	const std::vector<std::string>& said = arguments.positional();
	if(said.size() != 3 || said[0] != "plan")
		throw UsageError("expected plan, an app and the name of an infrastructure");
	const std::string_view name = said[2];
	const AppRunning now(said[1], name);
	warn(now.where);
	std::optional<AppRunning> was;
	if(const auto given = arguments.value("--before")) {
		if(given->ends_with(".infrastructure.lisp")) was.emplace(said[1], fs::path(*given)); // of the same server
		else was.emplace(*given, name);
	}
	std::optional<infrastructure::Revision> before;
	if(was) before.emplace(was->where, was->program);
	const infrastructure::Revision* const from = before ? &*before : nullptr;
	const infrastructure::Revision after{now.where, now.program};
	const infrastructure::Plan plan = infrastructure::planOf(from, after);
	if(const auto folder = arguments.value("--write")) {
		const auto files = infrastructure::filesOf(from, after);
		if(files.empty()) throw FileProblem(said[2] + " runs on this machine: there is nothing to write for it");
		fs::create_directories(*folder);
		for(const auto& [file, text] : files) {
			writeFile(fs::path(*folder) / file, text);
			std::cerr << "wrote " << (fs::path(*folder) / file).generic_string() << '\n';
		}
	}
	std::cout << (arguments.flag("--json") ? plan.toJson().dump() + "\n" : plan.text());
	return Exit::Success;
}

} // namespace

Command infrastructureCommand() {
	return {"infrastructure", "plan <app> <infrastructure> [--before APP|FILE] [--write FOLDER] [--json]",
	        "Say what an infrastructure would make, or a change of it since --before, the rights it gives and the "
	        "promises it keeps; --write writes the files its provider's own tools apply. It asks no provider",
	        runInfrastructure};
}

} // namespace affresco::cli
