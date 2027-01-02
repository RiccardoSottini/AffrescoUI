/// @file
/// `affrescoui contract`: what an app's server offers a role, derived from its program (modules/server/contract):
/// printed, kept as files beside the app, or those files checked to be what the program gives now.

#include "Cli.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/contract/OpenApi.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/server/Program.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::cli {

namespace {

constexpr std::string_view contractEnding = ".contract.lisp"; ///< What a contract's file ends with.
constexpr std::string_view openApiEnding = ".openapi.json";   ///< What its OpenAPI document ends with.

/// The server of an app. @param given The app's folder, its `app.lisp`, or the server's own entry file.
/// @return The entry file.
/// @throws FileProblem If the app says it has none.
std::filesystem::path serverOf(const std::filesystem::path& given) {
	if(given.filename().string().ends_with(".server.lisp")) return given;
	const std::filesystem::path file =
	    std::filesystem::is_directory(given) ? notation::namedDocument(given, "app") : given;
	const json app = notation::readDocument(readFile(file), file);
	const json server = app.is_object() ? app.value("server", json()) : json();
	if(!server.is_string()) throw FileProblem(file.string() + ": the app has no :server");
	return file.parent_path() / server.get<std::string>();
}

/// The folder an app's contracts are kept in. @param given As for serverOf(). @param server The server's entry file.
/// @return It: `contract`, in the app's folder.
std::filesystem::path folderOf(const std::filesystem::path& given, const std::filesystem::path& server) {
	if(std::filesystem::is_directory(given)) return given / "contract";
	const bool alone = given == server;
	return (alone ? given.parent_path().parent_path() : given.parent_path()) / "contract";
}

/// Reads a server, named by what its files hold. @param entry Its entry file. @return It.
/// @throws FileProblem With every error found.
server::Program programOf(const std::filesystem::path& entry) {
	try {
		const json source = server::readServer(entry);
		return server::Program(source, sha256::hex(source["program"].dump()).substr(0, 8));
	} catch(const server::ProgramError& error) {
		std::string all;
		for(const server::Finding& finding : error.findings())
			if(finding.error) all += (all.empty() ? "" : "\n") + entry.parent_path().string() + "/" + finding.text();
		throw FileProblem(all);
	}
}

/// The files of an app's contracts.
class Files {
public:
	/// Starts. @param program The server. @param folder Where they are.
	/// @param path Where the server serves its HTTP binding.
	Files(const server::Program& program, std::filesystem::path folder, std::string path)
	    : program_(program), folder_(std::move(folder)), path_(std::move(path)) {}

	/// Writes a role's files that say something else than the program does now. @param role The role.
	/// @param openApi Whether its OpenAPI document is one of them; one that is there already always is.
	void write(const std::string& role, bool openApi) {
		std::filesystem::create_directories(folder_);
		for(const std::string_view ending : {contractEnding, openApiEnding}) {
			const std::filesystem::path file = folder_ / (role + std::string(ending));
			if(ending == openApiEnding && !openApi && !std::filesystem::exists(file)) continue;
			if(current(file, role)) continue;
			writeFile(file, textOf(contract::contractOf(program_, role), ending));
			std::cout << "wrote " << file.generic_string() << '\n';
		}
	}
	/// Checks every file there is, and that some roles have one. @param roles The roles. @return How many are not what
	/// the program gives now, each said on a line.
	std::size_t check(const std::vector<std::string>& roles) {
		std::size_t wrong = 0;
		std::vector<std::filesystem::path> files;
		if(std::filesystem::is_directory(folder_))
			for(const auto& entry : std::filesystem::directory_iterator(folder_)) files.push_back(entry.path());
		for(const std::string& role : roles)
			if(const std::filesystem::path file = folder_ / (role + std::string(contractEnding));
			   !std::ranges::contains(files, file))
				files.push_back(file);
		std::ranges::sort(files);
		for(const std::filesystem::path& file : files) {
			const std::string name = file.filename().string();
			const std::string_view ending = name.ends_with(contractEnding)  ? contractEnding
			                                : name.ends_with(openApiEnding) ? openApiEnding
			                                                                : std::string_view();
			if(ending.empty()) continue;
			if(current(file, name.substr(0, name.size() - ending.size()))) continue;
			std::cout << file.generic_string()
			          << ": not what the server offers now: run `affrescoui contract --write`\n";
			++wrong;
		}
		return wrong;
	}

private:
	/// A contract as a file of a kind. @param contract It. @param ending The kind. @return The text.
	[[nodiscard]] std::string textOf(const contract::Contract& contract, std::string_view ending) const {
		return ending == contractEnding ? contract::write(contract)
		                                : contract::writeOpenApi(contract, {.path = path_, .minified = false});
	}
	/// Whether a file says what the program does, whatever commit it names: a change that offers a role nothing else
	/// leaves its files as they are. @param file The file. @param role Whose. @return Whether it does.
	[[nodiscard]] bool current(const std::filesystem::path& file, const std::string& role) const {
		if(!std::filesystem::exists(file) || !program_.roles().contains(role)) return false;
		std::string text = readFile(file);
		std::erase(text, '\r'); // a checkout on Windows may end its lines with one
		contract::Contract now = contract::contractOf(program_, role);
		try {
			if(file.string().ends_with(contractEnding)) {
				now.commit = contract::read(text).commit;
				return text == textOf(now, contractEnding);
			}
			now.commit = parseUntrusted(text).at("info").at("version").get<std::string>();
			return text == textOf(now, openApiEnding);
		} catch(const std::exception&) { // it isn't one at all
			return false;
		}
	}

	const server::Program& program_; ///< The server.
	std::filesystem::path folder_;   ///< Where they are.
	std::string path_;               ///< Where the server serves its HTTP binding.
};

} // namespace

Exit contractCommand(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 1> valued = {"--role"};
	static constexpr std::array<std::string_view, 4> flags = {"--openapi", "--minified", "--write", "--check"};
	const Arguments arguments(args, valued, flags);
	const std::optional<std::string> role = arguments.value("--role");
	const bool write = arguments.flag("--write");
	const bool check = arguments.flag("--check");
	if(write && check) throw UsageError("expected --write or --check, not both");
	if(!role && !write && !check) throw UsageError("expected --role ROLE, whose contract to print");
	const std::filesystem::path given = arguments.file();
	const std::filesystem::path entry = serverOf(given);
	const server::Program program = programOf(entry);
	if(role && !program.roles().contains(*role)) (void)contract::contractOf(program, *role); // says which there are
	const std::string path = program.server().options.value(json::json_pointer("/serve/http"), "/api");
	Files files(program, folderOf(given, entry), path);
	if(write || check) {
		std::vector<std::string> roles;
		if(role) roles.push_back(*role);
		else if(write)
			for(const auto& [name, one] : program.roles()) roles.push_back(name);
		if(check) return files.check(roles) == 0 ? Exit::Success : Exit::Problems;
		for(const std::string& name : roles) files.write(name, arguments.flag("--openapi"));
		return Exit::Success;
	}
	const contract::Contract made = contract::contractOf(program, *role);
	if(arguments.flag("--openapi"))
		std::cout << contract::writeOpenApi(made, {.path = path, .minified = arguments.flag("--minified")});
	else std::cout << contract::write(made);
	return Exit::Success;
}

} // namespace affresco::cli
