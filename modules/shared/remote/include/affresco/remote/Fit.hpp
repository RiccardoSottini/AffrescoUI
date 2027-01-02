#pragma once

/// @file
/// Whether what a client asks of a server still fits once the server gives another contract than the client was written
/// for: name by name, with a sentence for what doesn't.

#include "affresco/core/Json.hpp"
#include "affresco/remote/Contract.hpp"

#include <optional>
#include <string>

namespace affresco::remote {

/// Two contracts of a server, seen by a client that was written for the first.
///
/// A name fits if what the client gives is still taken, and what it reads is still given in the same form. More than
/// before always fits. Each answer is a sentence for a person, or std::nullopt for what fits; a name that the first
/// contract doesn't have either is judged by the second alone. It holds both by reference.
class Fit {
public:
	/// Compares.
	/// @param was The contract the client was written for; outlives this object.
	/// @param is The one the server gives; outlives this object.
	Fit(const Contract& was, const Contract& is) : was_(was), is_(is) {}

	/// Whether a query fits.
	/// @param name Its name.
	/// @param with The arguments it is given, or null; a text that holds `{{` is a value worked out later.
	/// @param pull What is asked of its answer, or null for all of it.
	/// @return Why it doesn't, or std::nullopt.
	[[nodiscard]] std::optional<std::string> query(const std::string& name, const json& with, const json& pull) const;
	/// Whether a command fits.
	/// @param name Its name.
	/// @param with The arguments it is given; std::nullopt if they aren't known, and any of them may be.
	/// @param read Whether the client reads what it answers.
	/// @return Why it doesn't, or std::nullopt.
	[[nodiscard]] std::optional<std::string> command(const std::string& name, const std::optional<json>& with,
	                                                 bool read) const;
	/// Whether a topic fits. @param name Its name. @return Why it doesn't, or std::nullopt.
	[[nodiscard]] std::optional<std::string> topic(const std::string& name) const;

private:
	const Contract& was_; ///< See the constructor.
	const Contract& is_;  ///< See the constructor.
};

} // namespace affresco::remote
