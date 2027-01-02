/// @file
/// Counts what callers use (Uses.hpp).

#include "Uses.hpp"

#include <affresco/core/Log.hpp>

#include <exception>
#include <utility>
#include <vector>

namespace affresco::graphql {

namespace {

constexpr std::int64_t dayMs = 86'400'000; ///< A day.

} // namespace

Uses::~Uses() {
	try {
		write();
	} catch(const std::exception& error) {
		log(LogLevel::Warning, error.what());
	}
}

void Uses::count(const std::set<std::string>& parts, const std::string& role, const std::string& caller,
                 std::int64_t now) {
	const std::int64_t today = now / dayMs;
	bool forgets = false;
	bool full = false;
	{
		const std::scoped_lock lock(mutex_);
		if(waiting_.empty()) since_ = now;
		for(const std::string& part : parts) ++waiting_[{part, today, role, caller}];
		full = waiting_.size() >= most || now - since_ >= longest;
		forgets = std::exchange(forgotten_, today) != today;
	}
	if(full) write();
	if(!forgets) return;
	try {
		ledger_->forget(today - daysOfUses);
	} catch(const std::exception& error) {
		log(LogLevel::Warning, std::string("graphql: old uses weren't forgotten: ") + error.what());
	}
}

void Uses::write() {
	std::vector<Use> uses;
	{
		const std::scoped_lock lock(mutex_);
		for(auto& [key, count] : std::exchange(waiting_, {})) {
			const auto& [part, day, role, caller] = key;
			uses.push_back({.part = part, .role = role, .caller = caller, .day = day, .count = count});
		}
	}
	if(uses.empty()) return;
	try {
		ledger_->add(uses);
	} catch(const std::exception& error) {
		log(LogLevel::Warning, std::string("graphql: who uses what wasn't written: ") + error.what());
	}
}

} // namespace affresco::graphql
