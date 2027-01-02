/// @file
/// `affrescoui contract`: what an app's server offers a role, derived from its program (modules/server/contract):
/// printed, kept as files beside the app, or those files checked to be what the program gives now.

#include "Cli.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/contract/OpenApi.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/graphql/Schema.hpp>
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
constexpr std::string_view graphqlEnding = ".schema.graphql"; ///< What its GraphQL schema ends with.
/// Every ending of a role's files.
constexpr std::array<std::string_view, 3> endings = {contractEnding, openApiEnding, graphqlEnding};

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
	/// @param wanted The endings of those to write; what is there already always is.
	void write(const std::string& role, const std::vector<std::string_view>& wanted) {
		std::filesystem::create_directories(folder_);
		for(const std::string_view ending : endings) {
			const std::filesystem::path file = folder_ / (role + std::string(ending));
			if(!std::ranges::contains(wanted, ending) && !std::filesystem::exists(file)) continue;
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
			std::string_view ending;
			for(const std::string_view one : endings)
				if(name.ends_with(one)) ending = one;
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
		if(ending == contractEnding) return contract::write(contract);
		if(ending == graphqlEnding) return graphql::write(graphql::schemaOf(contract));
		return contract::writeOpenApi(contract, {.path = path_, .minified = false});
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
			if(file.string().ends_with(graphqlEnding)) return text == textOf(now, graphqlEnding); // it names none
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

/// What the command line asks, once it makes sense.
struct Asked {
	std::optional<std::string> role{}; ///< Whose contract, or every role's.
	bool write = false;                ///< Write the files.
	bool check = false;                ///< Check them.
	bool openApi = false;              ///< The OpenAPI document, too or instead.
	bool asGraphql = false;            ///< The GraphQL schema, too or instead.
};

/// Reads what is asked. @param arguments The command line. @return It.
/// @throws UsageError If it contradicts itself, or says too little.
Asked askedBy(const Arguments& arguments) {
	const Asked asked{.role = arguments.value("--role"),
	                  .write = arguments.flag("--write"),
	                  .check = arguments.flag("--check"),
	                  .openApi = arguments.flag("--openapi"),
	                  .asGraphql = arguments.flag("--graphql")};
	if(asked.write && asked.check) throw UsageError("expected --write or --check, not both");
	if(asked.openApi && asked.asGraphql && !asked.write) throw UsageError("expected --openapi or --graphql, not both");
	if(!asked.role && !asked.write && !asked.check) throw UsageError("expected --role ROLE, whose contract to print");
	return asked;
}

/// Writes or checks an app's files. @param files They. @param program The server. @param asked What is asked.
/// @return The exit code.
Exit keep(Files& files, const server::Program& program, const Asked& asked) {
	std::vector<std::string> roles;
	if(asked.role) roles.push_back(*asked.role);
	else if(asked.write)
		for(const auto& [name, one] : program.roles()) roles.push_back(name);
	if(asked.check) return files.check(roles) == 0 ? Exit::Success : Exit::Problems;
	std::vector<std::string_view> wanted = {contractEnding};
	if(asked.openApi) wanted.push_back(openApiEnding);
	if(asked.asGraphql) wanted.push_back(graphqlEnding);
	for(const std::string& name : roles) files.write(name, wanted);
	return Exit::Success;
}

} // namespace

Exit contractCommand(std::span<const std::string_view> args) {
	static constexpr std::array<std::string_view, 1> valued = {"--role"};
	static constexpr std::array<std::string_view, 5> flags = {"--openapi", "--graphql", "--minified", "--write",
	                                                          "--check"};
	const Arguments arguments(args, valued, flags);
	const Asked asked = askedBy(arguments);
	const std::filesystem::path given = arguments.file();
	const std::filesystem::path entry = serverOf(given);
	const server::Program program = programOf(entry);
	if(asked.role && !program.roles().contains(*asked.role))
		(void)contract::contractOf(program, *asked.role); // says which there are
	const std::string path = program.server().options.value(json::json_pointer("/serve/http"), "/api");
	Files files(program, folderOf(given, entry), path);
	if(asked.write || asked.check) return keep(files, program, asked);
	const contract::Contract made = contract::contractOf(program, asked.role.value_or(""));
	if(asked.openApi)
		std::cout << contract::writeOpenApi(made, {.path = path, .minified = arguments.flag("--minified")});
	else if(asked.asGraphql) std::cout << graphql::write(graphql::schemaOf(made));
	else std::cout << contract::write(made);
	return Exit::Success;
}

} // namespace affresco::cli
