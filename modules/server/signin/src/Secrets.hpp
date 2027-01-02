#pragma once

/// @file
/// The secrets that are given to people and devices, and the one answer for those that aren't known.

#include <affresco/server/Answer.hpp>

#include <string>

namespace affresco::signin {

/// A new secret of about 160 random bits, in letters and digits that can be read out and typed.
/// @return It.
[[nodiscard]] std::string newSecret();
/// The refusal of whoever isn't let in. It says nothing of what was wrong. @return It.
[[nodiscard]] server::Refusal stranger();

} // namespace affresco::signin
