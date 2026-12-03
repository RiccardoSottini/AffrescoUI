#pragma once

/// @file
/// @brief The layout verify mode: after each incremental layout pass, the window's root (and each overlay) is laid out
/// again from scratch, and every difference is logged and counted (AFFRESCOUI_VERIFY_LAYOUT=1, or a test's switch).

#include <cstdint>

namespace affresco::detail {

/// @brief Whether the verify mode is on: AFFRESCOUI_VERIFY_LAYOUT=1 (read once, as the first layout runs), unless a
/// test switched it.
/// @return true if so.
[[nodiscard]] bool verifyingLayout() noexcept;

/// @brief Turns the verify mode on or off, for tests and fuzzing.
/// @param on Whether to check every pass.
void setVerifyLayout(bool on) noexcept;

/// @brief How many differences the verify mode found since the program started: each logged as
/// `layout check: <panel id or path>.<property>: incremental <a>, full <b>`.
/// @return The count.
[[nodiscard]] std::uint64_t layoutMismatches() noexcept;

} // namespace affresco::detail
