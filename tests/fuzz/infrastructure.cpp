/// @file
/// Fuzzes where a server runs (modules/server/infrastructure): a document an agent may have written, and a repository's
/// index.
///
/// The bytes take the place of a definition of three infrastructures of a small server, and are read as an index. A
/// document is refused with DocumentError only, or everything made of it can be written; no provider's tool finds in
/// what it is given an expression that came with the document.

#include "Fuzz.hpp"
#include "GitIndex.hpp"

#include <affresco/infrastructure/Infrastructure.hpp>
#include <affresco/infrastructure/Judging.hpp>
#include <affresco/infrastructure/Map.hpp>
#include <affresco/infrastructure/Plan.hpp>
#include <affresco/infrastructure/Provided.hpp>
#include <affresco/server/Program.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using affresco::json;
using affresco::fuzz::broken;
namespace infrastructure = affresco::infrastructure;
namespace server = affresco::server;

namespace {

/// A small server: a store, a queue whose order matters, files and a secret. @return It.
const server::Program& program() {
	static const server::Program made(
	    {{"format", server::serverFormat}, {"version", 1}, {"program", json::parse(R"json({
		"index.server.lisp": {"small": "(defserver small \"A small server.\" :serve {:live \"/live\"})"},
		"resources.lisp": {
			"main": "(defresource main \"The records.\" :is store)",
			"calls": "(defresource calls \"Calls to make.\" :is queue :orderBy table)",
			"photos": "(defresource photos \"Pictures.\" :is files)",
			"key": "(defsecret key \"A key.\")"}})json")}},
	    "c1");
	return made;
}

/// Three infrastructures of it: this machine, a container and a provider's. The definition that goes last is the
/// input's.
constexpr std::array<std::string_view, 3> documents = {
    R"json({"at": "(definfrastructure at \"Here.\" :secrets (file \".secrets.lisp\"))",
		"main": "(defresource main \"One file.\" :is (sqlite \"small.sqlite\"))",
		"calls": "(defresource calls \"A table.\" :is (table :in main))",
		"photos": "(defresource photos \"A folder.\" :is (folder \"photos\"))",
		"local": "(defentry local \"This machine.\" :listen \"127.0.0.1:7420\")"})json",
    R"json({"at": "(definfrastructure at \"A container.\" :secrets (files \"/run/secrets\"))",
		"main": "(defresource main \"One file.\" :is (sqlite \"/data/small.sqlite\"))",
		"calls": "(defresource calls \"A table.\" :is (table :in main))",
		"photos": "(defresource photos \"A folder.\" :is (folder \"/data/photos\"))",
		"local": "(defentry local \"The proxy's.\" :listen \"0.0.0.0:7420\" :behind proxy)"})json",
    R"json({"at": "(definfrastructure at \"A provider.\" :provider aws :regions [eu-south-1] :secrets (store :product secrets-manager))",
		"main": "(defresource main \"A database.\" :is (postgres))",
		"calls": "(defresource calls \"A queue.\" :is (sqs :fifo true))",
		"photos": "(defresource photos \"A bucket.\" :is (s3))",
		"local": "(defentry local \"Everyone.\" :balancer (http) :host \"small.example\" :tls managed)"})json"};

/// Reads a document with the input in it, and makes everything that is made of one. @param base Which of them.
/// @param text The input.
void document(std::size_t base, std::string_view text) {
	json definitions = json::parse(documents.at(base));
	definitions["input"] = std::string(text);
	const json source = {{"format", "affrescoui-infrastructure"},
	                     {"version", 1},
	                     {"program", {{"at.infrastructure.lisp", definitions}}}};
	try {
		const infrastructure::Infrastructure made(source, program());
		(void)infrastructure::mapOf(made, program());
		const infrastructure::Revision revision{made, program()};
		const infrastructure::Plan plan = infrastructure::planOf(nullptr, revision);
		(void)plan.text();
		(void)plan.toJson().dump();
		if(!infrastructure::planOf(&revision, revision).steps.empty()) broken("no change changes something");
		for(const auto& [name, file] : infrastructure::filesOf(nullptr, revision))
			if(name.ends_with(".json") && !json::accept(file)) broken("a provider's file isn't JSON");
		if(text.contains("${") || text.contains("%{"))
			for(const auto& [name, file] : infrastructure::filesOf(nullptr, revision))
				if(file.contains("${file(") || file.contains("${path.")) broken("a text became an expression");
		for(const auto& [name, rule] : made.expectations()) // judged with everything known, and with nothing
			for(const std::optional<double> known : {std::optional(2.0), std::optional<double>()})
				(void)infrastructure::holds(rule, [&](const std::string&, const std::string&) { return known; });
		(void)infrastructure::provide(made, program(), {.app = "/nowhere", .file = {}, .data = {}, .process = ""});
	} catch(const affresco::DocumentError&) { // refused, by name
		return;
	}
}

} // namespace

/// Reads the bytes as a definition, and as a repository's index. @param bytes They; the first picks a document.
/// @param size How many. @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view text = affresco::fuzz::text(bytes + 1, size - 1);
	for(const std::size_t hash : {std::size_t{20}, std::size_t{32}})
		if(const auto paths = infrastructure::pathsOfIndex(text, hash))
			for(const std::string& path : *paths)
				if(path.empty()) broken("an index lists a file with no name");
	document(bytes[0] % documents.size(), text);
	return 0;
}
