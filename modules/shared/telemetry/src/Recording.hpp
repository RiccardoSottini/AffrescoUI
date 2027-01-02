#pragma once

/// @file
/// The memory one call is recorded in, used again by later calls.

#include "affresco/telemetry/Telemetry.hpp"

namespace affresco::telemetry {

/// A call's record and what it takes to end it.
struct Recording {
	Telemetry* telemetry = nullptr;            ///< Where it goes when it ends.
	std::shared_ptr<Program> program;          ///< The program that serves it.
	CallRecord record;                         ///< What is recorded; its memory is kept between calls.
	std::vector<LogLine> lines;                ///< The lines held, without how the call ended.
	std::int64_t steadyNanos = 0;              ///< When it began, on the clock that never goes back.
	std::uint32_t open = SpanRecord::noParent; ///< The innermost open span.
	bool preview = false;                      ///< Whether nothing of it is counted or leaves.
	bool finished = false;                     ///< Whether it ended.

	/// How long ago it began. @return Nanoseconds; 0 when the clock it was handed throws.
	[[nodiscard]] std::int64_t elapsed() const noexcept {
		try {
			return telemetry->clock().steadyNanos() - steadyNanos;
		} catch(...) {
			return 0;
		}
	}
};

} // namespace affresco::telemetry
