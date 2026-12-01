#pragma once

/// @file
/// @brief Test-only hooks of storing a commit (vcs::Repository::store()): what it wrote out and hashed of the
/// document. Nothing in a document, a revision, a channel or MCP reaches them.

#include <cstddef>

namespace affresco::vcs::testing {

/// @brief What storing a commit wrote out (dump()) and hashed of its document's text, in bytes.
struct StoreCount {
	std::size_t serialized = 0; ///< Bytes of text written out.
	std::size_t hashed = 0;     ///< Bytes of text hashed for the tree.
};

/// @brief What the last commit stored on this thread wrote out and hashed of its document.
/// @return The count; both 0 for a commit of the live state only.
[[nodiscard]] StoreCount lastStore() noexcept;

} // namespace affresco::vcs::testing
