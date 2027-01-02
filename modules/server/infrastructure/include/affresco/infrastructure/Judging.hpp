#pragma once

/// @file
/// Whether a rule about measurements holds (RFC 0009 sections 12.6 and 14.4), for whoever can read the measurements.

#include "Infrastructure.hpp"

#include <functional>
#include <optional>
#include <string>

namespace affresco::infrastructure {

/// Reads a measurement now: a number, a share from 0 to 1, or milliseconds.
/// @param what `read` for one as a rule names it (`p99.placeOrder`), `waiting` or `oldest` for a queue.
/// @param name The measurement's name, or the queue's.
/// @return It; std::nullopt when there is nothing to read it from yet.
using Measuring = std::function<std::optional<double>(const std::string& what, const std::string& name)>;

/// Whether a rule holds. @param rule It, checked by the infrastructure it is of. @param measuring Reads what it names.
/// @return true if so; std::nullopt when what would decide it can't be read yet, which breaks no rule.
[[nodiscard]] std::optional<bool> holds(const Expectation& rule, const Measuring& measuring);

} // namespace affresco::infrastructure
