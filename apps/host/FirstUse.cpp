/// @file
/// host::FirstUse: what an app declares and the person has not decided, asked as it is first used.

#include "FirstUse.hpp"

#include <affresco/net/Url.hpp>

#include <algorithm>
#include <utility>

namespace host {

using affresco::format::AppCapability;

bool pageGives(const AppCapability& capability) noexcept { return capability.kind == AppCapability::Kind::Network; }

FirstUse::FirstUse(const affresco::format::AppManifest& app, const Decisions& decisions) {
	for(const AppCapability& capability : app.capabilities)
		if(pageGives(capability) && !decisions.contains(capability.key())) servers_.push_back(capability);
}

std::optional<AppCapability> FirstUse::wanted(std::string_view url) {
	if(asking_) return std::nullopt;
	const auto found = std::ranges::find_if(servers_, [url](const AppCapability& capability) {
		affresco::net::OriginAllowlist only;
		return !only.allow(capability.name) && !only.check(url); // each gives what is wrong, or nothing
	});
	if(found == servers_.end()) return std::nullopt;
	asking_ = found->key();
	return *found;
}

void FirstUse::answered() {
	if(const std::optional<std::string> asked = std::exchange(asking_, std::nullopt))
		std::erase_if(servers_, [&](const AppCapability& capability) { return capability.key() == *asked; });
}

} // namespace host
