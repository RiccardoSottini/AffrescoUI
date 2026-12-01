/// @file
/// @brief Who wrote what (Machine.hpp): the sets of authors a value or a frame carries, made once each.

#include "machine/Machine.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace affresco::lisp {

const AuthorSet* Machine::authorSet(const std::string& author) {
	std::vector<std::uint32_t> members;
	if(!author.empty()) {
		const auto known = std::ranges::find(authorNames_, author);
		members.push_back(static_cast<std::uint32_t>(known - authorNames_.begin()));
		if(known == authorNames_.end()) authorNames_.push_back(author);
	}
	const auto found = authorIndex_.find(members);
	if(found != authorIndex_.end()) return found->second;
	const AuthorSet* made = &authorSets_.emplace_back(AuthorSet{members});
	authorIndex_.emplace(std::move(members), made);
	return made;
}

const AuthorSet* Machine::unite(const AuthorSet* first, const AuthorSet* second) {
	if(first == second || second == noAuthors_) return first;
	if(first == noAuthors_) return second;
	const auto known = authorUnions_.find({first, second});
	if(known != authorUnions_.end()) return known->second;
	std::vector<std::uint32_t> members;
	std::ranges::set_union(first->authors, second->authors, std::back_inserter(members));
	const AuthorSet* made = nullptr;
	if(const auto found = authorIndex_.find(members); found != authorIndex_.end()) {
		made = found->second;
	} else {
		made = &authorSets_.emplace_back(AuthorSet{members});
		authorIndex_.emplace(std::move(members), made);
	}
	authorUnions_.emplace(std::make_pair(first, second), made);
	return made;
}

std::vector<std::string> Machine::authorNames(const AuthorSet* authors) const {
	std::vector<std::string> names;
	if(!authors) return names;
	names.reserve(authors->authors.size());
	for(const std::uint32_t author : authors->authors) names.push_back(authorNames_[author]);
	std::ranges::sort(names);
	return names;
}

} // namespace affresco::lisp
