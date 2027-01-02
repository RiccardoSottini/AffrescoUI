/// @file
/// The list_commands, run_command and undo_run tools (AppCommands.hpp).

#include "bridge/AppCommands.hpp"

#include "bridge/Text.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace affresco::mcp {

namespace {

constexpr std::size_t maxCommandLines = 200; ///< Commands list_commands shows; `filter` narrows the rest.
constexpr std::size_t maxPatchLines = 20;    ///< Operations of a run's changes shown; the rest are counted.
constexpr double defaultWait = 60;           ///< Seconds run_command waits for a run that waits for a yes.
constexpr double maxWait = 600;              ///< The most it waits.

/// Joins texts.
/// @param parts The texts.
/// @param between What goes between two.
/// @return Them, joined.
std::string joined(const std::vector<std::string>& parts, std::string_view between) {
	std::string out;
	for(const std::string& part : parts) {
		if(&part != &parts.front()) out += between;
		out += part;
	}
	return out;
}

/// Writes a value as an argument's default or an enum's choice shows it: a text as itself, anything else as JSON.
/// @param value The value.
/// @return It.
std::string valueText(const json& value) {
	return shortened(value.is_string() ? value.get<std::string>() : asciiJson(value));
}

/// Tells whether an argument may be null.
/// @param schema Its JSON Schema.
/// @return Whether it may.
bool nullable(const json& schema) {
	const json& kinds = member(schema, "type");
	const json& choices = member(schema, "enum");
	return (kinds.is_array() && std::ranges::find(kinds, json("null")) != kinds.end()) ||
	       (choices.is_array() && std::ranges::find(choices, json()) != choices.end());
}

std::string typeText(const json& schema);

/// Writes an argument's basic types joined by "|": "list of <type>" for a list, null left out beside another type.
/// @param schema Its JSON Schema.
/// @return They.
std::string kindsText(const json& schema) {
	const json& type = member(schema, "type");
	std::vector<std::string> kinds;
	if(type.is_string()) kinds.push_back(type.get<std::string>());
	if(type.is_array())
		for(const json& kind : type)
			if(kind.is_string()) kinds.push_back(kind.get<std::string>());
	std::vector<std::string> words;
	for(const std::string& kind : kinds) {
		if(kind == "null" && kinds.size() > 1) continue;
		words.push_back(kind == "array" ? "list of " + typeText(member(schema, "items"))
		                                : printable(std::string_view(kind)));
	}
	return words.empty() ? "any" : joined(words, "|");
}

/// Writes an argument's type in a few words: its enum's values joined by "|", a constant, a basic type, "object",
/// "list of <type>", or "any". Null is said by the name's "?" instead.
/// @param schema Its JSON Schema (a parsed one, so its nesting is bounded).
/// @return It.
std::string typeText(const json& schema) {
	if(!schema.is_object()) return "any";
	if(const json& choices = member(schema, "enum"); choices.is_array()) {
		std::vector<std::string> words;
		for(const json& choice : choices)
			if(!choice.is_null()) words.push_back(valueText(choice));
		const std::string text = joined(words, "|");
		return text.empty() ? "null" : text;
	}
	return schema.contains("const") ? valueText(schema["const"]) : kindsText(schema);
}

/// Writes one argument: `name: type`, `name?` when it has a default or may be null, then ` = default`; with
/// @p described, its description in brackets.
/// @param name Its name.
/// @param given Its JSON Schema; anything else is any value.
/// @param described Whether to say its description.
/// @return It.
std::string argumentText(const std::string& name, const json& given, bool described) {
	static const json any = json::object();
	const json& schema = given.is_object() ? given : any;
	const bool hasDefault = schema.contains("default");
	std::string text = printable(std::string_view(name)) + (hasDefault || nullable(schema) ? "?" : "") + ": " +
	                   typeText(schema);
	if(hasDefault) text += " = " + valueText(schema["default"]);
	if(const std::string description = textMember(schema, "description"); described && !description.empty())
		text += " (" + shortened(description) + ")";
	return text;
}

/// Writes what a command's line says of running it: nothing when it runs at once, [ask], [person] or [deny: why], and
/// [disabled now] when its enablement is false.
/// @param command The command.
/// @return It.
std::string badge(const json& command) {
	std::vector<std::string> marks;
	const json& run = member(command, "run");
	if(run == "deny") {
		const std::string reason = textMember(command, "reason");
		marks.push_back(reason.empty() ? "[deny]" : "[deny: " + shortened(reason) + "]");
	} else if(run != "allow") {
		marks.push_back("[" + shortened(plain(run)) + "]");
	}
	if(const json& enabled = member(command, "enabled"); enabled.is_boolean() && !enabled.get<bool>())
		marks.emplace_back("[disabled now]");
	return joined(marks, " ");
}

/// Writes one JSON Patch operation on one line: `replace /state/x 3`, `remove /state/y`, `move /from -> /to`.
/// @param operation The operation.
/// @return The line.
std::string operationLine(const json& operation) {
	if(!operation.is_object()) return shortened(spacedJson(operation));
	std::string line = printable(member(operation, "op")) + " ";
	if(operation.contains("from")) line += printable(operation["from"]) + " -> ";
	line += printable(member(operation, "path"));
	if(operation.contains("value")) line += " " + shortened(asciiJson(operation["value"]));
	return line;
}

/// Writes how many there are of something.
/// @param count How many.
/// @param what One of it.
/// @return For example "1 change", "2 changes".
std::string counted(const std::string& count, std::string_view what) {
	return count + " " + std::string(what) + (count == "1" ? "" : "s");
}

/// Writes how many changes an answer says a run made (or put back), then each on its line.
/// @param reply The host's reply.
/// @return The lines.
std::string changesText(const json& reply) {
	const json& patch = member(reply, "changed");
	if(!patch.is_array()) {
		const json& count = member(reply, "changes");
		return count.is_number_integer() ? counted(count.dump(), "change") : "no change listed";
	}
	if(patch.empty()) return "no change";
	std::string lines = counted(std::to_string(patch.size()), "change");
	for(std::size_t i = 0; i < std::min(patch.size(), maxPatchLines); ++i) lines += "\n" + operationLine(patch[i]);
	if(patch.size() > maxPatchLines) lines += "\n… " + std::to_string(patch.size() - maxPatchLines) + " more";
	if(member(reply, "truncated") == true) lines += "\n… more the host left out";
	return lines;
}

/// Writes the records a run wrote: `records: cards +1 ~0 -0`, a collection each.
/// @param records The counts, by collection.
/// @return It, or "" if there are none.
std::string recordsText(const json& records) {
	std::vector<std::string> parts;
	for(const auto& [name, counts] : records.items()) {
		if(!counts.is_object()) continue;
		std::string part = printable(std::string_view(name));
		for(const auto& [sign, key] : {std::pair{" +", "inserted"}, std::pair{" ~", "updated"}, std::pair{" -", "deleted"}})
			part += sign + (counts.contains(key) ? printable(counts[key]) : "0");
		parts.push_back(std::move(part));
	}
	return parts.empty() ? "" : "records: " + joined(parts, ", ");
}

/// Tells whether a run's region of changed pixels is empty: all zeros.
/// @param region A list, or an object, of numbers.
/// @return Whether it is.
bool noVisibleChange(const json& region) {
	return region.is_structured() && std::ranges::all_of(region, [](const json& value) { return value == 0; });
}

/// Writes a "ran" answer: what ran and what it changed, its errors, the records, and how to undo it.
/// @param reply The host's reply.
/// @param pictured Whether a picture was asked for.
/// @return The lines.
std::string ranText(const json& reply, bool pictured) {
	const std::string run = plain(member(reply, "run"));
	std::string lines = "ran " + printable(member(reply, "command")) + " (run " + run + "): " + changesText(reply);
	if(const json& errors = member(reply, "errors"); errors.is_array() && !errors.empty()) {
		std::vector<std::string> shown;
		for(const json& error : errors) shown.push_back(shortened(plain(error)));
		lines += "\nerrors: " + joined(shown, "; ");
	}
	if(truthy(member(reply, "failed"))) lines += "\nfailed: the run stopped and what it changed was rolled back";
	if(const std::string records = recordsText(member(reply, "records")); !records.empty()) lines += "\n" + records;
	if(pictured && noVisibleChange(member(reply, "region"))) lines += "\nno visible change";
	const std::string undoable = textMember(reply, "undoable");
	if(undoable == "state" || undoable == "partial")
		lines += "\nundo: undo_run(" + run + ")" + (undoable == "partial" ? " (what it did outside the state stays)" : "");
	return lines;
}

/// Makes the answer of a run that ran: the picture first when one came, then the text. A failed run is an error.
/// @param reply The host's reply.
/// @param pictured Whether a picture was asked for.
/// @return The answer.
Answer ranAnswer(const json& reply, bool pictured) {
	const std::string text = ranText(reply, pictured);
	const bool failed = truthy(member(reply, "failed"));
	const json& picture = member(reply, "picture");
	if(!truthy(member(picture, "data"))) return {.content = text, .failed = failed};
	const std::string scale = reply.contains("scale") ? plain(reply["scale"]) : "1";
	const std::string caption = text + "\npicture: " + plain(member(picture, "width")) + "x" +
	                            plain(member(picture, "height")) + " pixels, scale " + scale;
	return {.content = json::array({pictureBlock(picture["data"]), textBlock(caption)}), .failed = failed};
}

/// Makes the answer of a refusal, passed on as the host wrote it, or of a host that doesn't know the command messages.
/// @param reply The host's reply.
/// @return The answer.
Answer refused(const json& reply) {
	const std::string message = plain(member(reply, "message"));
	if(textMember(reply, "type") == "error" && message.contains("unknown message type"))
		return {.content = "this host is older and has no commands", .failed = true};
	const json& error = member(reply, "error");
	return {.content = "refused: " + printable(truthy(error) ? error : member(reply, "message")), .failed = true};
}

/// Reads how long run_command waits for a run that waits for a yes.
/// @param arguments The call's arguments.
/// @return `wait`, 0 to maxWait seconds; defaultWait if it isn't given or isn't a number.
std::chrono::milliseconds waitOf(const json& arguments) {
	const json& wait = member(arguments, "wait");
	const double seconds = wait.is_number() ? wait.get<double>() : defaultWait;
	return std::chrono::milliseconds(static_cast<std::int64_t>(std::clamp(seconds, 0.0, maxWait) * 1000));
}

} // namespace

json pictureBlock(const json& data) {
	return {{"type", "image"}, {"data", data.is_null() ? json("") : data}, {"mimeType", "image/png"}};
}

json textBlock(const std::string& text) { return {{"type", "text"}, {"text", text}}; }

std::string commandLine(const json& command, bool described) {
	std::vector<std::string> listed;
	if(const json& arguments = member(command, "arguments"); arguments.is_array()) { // names alone: any value each
		for(const json& name : arguments)
			if(name.is_string()) listed.push_back(argumentText(name.get<std::string>(), json(), described));
	} else if(arguments.is_object()) {
		for(const auto& [name, schema] : arguments.items()) listed.push_back(argumentText(name, schema, described));
	}
	std::string line = printable(member(command, "name")) + "(" + joined(listed, ", ") + ")";
	const json& description = member(command, "description");
	if(const json& words = truthy(description) ? description : member(command, "title");
	   words.is_string() && truthy(words))
		line += "  " + shortened(words.get<std::string>());
	const std::string marks = badge(command);
	return marks.empty() ? line : line + "  " + marks;
}

Answer listCommands(HostLink& host, const json& arguments) {
	json message = {{"type", "getCommands"}};
	if(const std::string filter = textMember(arguments, "filter"); !filter.empty()) message["filter"] = filter;
	const bool all = member(arguments, "all") == true;
	if(all) message["all"] = true;
	const json reply = host.request(std::move(message));
	if(textMember(reply, "type") != "commands") return refused(reply);
	std::vector<std::string> lines;
	std::size_t count = 0;
	if(const json& commands = member(reply, "commands"); commands.is_array())
		for(const json& command : commands) {
			if(!command.is_object()) continue;
			if(++count <= maxCommandLines) lines.push_back(commandLine(command, all));
		}
	std::string header = counted(std::to_string(count), "command");
	if(count > maxCommandLines) {
		header += ", " + std::to_string(maxCommandLines) + " shown";
		lines.push_back("… " + std::to_string(count - maxCommandLines) + " more left out: pass filter to narrow the list");
	}
	lines.insert(lines.begin(), std::move(header));
	return {.content = joined(lines, "\n"), .failed = false};
}

Answer runCommand(HostLink& host, const json& arguments) {
	const std::string name = textMember(arguments, "name");
	if(name.empty()) return {.content = "error: name must be a command's name, from list_commands", .failed = true};
	const json& given = member(arguments, "arguments");
	if(arguments.contains("arguments") && !given.is_object())
		return {.content = "error: arguments must be an object, an entry per argument", .failed = true};
	const bool pictured = member(arguments, "picture") == true;
	json message = {{"type", "runCommand"}, {"command", name}, {"evidence", pictured ? "picture" : "state"}};
	if(truthy(given)) message["arguments"] = given;
	if(const json& scale = member(arguments, "scale"); scale == 1 || scale == 2) message["scale"] = scale;
	json reply = host.request(std::move(message));
	if(textMember(reply, "type") == "waiting") {
		std::optional<json> outcome = host.awaitRun(member(reply, "run"), waitOf(arguments));
		if(!outcome)
			return {.content = "waiting for a yes (run " + plain(member(reply, "run")) +
			                   "): " + shortened(plain(member(reply, "reason"))) + ". Its outcome will be in get_events.",
			        .failed = false};
		reply = std::move(*outcome);
	}
	return textMember(reply, "type") == "ran" ? ranAnswer(reply, pictured) : refused(reply);
}

Answer undoRun(HostLink& host, const json& arguments) {
	const json& run = member(arguments, "run");
	if(!run.is_number_integer())
		return {.content = "error: run must be a run's number, as run_command gave it", .failed = true};
	const json reply = host.request({{"type", "undoRun"}, {"run", run}});
	if(textMember(reply, "type") != "undone") return refused(reply);
	const json& undone = member(reply, "run");
	return {.content = "undone run " + plain(undone.is_null() ? run : undone) + ": " + changesText(reply),
	        .failed = false};
}

} // namespace affresco::mcp
