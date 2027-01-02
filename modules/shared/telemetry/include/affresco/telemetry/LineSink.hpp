#pragma once

/// @file
/// telemetry::LineSink: log lines as one JSON object each, on standard output or wherever it is told.

#include "affresco/telemetry/Telemetry.hpp"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string_view>

namespace affresco::telemetry {

/// Writes each log line as one JSON object on a line of its own. Traces and measurements aren't lines: they go to
/// other sinks.
class LineSink final : public Sink {
public:
	/// Writes text that ends with a line break. Called by one thread at a time.
	using Write = std::function<void(std::string_view text)>;

	/// Writes to standard output, each line at once.
	LineSink();
	/// Writes somewhere else. @param write Where.
	explicit LineSink(Write write);

	void record(const CallRecord& /*call*/) override {}
	void line(const LogLine& line) override;
	void measured(const Snapshot& /*snapshot*/) override {}
	void flush(std::int64_t /*unixNanos*/) override {}

private:
	std::mutex mutex_; ///< One line at a time.
	Write write_;      ///< Where lines go.
};

} // namespace affresco::telemetry
