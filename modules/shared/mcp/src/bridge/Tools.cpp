/// @file
/// The tools of the bridge to a running app that ask the host (Tools.hpp).

#include "bridge/Tools.hpp"

#include "bridge/AppCommands.hpp"
#include "bridge/PointedAt.hpp"
#include "bridge/Text.hpp"

#include <affresco/mcp/ScreenQueries.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <initializer_list>
#include <limits>
#include <utility>

namespace affresco::mcp {

namespace {

/// Makes a message of some of a call's arguments, those it gives.
/// @param type The message's type.
/// @param arguments The call's arguments.
/// @param keys The arguments it takes.
/// @return The message.
json messageOf(const char* type, const json& arguments, std::initializer_list<const char*> keys) {
	json message = {{"type", type}};
	for(const char* key : keys)
		if(arguments.contains(key)) message[key] = arguments[key];
	return message;
}

/// Gives an argument, or what stands for one that isn't given.
/// @param call The call.
/// @param key The argument.
/// @param otherwise What stands for it.
/// @return It.
json argument(const Request& call, const char* key, const json& otherwise) {
	const json& arguments = call.arguments();
	return arguments.contains(key) ? arguments[key] : otherwise;
}

/// Makes the answer of a text.
/// @param text The text.
/// @return The answer.
Answer said(std::string text) { return {.content = std::move(text), .failed = false}; }

/// Reads a whole number a call gives.
/// @param value The argument.
/// @param otherwise What stands for one that isn't a number.
/// @param least The least it may be.
/// @param most The most it may be.
/// @return It, within the two.
int wholeWithin(const json& value, int otherwise, int least, int most) {
	if(!value.is_number()) return otherwise;
	return static_cast<int>(std::clamp(value.get<double>(), static_cast<double>(least), static_cast<double>(most)));
}

/// The wait_for_request tool: the next request no call has given out yet, waiting for one up to a timeout. One asked
/// from inside the app is told the agent has it, unless the channel told it already.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer waitForRequest(Workbench& bench, const Request& call) {
	bench.link.ensure(); // so requests can arrive at all
	const int seconds = wholeWithin(member(call.arguments(), "timeout_seconds"), 120, 1, 600);
	call.onCancel([&bench] { bench.requests.wake(); });
	const std::optional<json> request =
	    bench.requests.next(std::chrono::seconds(seconds), [&call] { return call.cancelled(); });
	if(!request) return said(spacedJson({{"request", nullptr}, {"note", "nothing yet: call again"}}));
	if(!bench.listening()) bench.working(*request);
	return said(spacedJson(*request));
}

/// The reply tool: the agent's answer to a request, shown where it was asked. One with done=false is a progress note:
/// the request stays open for the answer that follows.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer reply(Workbench& bench, const Request& call) {
	const std::string id = plain(argument(call, "request_id", ""));
	const bool done = member(call.arguments(), "done") != false;
	const bool app = bench.requests.fromApp(id);
	bench.link.send({{"type", "reply"}, {"request", id}, {"text", plain(argument(call, "text", ""))}, {"done", done}});
	if(done) bench.requests.forget(id);
	return said(app ? "sent to the app" : "sent to the client");
}

/// The answer_repair tool: the repaired change set, proposed for review in answer to a repair request.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer answerRepair(Workbench& bench, const Request& call) {
	const std::string id = plain(argument(call, "request_id", ""));
	const json answer =
	    bench.ask({{"type", "repair"},
		           {"request", id},
		           {"revision",
		            {{"message", argument(call, "message", "")}, {"patch", argument(call, "patch", json::array())}}}});
	bench.requests.forget(id);
	if(textMember(answer, "type") == "proposed") return describe(answer);
	const json& message = member(answer, "message");
	return {.content = "refused, nothing changed: " + plain(truthy(message) ? message : member(answer, "error")),
	        .failed = true};
}

/// The submit_revision tool: a change, authored by this connection, applied or proposed as the rules say. With
/// notation "lisp", the change is the Lisp text in `revision`, which the host reads into the same JSON first.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer submitRevision(Workbench& bench, const Request& call) {
	json fields = call.arguments();
	if(member(fields, "notation") == "lisp") {
		const json read =
		    bench.ask({{"type", "convert"}, {"notation", "lisp"}, {"text", plain(argument(call, "revision", ""))}});
		if(textMember(read, "type") != "converted") return hostFailure(read);
		fields = member(read, "value");
		if(!fields.is_object())
			return {.content = "error: revision: expected an object, e.g. {:set {:\"#title/text\" Hello}}",
			        .failed = true};
	}
	json revision = {{"type", "revision"}, {"author", bench.author()}, {"message", argument(call, "message", "")}};
	for(const char* key : {"patch", "set", "add", "remove", "move", "parent", "proposal", "assets", "run"})
		if(fields.contains(key)) revision[key] = fields[key];
	return describe(bench.ask(std::move(revision)));
}

/// The restore_revision tool: main brought back to a revision.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer restoreRevision(Workbench& bench, const Request& call) {
	return describe(bench.ask(
	    {{"type", "restore"}, {"author", bench.author()}, {"revision", member(call.arguments(), "revision")}}));
}

/// The revert_revision tool: with dry_run, the plan of undoing one revision (nothing changes); else the undo, with the
/// choices given. Arguments that break the tool's schema are refused before the host is asked.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer revertRevision(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	if(const std::optional<std::string> error = undoArgumentsError(arguments))
		return {.content = *error, .failed = true};
	const std::string author = bench.author();
	if(member(arguments, "dry_run") != true) return describe(bench.ask(undoMessage("revert", arguments, author)));
	const json plan = bench.ask(undoMessage("undoPlan", arguments, author));
	if(textMember(plan, "type") != "undoPlan") return hostFailure(plan);
	return said(compact(planSummary(member(plan, "plan"))));
}

/// The render_screen tool: a picture of main, or of an open proposal applied, perhaps with a drawing's ink over it, and
/// a caption.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer renderScreen(Workbench& bench, const Request& call) {
	const json asked = messageOf("render", call.arguments(), {"proposal", "scale", "width", "form", "sketch"});
	const json picture = bench.ask(asked);
	if(textMember(picture, "type") != "image") return hostFailure(picture);
	const json& proposal = member(picture, "proposal");
	std::string caption = proposal.is_null() ? "main" : "proposal " + plain(proposal) + " applied to main";
	caption += " at revision " + plain(member(picture, "revision")) + ": " + plain(member(picture, "width")) + "x" +
	           plain(member(picture, "height")) + " pixels, scale " + plain(member(picture, "scale"));
	for(const char* key : {"form", "width"})
		if(const json& value = member(asked, key); !value.is_null())
			caption += ", " + std::string(key) + " " + plain(value);
	if(!member(asked, "sketch").is_null()) caption += ", with the person's drawing over it";
	return {.content = json::array({pictureBlock(member(picture, "data")), textBlock(caption)}), .failed = false};
}

/// The get_evidence tool: a proposal's evidence, both pictures, then the rest as compact JSON.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer getEvidence(Workbench& bench, const Request& call) {
	const json answer = bench.ask(messageOf("getEvidence", call.arguments(), {"proposal", "scale"}));
	if(textMember(answer, "type") != "evidence") return hostFailure(answer);
	const json& evidence = member(answer, "evidence");
	json blocks = json::array();
	for(const char* side : {"before", "after"}) {
		const json& picture = member(evidence, side);
		blocks.push_back(textBlock(std::string(side) + ": " + plain(member(picture, "width")) + "x" +
		                           plain(member(picture, "height")) + " pixels"));
		blocks.push_back(pictureBlock(member(picture, "data")));
	}
	json facts = {{"proposal", member(answer, "proposal")}, {"revision", member(answer, "revision")}};
	for(const char* key : {"region", "behaviour", "scenarios", "texts"}) facts[key] = member(evidence, key);
	blocks.push_back(textBlock(compact(facts)));
	return {.content = std::move(blocks), .failed = false};
}

/// The get_blame tool: the commit on main that last changed a node or a value.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer getBlame(Workbench& bench, const Request& call) {
	const json answer = bench.ask({{"type", "blame"}, {"target", argument(call, "target", "")}});
	if(textMember(answer, "type") != "blame") return hostFailure(answer);
	const json& commit = member(answer, "commit");
	json shown = json::object();
	for(const char* key : {"number", "short", "author", "committer", "message", "time"})
		if(commit.is_object() && commit.contains(key)) shown[key] = commit[key];
	return said(compact(shown));
}

/// The get_catalog tool: what the screen's format and the app offer.
/// @param bench What the tools share.
/// @return The answer.
Answer getCatalog(Workbench& bench, const Request& /*call*/) {
	return said(compact(member(bench.ask({{"type", "getCatalog"}}), "catalog")));
}

/// The get_models tool: the data layer's models and how many records each collection holds, never a record.
/// @param bench What the tools share.
/// @return The answer.
Answer getModels(Workbench& bench, const Request& /*call*/) {
	const json answer = bench.ask({{"type", "getCatalog"}});
	const json& data = member(member(answer, "catalog"), "data");
	return said(truthy(data) ? compact(data) : R"({"collections":{},"queries":[]})");
}

/// The find_nodes tool: the nodes of the running document that match, one outline line each.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer searchNodes(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	const json answer = bench.ask({{"type", "getDocument"}});
	const json& document = member(answer, "document");
	const int limit = wholeWithin(member(arguments, "limit"), 20, 1, std::numeric_limits<int>::max());
	std::string found =
	    findNodes(document.is_object() ? document : json::object(), textMember(arguments, "type"),
		          textMember(arguments, "text"), textMember(arguments, "property"), member(arguments, "value"), limit);
	if(found.ends_with('\n')) found.pop_back();
	return said(std::move(found));
}

/// The get_format_guide tool: the guide's contents, or one topic of it.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
// NOLINTNEXTLINE(misc-const-correctness): every tool is called the same way
Answer getFormatGuide(Workbench& bench, const Request& call) {
	const json& topic = member(call.arguments(), "topic");
	const std::optional<std::string> part = formatGuide(bench.options.guide(), truthy(topic) ? plain(topic) : "");
	if(part) return said(*part);
	return {.content = "error: no topic '" + plain(topic) + "': call get_format_guide without one to list them",
	        .failed = true};
}

/// The get_history tool: main's commits.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer getHistory(Workbench& bench, const Request& call) {
	return said(compact(member(bench.ask(messageOf("getHistory", call.arguments(), {"limit"})), "entries")));
}

/// The get_diff tool: a JSON Patch between two revisions, or what an open proposal would change; or, with `files`, the
/// same change file by file.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer getDiff(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	const bool files = truthy(member(arguments, "files"));
	const json answer =
	    bench.ask(files ? messageOf("fileChanges", arguments, {"from", "to", "proposal", "file", "notation"})
		                : messageOf("diff", arguments, {"from", "to", "proposal"}));
	if(textMember(answer, "type") != (files ? "fileChanges" : "diff"))
		return {.content = "error: " + plain(member(answer, "error")), .failed = true};
	if(files) return said(compact(member(answer, "changes")));
	const json& impact = member(answer, "impact"); // the layers it touches: view, logic, model, data, state
	return said(compact(member(answer, "patch")) + (truthy(impact) ? "\nimpact: " + compact(impact) : ""));
}

/// The get_pick tool: what the person pointed at or drew and has not sent yet (a drawing with its ink).
/// @param bench What the tools share.
/// @return The answer.
Answer getPick(Workbench& bench, const Request& /*call*/) {
	const json answer = bench.ask({{"type", "getPicks"}});
	if(textMember(answer, "type") != "picks") return hostFailure(answer);
	const json picks = pointedAt(member(answer, "picks"), 16, true);
	return said(picks.empty() ? "nothing is pointed at" : compact(picks));
}

/// The get_source tool: where a node is written, as one line of JSON, then the definition's text.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer getSource(Workbench& bench, const Request& call) {
	const json answer = bench.ask({{"type", "getSource"}, {"at", argument(call, "at", "")}});
	const json& source = member(answer, "source");
	if(textMember(answer, "type") != "source" || !source.is_object()) return hostFailure(answer);
	const std::optional<int> depth = bench.options.sourceDepth;
	const json document = needsDocument(source, depth) ? bench.ask({{"type", "getDocument"}}) : json();
	return said(sourceReply(source, member(document, "document"), depth));
}

/// The get_events tool: what happened since the last call.
/// @param bench What the tools share.
/// @return The answer.
Answer getEvents(Workbench& bench, const Request& /*call*/) { return said(compact(bench.link.takeNews())); }

/// The export_changes tool: the revisions after a point, as a change set.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer exportChanges(Workbench& bench, const Request& call) {
	const json answer = bench.ask(
	    {{"type", "exportChanges"}, {"from", argument(call, "from", 0)}, {"name", argument(call, "name", "changes")}});
	return said(member(answer, "changes").dump(2, ' ', true, json::error_handler_t::replace));
}

/// Makes the answer of a lease message.
/// @param bench What the tools share.
/// @param message The message.
/// @return The answer.
Answer leased(Workbench& bench, json message) {
	const json answer = bench.ask(std::move(message));
	const std::string kind = textMember(answer, "type");
	if(kind == "leased" || kind == "released") return said(compact(answer));
	return {.content = "refused: " + plain(member(answer, "error")), .failed = true};
}

/// The lease_part and renew_lease tools: a part of the screen held for this agent for some time.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer leasePart(Workbench& bench, const Request& call) {
	return leased(bench, {{"type", "lease"},
	                      {"author", bench.author()},
	                      {"target", plain(argument(call, "target", ""))},
	                      {"seconds", argument(call, "seconds", 300)}});
}

/// The release_part tool: a part given back.
/// @param bench What the tools share.
/// @param call The call.
/// @return The answer.
Answer releasePart(Workbench& bench, const Request& call) {
	return leased(bench,
	              {{"type", "release"}, {"author", bench.author()}, {"target", plain(argument(call, "target", ""))}});
}

/// The get_usage tool: what the agents used.
/// @param bench What the tools share.
/// @return The answer.
Answer getUsage(Workbench& bench, const Request& /*call*/) {
	const json answer = bench.ask({{"type", "getUsage"}});
	if(textMember(answer, "type") == "usage") return said(compact(member(answer, "usage")));
	return {.content = "refused: " + plain(member(answer, "error")), .failed = true};
}

/// Makes the answer of a read in the Lisp notation: the facts as JSON on the first line, then the value as Lisp text,
/// written by the host (one implementation of the notation, the library's).
/// @param bench What the tools share.
/// @param info The facts.
/// @param value The value.
/// @return The answer.
Answer inLisp(Workbench& bench, const json& info, const json& value) {
	const json answer = bench.ask({{"type", "convert"}, {"notation", "lisp"}, {"value", value}});
	if(textMember(answer, "type") != "converted") return hostFailure(answer);
	return said(compact(info) + "\n" + textMember(answer, "text"));
}

/// Reads one node: compact JSON, to a depth if one is given, or in the Lisp notation (a program's definition exactly
/// as written).
/// @param bench What the tools share.
/// @param info The screen's facts.
/// @param document The document, with the live state.
/// @param arguments The call's arguments.
/// @param depth The depth, if one is given.
/// @return The answer.
/// @throws std::runtime_error If the address names nothing.
Answer readNode(Workbench& bench, json info, const json& document, const json& arguments, std::optional<int> depth) {
	const std::string at = plain(member(arguments, "at"));
	const std::string pointer = locate(document, at).pointer;
	json node = nodeAt(document, at, depth.value_or(-1));
	info["at"] = pointer;
	if(member(arguments, "notation") != "lisp") {
		info["node"] = std::move(node);
		return said(compact(info));
	}
	if(pointer.starts_with("/program/") && node.is_string())
		return said(compact(info) + "\n" + node.get<std::string>());
	return inLisp(bench, info, node);
}

/// Reads the whole document: what changed since the last read, unless it is the first or `full` is asked for; then the
/// document itself, as JSON or in the Lisp notation.
/// @param bench What the tools share.
/// @param info The screen's facts.
/// @param whole The document, with the live state.
/// @param arguments The call's arguments.
/// @return The answer.
Answer readWhole(Workbench& bench, json info, json whole, const json& arguments) {
	std::optional<json> seen;
	{
		const std::scoped_lock lock(bench.mutex);
		seen = std::exchange(bench.seen, whole);
	}
	if(seen && !truthy(member(arguments, "full"))) {
		json changes = changesSince(*seen, whole);
		if(changes.empty()) info["unchanged"] = true;
		else info["changes"] = std::move(changes);
		return said(compact(info));
	}
	if(member(arguments, "notation") == "lisp") return inLisp(bench, info, whole);
	info["document"] = std::move(whole);
	return said(compact(info));
}

/// Writes the outline of a document.
/// @param options The bridge's options: whether a first outline is cut to a map.
/// @param reply The host's "document" reply: what each list holds, and the form shown.
/// @param document The document, with the live state.
/// @param at Where to start, or "".
/// @param depth The depth, if one is given.
/// @return It.
std::string outlineOf(const BridgeOptions& options, const json& reply, const json& document, const std::string& at,
                      std::optional<int> depth) {
	const json& collections = member(reply, "collections");
	const std::string form = textMember(reply, "form");
	std::string text = at.empty() && !depth && options.outlineMap
	                       ? outlineMap(document, static_cast<std::size_t>(*options.outlineMap), collections, form)
	                       : outline(document, at, depth.value_or(-1), collections, form);
	if(text.ends_with('\n')) text.pop_back();
	return text;
}

} // namespace

void Workbench::working(const json& request) {
	if(member(request, "origin") != "app") return;
	const std::string id = textMember(request, "request_id");
	try {
		link.send({{"type", "reply"}, {"request", id}, {"done", false}});
	} catch(const std::exception& failure) { // the reply will say it again, or the app is gone
		options.log("couldn't tell the app request " + id + " arrived: " + failure.what());
	}
}

Answer getScreen(Workbench& bench, const Request& call) {
	const json& arguments = call.arguments();
	const json answer = bench.ask({{"type", "getDocument"}});
	json document = member(answer, "document");
	if(!document.is_object()) document = json::object();
	document["state"] = member(answer, "state"); // the live state, once (the file's initial one isn't needed)
	json info = screenInfo(answer);
	const json& level = member(arguments, "depth");
	const std::optional<int> depth =
	    level.is_number() ? std::optional(wholeWithin(level, 0, 0, std::numeric_limits<int>::max())) : std::nullopt;
	const json& at = member(arguments, "at");
	if(truthy(member(arguments, "outline")))
		return said(compact(info) + "\n" +
		            outlineOf(bench.options, answer, document, truthy(at) ? plain(at) : "", depth));
	if(truthy(at)) return readNode(bench, std::move(info), document, arguments, depth);
	// A program's document as it is written, when asked for whole: what it builds costs a read and can't be edited
	if(const json& written = member(answer, "source"); written.is_object() && !truthy(member(arguments, "built"))) {
		document = written;
		document["state"] = member(answer, "state");
	}
	return readWhole(bench, std::move(info), std::move(document), arguments);
}

const std::map<std::string_view, Work>& bridgeTools() {
	static const std::map<std::string_view, Work> tools{
	    {"answer_repair", answerRepair},
	    {"check_composition", checkComposition},
	    {"export_changes", exportChanges},
	    {"find_nodes", searchNodes},
	    {"get_blame", getBlame},
	    {"get_catalog", getCatalog},
	    {"get_contributions", getContributions},
	    {"get_diff", getDiff},
	    {"get_events", getEvents},
	    {"get_evidence", getEvidence},
	    {"get_format_guide", getFormatGuide},
	    {"get_history", getHistory},
	    {"get_models", getModels},
	    {"get_pick", getPick},
	    {"get_screen", getScreen},
	    {"get_source", getSource},
	    {"get_usage", getUsage},
	    {"install_feature", installFeature},
	    {"lease_part", leasePart},
	    {"list_commands",
		 [](Workbench& bench, const Request& call) { return listCommands(bench.link, call.arguments()); }},
	    {"release_part", releasePart},
	    {"render_screen", renderScreen},
	    {"renew_lease", leasePart},
	    {"reply", reply},
	    {"restore_revision", restoreRevision},
	    {"revert_revision", revertRevision},
	    {"run_command", [](Workbench& bench, const Request& call) { return runCommand(bench.link, call.arguments()); }},
	    {"run_scenarios", runScenarios},
	    {"submit_revision", submitRevision},
	    {"undo_run", [](Workbench& bench, const Request& call) { return undoRun(bench.link, call.arguments()); }},
	    {"wait_for_request", waitForRequest},
	};
	return tools;
}

} // namespace affresco::mcp
