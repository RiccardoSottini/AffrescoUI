/// @file
/// Checking and indexing a program's names.

#include "affresco/telemetry/Vocabulary.hpp"

#include <algorithm>
#include <utility>

namespace affresco::telemetry {

namespace {

/// Reports names telemetry can't take. @param message What is wrong. @throws DocumentError Always.
[[noreturn]] void refuse(const std::string& message) { throw DocumentError("telemetry: " + message); }

/// Checks a name. @param text The name. @param what What it names, for the error. @throws DocumentError If it isn't
/// one.
void checkName(std::string_view text, const std::string& what) {
	if(text.empty()) refuse(what + " has no name");
	if(text.size() > Vocabulary::maxNameBytes) refuse(what + ": a name is too long");
	const auto wrong = [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '"' || c == '\x7f'; };
	if(std::ranges::any_of(text, wrong)) refuse(what + ": a name holds a space, a quote or a control character");
}

/// A sentence on one line, no longer than telemetry carries. @param sentence It. @return It, made so.
std::string oneLine(std::string sentence) {
	for(char& c : sentence)
		if(static_cast<unsigned char>(c) < ' ') c = ' ';
	if(sentence.size() <= Vocabulary::maxSentenceBytes) return sentence;
	std::size_t end = Vocabulary::maxSentenceBytes;
	while(end > 0 && (static_cast<unsigned char>(sentence[end]) & 0xc0u) == 0x80u) --end; // never inside a character
	sentence.resize(end);
	return sentence;
}

} // namespace

Vocabulary::Vocabulary(ProgramNames names) : names_(std::move(names)) {
	if(names_.definitions.size() > maxDefinitions) refuse("too many definitions");
	if(names_.roles.size() > maxRoles) refuse("too many roles");
	checkName(names_.server, "the server");
	checkName(names_.commit, "the commit");
	for(const std::string& role : names_.roles) checkName(role, "a role");
	private_.insert(names_.privateFields.begin(), names_.privateFields.end());
	for(std::uint32_t at = 0; at < names_.definitions.size(); ++at) index(at);
	refusers_.reserve(names_.definitions.size());
	for(const Named& named : names_.definitions) refusers_.push_back(resolve(named));
}

void Vocabulary::index(std::uint32_t at) {
	Named& named = names_.definitions[at];
	checkName(named.name, "a definition");
	if(!named.owner.empty()) checkName(named.owner, named.name);
	named.sentence = oneLine(std::move(named.sentence));
	std::string name = named.owner.empty() ? named.name : named.owner + "." + named.name;
	if(!places_.emplace(std::pair(named.sort, name), at).second) refuse(name + " is given twice");
	qualified_.push_back(std::move(name));
}

std::vector<Definition> Vocabulary::resolve(const Named& named) const {
	std::vector<Definition> found;
	found.reserve(named.refusedBy.size());
	for(const std::string& name : named.refusedBy) {
		Definition refuser = find(Sort::rule, name);
		if(!refuser) refuser = find(Sort::middleware, name);
		if(!refuser) refuse(named.name + ": no rule or middleware is called " + name);
		if(std::ranges::find(found, refuser) == found.end()) found.push_back(refuser);
	}
	return found;
}

Definition Vocabulary::find(Sort sort, std::string_view name, std::string_view owner) const {
	std::string qualified(owner);
	if(!owner.empty()) qualified += '.';
	qualified += name;
	const auto found = places_.find(std::pair(sort, std::move(qualified)));
	return found == places_.end() ? Definition() : Definition(found->second);
}

Role Vocabulary::role(std::string_view name) const {
	const auto found = std::ranges::find(names_.roles, name);
	if(found == names_.roles.end()) return {};
	return Role(static_cast<std::uint16_t>(found - names_.roles.begin() + 1));
}

const Named* Vocabulary::named(Definition definition) const noexcept {
	return definition.at_ < names_.definitions.size() ? &names_.definitions[definition.at_] : nullptr;
}

std::string_view Vocabulary::name(Definition definition) const noexcept {
	return definition.at_ < qualified_.size() ? std::string_view(qualified_[definition.at_]) : std::string_view();
}

std::string_view Vocabulary::name(Role role) const noexcept {
	return role && role.place() <= names_.roles.size() ? std::string_view(names_.roles[role.place() - 1])
	                                                   : std::string_view();
}

const std::vector<Definition>& Vocabulary::refusers(Definition definition) const noexcept {
	static const std::vector<Definition> nobody;
	return definition.at_ < refusers_.size() ? refusers_[definition.at_] : nobody;
}

std::vector<Definition> Vocabulary::definitions() const {
	std::vector<Definition> all;
	all.reserve(names_.definitions.size());
	for(std::uint32_t at = 0; at < names_.definitions.size(); ++at) all.push_back(Definition(at));
	return all;
}

} // namespace affresco::telemetry
