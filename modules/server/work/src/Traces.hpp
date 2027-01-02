#pragma once

/// @file
/// The trace a message carries, as W3C Trace Context.

#include <affresco/telemetry/TraceContext.hpp>

#include <optional>
#include <string>

namespace affresco::server {

/// Where a message stands in a trace. @param trace What it carries: a `traceparent`, or a trace's id alone, for which
/// the span that left it is made up from the id. @return It, or std::nullopt for neither.
[[nodiscard]] inline std::optional<telemetry::TraceContext> traceOf(const std::string& trace) {
	if(std::optional<telemetry::TraceContext> whole = telemetry::parseTraceparent(trace)) return whole;
	const std::optional<telemetry::TraceId> id = telemetry::parseTraceId(trace);
	if(!id) return std::nullopt;
	return telemetry::TraceContext{
	    .trace = *id, .span = {telemetry::mixed(id->words[0] ^ id->words[1]) | 1U}, .sampled = true};
}

} // namespace affresco::server
