#pragma once

/// @file
/// Counts what callers use, and hands it to the ledger now and then: answering a question never waits for each count to
/// be written.

#include "affresco/graphql/Operations.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <tuple>

namespace affresco::graphql {

/// Counts uses. Thread-safe.
class Uses {
public:
	/// Starts. @param ledger Where they are kept.
	explicit Uses(std::shared_ptr<Ledger> ledger) : ledger_(std::move(ledger)) {}
	~Uses();
	Uses(const Uses&) = delete;
	Uses& operator=(const Uses&) = delete;
	Uses(Uses&&) = delete;
	Uses& operator=(Uses&&) = delete;

	/// Counts an operation. @param parts What it uses. @param role The role it was asked as. @param caller Who asked.
	/// @param now The time, in ms since 1970.
	void count(const std::set<std::string>& parts, const std::string& role, const std::string& caller,
	           std::int64_t now);
	/// Hands what was counted to the ledger. One that fails is logged, and what was counted is lost.
	void write();

private:
	/// How long counts may wait, in ms.
	static constexpr std::int64_t longest = 10'000;
	/// How many may wait.
	static constexpr std::size_t most = 5'000;

	std::shared_ptr<Ledger> ledger_; ///< Where they are kept.
	std::mutex mutex_;               ///< Guards the rest.
	/// The counts: by part, day, role and caller.
	std::map<std::tuple<std::string, std::int64_t, std::string, std::string>, std::uint64_t> waiting_;
	std::int64_t since_ = 0;     ///< When the first of them came.
	std::int64_t forgotten_ = 0; ///< The day old uses were last forgotten.
};

} // namespace affresco::graphql
