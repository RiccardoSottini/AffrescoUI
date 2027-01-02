#pragma once

/// @file
/// telemetry::OtlpSink: traces, measurements and log lines sent as OTLP over HTTP, in its JSON form, through a function
/// that is handed in.

#include "affresco/telemetry/Telemetry.hpp"

#include <affresco/core/Json.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace affresco::telemetry {

/// More about the server, as the infrastructure gives it: for example "deployment.environment.name".
using ResourceNames = std::vector<std::pair<std::string, std::string>>;

/// Calls as an OTLP trace request. @param calls The calls. @param resource More about the server.
/// @return An `ExportTraceServiceRequest`, as JSON.
[[nodiscard]] json otlpTraces(std::span<const CallRecord> calls, const ResourceNames& resource = {});
/// A program's measurements as an OTLP metrics request. Counters and histograms count from when it began to be served.
/// @param snapshot The measurements. @param resource More about the server.
/// @return An `ExportMetricsServiceRequest`, as JSON.
[[nodiscard]] json otlpMetrics(const Snapshot& snapshot, const ResourceNames& resource = {});
/// Log lines as an OTLP logs request. @param server The server's name. @param lines The lines.
/// @param resource More about the server.
/// @return An `ExportLogsServiceRequest`, as JSON.
[[nodiscard]] json otlpLogs(const std::string& server, std::span<const LogLine> lines,
                            const ResourceNames& resource = {});

/// Sends telemetry to a collector.
///
/// flush() sends, on the thread that calls it. When a collector can't take a request now, nothing more is sent until a
/// wait is over: longer after each failure, or the one it asked for. A request is given up on after a number of tries.
class OtlpSink final : public Sink {
public:
	/// A request to make: a POST of `application/json`.
	struct Request {
		std::string path; ///< "/v1/traces", "/v1/metrics" or "/v1/logs", after the collector's address.
		std::string body; ///< The JSON text.
	};
	/// What came back.
	struct Answer {
		int status = 0;                                 ///< The HTTP status; 0 when nothing answered.
		std::optional<std::chrono::seconds> retryAfter; ///< The `Retry-After` header, in seconds.
	};
	/// Makes a request and waits for its answer, within a time limit of its own.
	using Send = std::function<Answer(const Request& request)>;
	/// Bounds of what waits.
	struct Bounds {
		std::size_t waiting = 4096;            ///< The most calls, and the most lines, waiting for a flush.
		std::size_t batch = 256;               ///< The most calls, or lines, in one request.
		std::size_t requests = 64;             ///< The most requests waiting for another try.
		int tries = 5;                         ///< How many times a request is made at most.
		std::chrono::seconds firstWait{1};     ///< The wait after a first failure; each one doubles it.
		std::chrono::seconds longestWait{120}; ///< The longest wait, whoever asks for it.
	};
	/// What was sent and what was lost.
	struct Counts {
		std::uint64_t sent = 0;    ///< Requests a collector took.
		std::uint64_t lost = 0;    ///< Calls and lines lost because too many waited.
		std::uint64_t refused = 0; ///< Requests given up on: refused, tried too often, or too many waiting.
	};

	/// Sends through a function. @param server The server's name. @param send The function.
	/// @param resource More about the server. @param bounds How much waits, and for how long.
	OtlpSink(std::string server, Send send, ResourceNames resource, Bounds bounds);
	/// Sends through a function, within the default bounds. @param server The server's name. @param send The function.
	OtlpSink(std::string server, Send send) : OtlpSink(std::move(server), std::move(send), {}, Bounds()) {}

	void record(const CallRecord& call) override;
	void line(const LogLine& line) override;
	void measured(const Snapshot& snapshot) override;
	/// Makes the requests that wait, unless the collector is being left alone. @param unixNanos The time now.
	void flush(std::int64_t unixNanos) override;
	/// What was sent and lost so far. @return The counts.
	[[nodiscard]] Counts counts() const;

private:
	/// A request that waits.
	struct Waiting {
		Request request;    ///< It.
		std::string series; ///< For measurements, their commit: newer ones take their place. Else empty.
		int tries = 0;      ///< How many times it was made.
	};
	/// Turns what waits into requests, the oldest first.
	void prepare();
	/// Has a request wait. @param path Its path. @param body Its body. @param series See Waiting::series.
	void add(std::string path, const json& body, std::string series = {});
	/// Makes the first request, and drops it once it is over: taken, or given up on. @param unixNanos The time now.
	void makeFirst(std::int64_t unixNanos);

	std::string server_;                           ///< The server's name.
	Send send_;                                    ///< Makes requests.
	ResourceNames resource_;                       ///< See the constructor.
	Bounds bounds_;                                ///< See the constructor.
	std::mutex flushing_;                          ///< One flush at a time; guards the three members below.
	std::deque<Waiting> requests_;                 ///< Requests waiting.
	int failures_ = 0;                             ///< How many requests in a row the collector couldn't take.
	std::int64_t resumeNanos_ = 0;                 ///< When to send again.
	mutable std::mutex mutex_;                     ///< Guards the members below.
	std::vector<CallRecord> calls_;                ///< Calls waiting for a flush.
	std::vector<LogLine> lines_;                   ///< Lines waiting for a flush.
	std::map<std::string, Snapshot> measurements_; ///< The last measurements of each commit, waiting for a flush.
	Counts counts_;                                ///< See counts().
};

} // namespace affresco::telemetry
