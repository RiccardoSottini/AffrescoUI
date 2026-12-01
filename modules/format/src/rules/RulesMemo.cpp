/// @file
/// @brief What a format::Rules remembers of the documents it judged last (RulesMemo.hpp).

#include "RulesMemo.hpp"

#include "Limits.hpp"

#include <string_view>

namespace affresco::format {

namespace {

/// @brief Steps an iterator past a "state" member.
/// @param it The iterator.
/// @param end Its document's end.
/// @return It, on a member that isn't "state" or at the end.
json::const_iterator pastState(json::const_iterator it, const json::const_iterator& end) {
	while(it != end && it.key() == "state") ++it;
	return it;
}

} // namespace

bool sameButState(const json& a, const json& b) {
	if(!a.is_object() || !b.is_object()) return false;
	auto i = pastState(a.begin(), a.end());
	auto j = pastState(b.begin(), b.end());
	for(; i != a.end() && j != b.end(); i = pastState(++i, a.end()), j = pastState(++j, b.end()))
		if(i.key() != j.key() || *i != *j) return false;
	return i == a.end() && j == b.end();
}

json withoutState(const json& document) {
	json copy = json::object();
	for(const auto& [key, value] : document.items())
		if(key != "state") copy[key] = value;
	return copy;
}

namespace detail {

RulesMemos::RulesMemos() : memo_(std::make_unique<RulesMemo>()) {}

RulesMemos::~RulesMemos() = default;

RulesMemos::RulesMemos(const RulesMemos& /*other*/) : memo_(std::make_unique<RulesMemo>()) {}

// NOLINTNEXTLINE(cppcoreguidelines-noexcept-move-operations,performance-noexcept-move-constructor): see the declaration
RulesMemos::RulesMemos(RulesMemos&& /*other*/) : memo_(std::make_unique<RulesMemo>()) {}

RulesMemos& RulesMemos::operator=(const RulesMemos& other) {
	if(this != &other) {
		memo_ = std::make_unique<RulesMemo>();
		++generation_;
	}
	return *this;
}

// NOLINTNEXTLINE(cppcoreguidelines-noexcept-move-operations,performance-noexcept-move-constructor): see the declaration
RulesMemos& RulesMemos::operator=(RulesMemos&& other) { return *this = static_cast<const RulesMemos&>(other); }

void RulesMemo::holdLocked(const json& about, std::uint64_t now) {
	if(generation == now && sameButState(document, about)) return;
	generation = now;
	document = withoutState(about);
	stateOnlyPasses = stateOnlyControls = valid = validHasState = false;
	validState = nullptr;
}

bool RulesMemo::knowsStateOnlyPasses(const json& after, bool scanControls, std::uint64_t now) {
	const std::scoped_lock lock(mutex);
	return generation == now && stateOnlyPasses && (stateOnlyControls || !scanControls) &&
	       sameButState(document, after);
}

void RulesMemo::rememberStateOnlyPasses(const json& after, bool scanControls, std::uint64_t now) {
	const std::scoped_lock lock(mutex);
	holdLocked(after, now);
	stateOnlyPasses = true;
	stateOnlyControls = stateOnlyControls || scanControls;
}

bool RulesMemo::knowsValid(const json& candidate, std::uint64_t now) {
	const std::scoped_lock lock(mutex);
	if(generation != now || !valid || !sameButState(document, candidate)) return false;
	const auto state = candidate.find("state");
	return state == candidate.end() ? !validHasState : validHasState && *state == validState;
}

void RulesMemo::rememberValid(const json& candidate, std::uint64_t now) {
	const std::scoped_lock lock(mutex);
	if(generation != now || !sameButState(document, candidate)) return; // not the document a state change was judged of
	const auto state = candidate.find("state");
	valid = true;
	validHasState = state != candidate.end();
	validState = validHasState ? *state : json();
}

std::size_t RulesMemo::heldBytes() {
	const std::scoped_lock lock(mutex);
	return approximateBytes(document) + approximateBytes(validState);
}

} // namespace detail

} // namespace affresco::format
