#pragma once

/// @file
/// What the bridge tells an agent of the host's replies: what became of a change, the screen's facts, why something was
/// refused, and the plan of undoing a revision.

#include <affresco/core/Json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace affresco::mcp {

/// What a tool answers: a text, or content blocks, and whether it failed.
struct Answer {
	json content;        ///< A text, or a list of the protocol's content blocks.
	bool failed = false; ///< Whether it says why the tool failed.
};

/// Makes the answer of a host that refused a read: its error, else its message.
/// @param reply The host's reply.
/// @return The answer.
[[nodiscard]] Answer hostFailure(const json& reply);
/// Says what became of a change: applied, proposed for review, or rejected with what to do about it.
/// @param reply The host's reply.
/// @return The answer.
[[nodiscard]] Answer describe(const json& reply);
/// Writes the error of a refused revision, then what the rule it names means if it is a permission denial, or how to
/// see the plan if it is an undo refused on a conflict.
/// @param error The host's error.
/// @return It.
[[nodiscard]] std::string explainDenial(const std::string& error);
/// Gives what a read says of the screen besides its document: revision, head, your author name, whether you can review,
/// the mode, the grants and the open proposals.
/// @param reply The host's "document" reply.
/// @return The facts.
[[nodiscard]] json screenInfo(const json& reply);
/// Gives the document as version control keeps it: a program's source, or any other document as it is.
/// @param reply The host's "document" reply.
/// @return The document.
[[nodiscard]] const json& sourceOf(const json& reply);
/// Writes a scenarios report as a few lines: the totals, then one line per failure.
/// @param report The report `affrescoui test --json` prints.
/// @param shown The document they played on.
/// @return The lines.
[[nodiscard]] std::string scenariosReport(const json& report, const std::string& shown);

/// Says why the arguments of revert_revision break its schema.
/// @param arguments The call's arguments.
/// @return The error, or nothing.
[[nodiscard]] std::optional<std::string> undoArgumentsError(const json& arguments);
/// Makes the message that undoes a revision, or plans it, with each choice given and no other.
/// @param kind "revert" or "undoPlan".
/// @param arguments The call's arguments, already checked.
/// @param author The connection's author name, for a revert.
/// @return The message.
[[nodiscard]] json undoMessage(std::string_view kind, const json& arguments, const std::string& author);
/// Cuts a plan to what decides the next call, and of the commit to undo only its number, short id and message.
/// @param plan The host's plan.
/// @return The summary.
[[nodiscard]] json planSummary(const json& plan);

} // namespace affresco::mcp
