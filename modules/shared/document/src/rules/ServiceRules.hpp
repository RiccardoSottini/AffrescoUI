#pragma once

/// @file
/// What version control checks of the service steps a revision adds (RFC 0002): uses of declared services and
/// revisable methods only, and a line for the reviewer when one writes or runs.

#include "affresco/core/Json.hpp"
#include "affresco/core/Services.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// The service a terminal's program runs on when its node names none.
inline constexpr std::string_view defaultService = "terminal";

/// Refuses a revision that adds a use the screen doesn't allow: a computed or malformed name, a service or
/// connection the document doesn't declare, an operation its connection doesn't declare, or (when the services are
/// known) a method the service doesn't have or keeps from revisions.
/// @param before The document before the revision.
/// @param after The document after it.
/// @param services The screen's services, or nullptr if none are set.
/// @throws DocumentError If a use it adds isn't allowed.
void checkServiceUses(const json& before, const json& after, const services::Services* services);

/// One line for each use a revision adds, or whose "with" it changes, of a method or operation that writes or runs, for
/// the reviewer: for example "uses files.write (writes: writes a text file under the root)" or "uses api.saveProject
/// (write: PUT /projects/{id})". A method the services don't know counts as one. A `terminal` node counts as a use of
/// its service's "open"; and a use the screen has whose arguments name state the revision changes counts again ("...,
/// with state.command changed").
/// @param before The document before the revision.
/// @param after The document after it.
/// @param services The screen's services, or nullptr if none are set.
/// @return The lines, sorted.
[[nodiscard]] std::vector<std::string> serviceReviewLines(const json& before, const json& after,
                                                          const services::Services* services);

/// The reviewer's line for one use of a method or operation, as serviceReviewLines() words it: "uses files.write
/// (writes: ...)"; for one the screen can't describe, "uses x.y (a method the screen can't describe yet)".
/// @param document The document: its connections.
/// @param step "invoke", "request" or "subscribe".
/// @param name What it uses, written out: "service.method".
/// @param services The screen's services, or nullptr if none are set.
/// @return The line, or std::nullopt for a use that only reads.
[[nodiscard]] std::optional<std::string> serviceUseLine(const json& document, const std::string& step,
                                                        const std::string& name, const services::Services* services);

/// The uses of a document that write or run something, or that the host's services don't say.
/// @param document The document.
/// @param services The host's services, or nullptr.
/// @return They, sorted: `<step> <service>.<method>`, then a line with the arguments, if any; in a program, the text of
/// the definition instead.
[[nodiscard]] std::vector<std::string> changingUses(const json& document, const services::Services* services);

} // namespace affresco::format
