/// @file
/// vcs::Repository: following another repository, the app's home on another device: revisions made here go there, and
/// main moves by the versions that landed there.

#include "affresco/vcs/Repository.hpp"
#include "Sha256.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::vcs {

void Repository::follow(Forward forward, json authors) {
	forward_ = std::move(forward);
	followedAuthors_ = std::move(authors);
}

std::optional<std::string> Repository::commitFollowed(const json& revision, json authors) {
	json before = std::exchange(followedAuthors_, std::move(authors)); // the observer reads them as the program loads
	following_ = true;
	std::optional<std::string> refused;
	try {
		refused = commit(revision);
	} catch(...) {
		following_ = false;
		followedAuthors_ = std::move(before);
		throw;
	}
	following_ = false;
	if(refused) followedAuthors_ = std::move(before);
	return refused;
}

std::string Repository::keepBytes(std::string bytes) {
	std::string id = detail::sha256(bytes);
	blobs_.emplace(id, std::make_shared<const std::string>(std::move(bytes)));
	return id;
}

bool Repository::hasBytes(std::string_view sha256) const { return blobs_.contains(std::string(sha256)); }

} // namespace affresco::vcs
