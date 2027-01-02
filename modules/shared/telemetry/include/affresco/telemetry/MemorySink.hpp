#pragma once

/// @file
/// telemetry::MemorySink: everything kept in memory, where a case can look at it.

#include "affresco/telemetry/Telemetry.hpp"
#include "affresco/telemetry/Trace.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string_view>
#include <vector>

namespace affresco::telemetry {

/// Keeps the last calls, lines and measurements in memory. Safe to use from any thread.
class MemorySink final : public Sink {
public:
	/// Keeps nothing yet. @param limit The most calls, and the most lines, it keeps; the oldest go first.
	explicit MemorySink(std::size_t limit = 10000) : limit_(limit) {}

	void record(const CallRecord& call) override;
	void line(const LogLine& line) override;
	void measured(const Snapshot& snapshot) override;
	void flush(std::int64_t /*unixNanos*/) override {}

	/// The calls it keeps. @return Them, in the order they ended.
	[[nodiscard]] std::vector<CallText> calls() const;
	/// The calls of one trace. @param trace Its id. @return Them, in the order they ended.
	[[nodiscard]] std::vector<CallText> trace(std::string_view trace) const;
	/// The lines it keeps. @return Them, in the order they left.
	[[nodiscard]] std::vector<LogLine> lines() const;
	/// Every program's last measurements. @return Them, by commit.
	[[nodiscard]] std::vector<Snapshot> measurements() const;
	/// How many times something ran, in the calls it keeps: what a case's `:calls` expects.
	/// @param kind As what: Kind::connection for a call to another system.
	/// @param name Its name, with its owner's: "payments.charge".
	/// @return The number of spans.
	[[nodiscard]] std::size_t ran(Kind kind, std::string_view name) const;
	/// Forgets everything.
	void clear();

private:
	std::size_t limit_;                  ///< See the constructor.
	mutable std::mutex mutex_;           ///< Guards the members below.
	std::deque<CallText> calls_;         ///< See calls().
	std::deque<LogLine> lines_;          ///< See lines().
	std::vector<Snapshot> measurements_; ///< See measurements().
};

} // namespace affresco::telemetry
