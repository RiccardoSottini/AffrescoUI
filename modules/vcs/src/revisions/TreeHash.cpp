/// @file
/// @brief detail::TreeHash: a document's tree, worked out again from the sections that changed.

#include "revisions/TreeHash.hpp"

#include <algorithm>
#include <utility>

namespace affresco::vcs::detail {

std::string TreeHash::textOf(const std::string& key, const json& value, bool first) {
	std::string text = first ? std::string() : std::string(",");
	text += json(key).dump(); // escaped as dump() escapes an object's keys
	text += ':';
	text += value.dump();
	return text;
}

std::string TreeHash::fill(const json& document) {
	clear();
	if(!document.is_object()) {
		const std::string text = document.dump();
		serialized_ = hashed_ = text.size();
		return sha256::hex(text);
	}
	std::vector<Section> sections;
	sections.reserve(document.size());
	sha256::Hasher hasher;
	hasher.update("{");
	std::size_t length = 1;
	for(auto member = document.begin(); member != document.end(); ++member) {
		Section section{.key = member.key(), .text = textOf(member.key(), *member, sections.empty()), .before = hasher};
		hasher.update(section.text);
		length += section.text.size();
		sections.push_back(std::move(section));
	}
	hasher.update("}");
	serialized_ = hashed_ = length + 1;
	std::string tree = hasher.hex();
	if(length + 1 <= largestKept) {
		sections_ = std::move(sections);
		tree_ = tree;
		length_ = length + 1;
	}
	return tree;
}

std::optional<std::string> TreeHash::update(const std::string& parentTree, const json& document,
                                            std::span<const std::string> sections) {
	if(tree_.empty() || tree_ != parentTree || !document.is_object() || document.size() != sections_.size())
		return std::nullopt;
	std::vector<bool> changed(sections_.size(), false);
	std::size_t index = 0;
	for(auto member = document.begin(); member != document.end(); ++member, ++index)
		if(member.key() != sections_[index].key) return std::nullopt; // a key added, taken out or moved
	std::size_t first = sections_.size();
	for(const std::string& name : sections) {
		const auto found = std::ranges::find(sections_, name, &Section::key);
		if(found == sections_.end()) return std::nullopt;
		const auto at = static_cast<std::size_t>(found - sections_.begin());
		changed[at] = true;
		first = std::min(first, at);
	}
	if(first == sections_.size()) return std::nullopt;

	// Written out before anything kept changes, so a value that can't be written leaves it as it was
	std::vector<std::string> texts(sections_.size());
	serialized_ = 0;
	index = 0;
	for(auto member = document.begin(); member != document.end(); ++member, ++index)
		if(changed[index]) {
			texts[index] = textOf(member.key(), *member, index == 0);
			serialized_ += texts[index].size();
		}

	sha256::Hasher hasher = sections_[first].before;
	hashed_ = 1;
	for(index = first; index < sections_.size(); ++index) {
		Section& section = sections_[index];
		section.before = hasher;
		if(changed[index]) {
			length_ = length_ - section.text.size() + texts[index].size();
			section.text = std::move(texts[index]);
		}
		hasher.update(section.text);
		hashed_ += section.text.size();
	}
	hasher.update("}");
	std::string tree = hasher.hex();
	if(length_ > largestKept) { // grown past what is kept: the next commit writes it out in full
		sections_.clear();
		tree_.clear();
		length_ = 0;
	} else {
		tree_ = tree;
	}
	return tree;
}

void TreeHash::clear() noexcept {
	sections_.clear();
	tree_.clear();
	length_ = serialized_ = hashed_ = 0;
}

} // namespace affresco::vcs::detail
