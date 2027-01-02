/// @file
/// What the bridge tells an agent of the host's replies (Replies.hpp).

#include "bridge/Replies.hpp"

#include "bridge/Text.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::mcp {

namespace {

/// What a denial means, from words of the rule it names (VERSION_CONTROL.md): permissions, budgets, data rules, roles
/// and leases.
constexpr std::array<std::pair<std::string_view, std::string_view>, 5> denials{{
    {"over the budget", "the screen's permissions limit how many nodes you add, remove and change in one revision; "
                        "split the change into smaller revisions"},
    {"data rule", "the screen's data rules limit the paths you may read and write; change only the paths they allow"},
    {"holds a lease", "another author is working on that part of the screen; wait for its lease to end or change "
                      "another part"},
    {"(rule \"", "a deny rule of the screen's permissions covers what you changed; leave that part as it is"},
    {"revisions can't change", "that section is a capability of the app, which no revision changes"},
}};

/// The choices "revert" and "undoPlan" both take, in the order they are sent.
constexpr std::array<const char*, 4> undoChoices{"drop", "keep", "then", "head"};

/// Gives the first of two members that says something.
/// @param reply The reply.
/// @param first The member to look at first.
/// @param second The other one, given even if it says nothing.
/// @return It.
const json& either(const json& reply, std::string_view first, std::string_view second) {
	const json& found = member(reply, first);
	return truthy(found) ? found : member(reply, second);
}

/// Copies the members a list names, null where one is missing.
/// @param from An object.
/// @param keys The members.
/// @return The object.
template <std::size_t Count> json chosen(const json& from, const std::array<const char*, Count>& keys) {
	json out = json::object();
	for(const char* key : keys) out[key] = member(from, key);
	return out;
}

/// Tells whether a drop or keep choice is a list of conflict paths, or "all".
/// @param value The choice.
/// @return Whether it is.
bool isPaths(const json& value) {
	return value == "all" ||
	       (value.is_array() && std::ranges::all_of(value, [](const json& path) { return path.is_string(); }));
}

} // namespace

Answer hostFailure(const json& reply) {
	return {.content = "error: " + plain(either(reply, "error", "message")), .failed = true};
}

std::string explainDenial(const std::string& error) {
	if(error.contains("revert: conflict:")) // after the host's "AffrescoUI screen: "
		return error + ". Call revert_revision with dry_run=true to see what was built on it.";
	if(!error.contains("permission denied")) return error;
	for(const auto& [marker, meaning] : denials)
		if(error.contains(marker)) return error + ". The rule that matched: " + std::string(meaning) + ".";
	return error;
}

Answer describe(const json& reply) {
	const std::string kind = textMember(reply, "type");
	const std::string commit = textMember(reply, "commit").substr(0, 7);
	if(kind == "applied")
		return {.content = "applied: the screen is now at revision " + plain(member(reply, "revision")) + " (commit " +
		                   commit + ")",
		        .failed = false};
	if(kind == "proposed") {
		const std::string number = plain(member(reply, "proposal"));
		return {.content = "proposed as proposal " + number + " (head " + commit +
		                   "): a reviewer decides (the person, on its card in the app's chat). It is not applied yet; "
		                   "get_events will report the decision. Pass proposal=" +
		                   number + " to submit_revision to add to it.",
		        .failed = false};
	}
	return {.content = "rejected, nothing changed: " + explainDenial(plain(member(reply, "error"))), .failed = true};
}

json screenInfo(const json& reply) {
	json grants = json::array();
	const json& givenGrants = member(reply, "grants");
	if(givenGrants.is_array())
		for(const json& grant : givenGrants) grants.push_back(member(grant, "rule"));
	json proposals = json::array();
	const json& givenProposals = member(reply, "proposals");
	if(givenProposals.is_array())
		for(const json& proposal : givenProposals)
			proposals.push_back(chosen(proposal, std::array{"id", "author", "message", "touches", "changes"}));
	return {{"revision", member(reply, "revision")}, {"head", member(member(reply, "head"), "short")},
	        {"you", member(reply, "you")}, {"canReview", member(reply, "canReview")}, {"mode", member(reply, "mode")},
	        {"grants", std::move(grants)}, {"proposals", std::move(proposals)}};
}

const json& sourceOf(const json& reply) {
	static const json empty = json::object();
	if(const json& source = member(reply, "source"); source.is_object()) return source;
	const json& document = member(reply, "document");
	return truthy(document) ? document : empty;
}

std::string scenariosReport(const json& report, const std::string& shown) {
	std::string lines = plain(member(report, "file")) + " on " + shown + ": " + plain(member(report, "passed")) +
	                    " passed, " + plain(member(report, "failed")) + " failed";
	const json& failures = member(report, "failures");
	if(!failures.is_array()) return lines;
	for(const json& failure : failures) {
		const json& step = member(failure, "step");
		lines += "\nFAILED " + plain(member(failure, "scenario")) + (truthy(step) ? ", step " + plain(step) : "") +
		         ": " + plain(member(failure, "problem"));
	}
	return lines;
}

std::optional<std::string> undoArgumentsError(const json& arguments) {
	const json& revision = member(arguments, "revision");
	if(!revision.is_number_integer() && !revision.is_string())
		return "error: revision: expected a revision number or a commit id";
	for(const char* key : {"drop", "keep"})
		if(arguments.contains(key) && !isPaths(arguments[key]))
			return "error: " + std::string(key) + ": expected a list of conflict paths or \"all\"";
	if(const json& then = member(arguments, "then");
	   arguments.contains("then") &&
	   (!then.is_array() || !std::ranges::all_of(then, [](const json& operation) { return operation.is_object(); })))
		return "error: then: expected a JSON Patch, a list of operations";
	for(const char* key : {"head", "message"})
		if(arguments.contains(key) && !arguments[key].is_string())
			return "error: " + std::string(key) + ": expected text";
	if(arguments.contains("dry_run") && !arguments["dry_run"].is_boolean())
		return "error: dry_run: expected true or false";
	return std::nullopt;
}

json undoMessage(std::string_view kind, const json& arguments, const std::string& author) {
	json message = {{"type", kind}, {"revision", member(arguments, "revision")}};
	const bool revert = kind == "revert";
	if(revert) message["author"] = author;
	for(const char* key : undoChoices)
		if(arguments.contains(key)) message[key] = arguments[key];
	if(revert && arguments.contains("message")) message["message"] = arguments["message"];
	return message;
}

json planSummary(const json& plan) {
	if(!plan.is_object()) return plan;
	json summary = json::object();
	if(const json& commit = member(plan, "of"); commit.is_object()) {
		json& of = summary["of"] = json::object();
		for(const char* key : {"number", "short", "message"})
			if(commit.contains(key)) of[key] = commit[key];
	}
	// The rest (the lines of the change, its impact, the open proposals) stays with the host. A count of more is said
	// only when there are more
	for(const char* key : {"outcome", "blocked", "head", "later", "laterMore", "conflicts", "conflictsMore", "state",
	                       "warnings"})
		if(plan.contains(key) && (!std::string_view(key).ends_with("More") || truthy(plan[key])))
			summary[key] = plan[key];
	return summary;
}

} // namespace affresco::mcp
