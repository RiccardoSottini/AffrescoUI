#pragma once

/// @file
/// An infrastructure as a picture, derived from its document and its server, so it is never out of date (RFC 0009
/// section 12.8).

#include <affresco/infrastructure/Infrastructure.hpp>

#include <string>

namespace affresco::infrastructure {

/// Draws an infrastructure as a Mermaid flowchart: who comes in, the processes and what each runs, the resources each
/// reaches and the product each one is, and the other systems that are called.
/// @param infrastructure The infrastructure.
/// @param program The server it is of.
/// @return The diagram's text, the same for the same two.
[[nodiscard]] std::string mapOf(const Infrastructure& infrastructure, const server::Program& program);

} // namespace affresco::infrastructure
