/// @file
/// What a container of a server runs (Command.hpp).

#include "Command.hpp"

#include <algorithm>
#include <cstddef>
#include <set>
#include <string>
#include <utility>

namespace affresco::infrastructure {

namespace {

/// The folders an infrastructure names outside the app's. @param infrastructure It. @return They, none in another.
std::set<std::string> foldersOutside(const Infrastructure& infrastructure) {
	std::set<std::string> folders;
	const auto add = [&folders](std::string path, bool isFile) {
		if(!path.starts_with('/')) return;
		if(isFile) path.erase(std::max<std::size_t>(path.rfind('/'), 1));
		folders.insert(std::move(path));
	};
	const json secrets = infrastructure.document().value("secrets", json());
	if(secrets.is_object()) add(secrets.value("value", ""), secrets.value("type", "") == "file");
	for(const Resource& resource : infrastructure.resources())
		if(resource.kind == "store" || resource.kind == "files")
			add(resource.is.value("value", ""), resource.kind == "store");
	std::erase_if(folders, [all = folders](const std::string& one) {
		return std::ranges::any_of(all, [&one](const std::string& other) { return one.starts_with(other + "/"); });
	});
	return folders;
}

} // namespace

json commandOf(const Infrastructure& infrastructure, const Process& process) {
	json command = {"serve", "/app", "--infrastructure", infrastructure.name(), "--process", process.name};
	for(const std::string& folder : foldersOutside(infrastructure)) {
		command.push_back("--outside");
		command.push_back(folder);
	}
	if(!process.bindings.empty()) command.push_back("--allow-remote"); // its port is published, or a balancer's
	return command;
}

} // namespace affresco::infrastructure
