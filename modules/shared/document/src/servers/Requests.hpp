#pragma once

/// @file
/// The operations a document asks its connections for: its `request` steps, and its program's calls of `request`.

#include "affresco/core/Json.hpp"

#include <optional>
#include <string>
#include <vector>

namespace affresco::format {

/// One `request` of a document.
struct RequestUse {
	std::string name; ///< What it asks for: "connection.operation".
	std::optional<json>
	    with;       ///< Its arguments, or std::nullopt if the text doesn't say; a value the app works out is "{{}}".
	std::string at; ///< Where it is, for errors: a place of the document, or a definition of the program.
	bool read = false; ///< Whether what it answers is used: it has an `onDone` or an `into`, or the text doesn't say.
};

/// Every `request` of a document whose operation is written out.
/// @param document The built document.
/// @return They, in its order.
[[nodiscard]] std::vector<RequestUse> requestsIn(const json& document);

} // namespace affresco::format
