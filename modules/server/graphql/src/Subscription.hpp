#pragma once

/// @file
/// A subscription as an event stream: a watch of the server, told whole each time it changes.

#include "Way.hpp"
#include "affresco/graphql/Execution.hpp"

#include <affresco/api/Api.hpp>
#include <affresco/http/Answer.hpp>

#include <memory>

namespace affresco::graphql {

/// Opens a subscription.
/// @param way The way to the server. @param caller Who asks. @param execution The subscription.
/// @return The stream, or why it is refused.
[[nodiscard]] http::Answer subscribed(const std::shared_ptr<const Way>& way, const api::Caller& caller,
                                      const std::shared_ptr<Execution>& execution);

/// An answer given once, to a caller that takes nothing but an event stream. @param response It. @return The stream.
[[nodiscard]] http::Answer toldOnce(const Response& response);

} // namespace affresco::graphql
