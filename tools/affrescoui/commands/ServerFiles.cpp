/// @file
/// Finding and reading an app's server (ServerFiles.hpp).

#include "ServerFiles.hpp"

#include "Cli.hpp"

#include <affresco/core/Sha256.hpp>

#include <string>

namespace affresco::cli {

std::filesystem::path serverOf(const std::filesystem::path& given) {
	try {
		return server::entryOf(given);
	} catch(const DocumentError& error) {
		throw FileProblem(error.what());
	}
}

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

} // namespace affresco::cli
