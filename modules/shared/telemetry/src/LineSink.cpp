/// @file
/// Writing log lines.

#include "affresco/telemetry/LineSink.hpp"

#include <cstdio>
#include <string>
#include <utility>

namespace affresco::telemetry {

LineSink::LineSink()
    : LineSink([](std::string_view text) {
	      (void)std::fwrite(text.data(), 1, text.size(), stdout);
	      (void)std::fflush(stdout);
      }) {}

LineSink::LineSink(Write write) : write_(std::move(write)) {}

void LineSink::line(const LogLine& line) {
	const std::string text = oneLineText(toJson(line)) + '\n';
	const std::scoped_lock lock(mutex_);
	write_(text);
}

} // namespace affresco::telemetry
