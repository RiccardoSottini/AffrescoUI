#pragma once

/// @file
/// A contract as an OpenAPI 3.2 document: the HTTP binding, described for other people's tools (README.md, RFC 0009
/// sections 6.1 and 18).

#include <affresco/contract/Contract.hpp>

#include <string>

namespace affresco::contract {

/// How the document is made.
struct OpenApiOptions {
	std::string path = "/api"; ///< Where the server serves its HTTP binding.
	bool minified = false;     ///< In as few characters as it takes; else laid out to be read.
};

/// Describes a contract over HTTP. @param contract The contract. @param path Where the binding is served.
/// @return The document. The same contract gives the same one.
[[nodiscard]] json openApiOf(const Contract& contract, const std::string& path = "/api");
/// The same as the text of its file. @param contract The contract. @param options How.
/// @return It.
[[nodiscard]] std::string writeOpenApi(const Contract& contract, const OpenApiOptions& options = {});

/// A type as a JSON Schema (2020-12). @param type The type, as a contract holds it. @param about What the value is for,
/// or "".
/// @return It.
[[nodiscard]] json schemaOf(const json& type, const std::string& about = "");
/// Arguments as the JSON Schema of the object that gives them. @param arguments The arguments. @return It.
[[nodiscard]] json schemaOf(const std::vector<Argument>& arguments);

} // namespace affresco::contract
