/// @file
/// A log line's JSON, and what may leave of its fields.

#include "affresco/telemetry/Log.hpp"

namespace affresco::telemetry {

namespace {

constexpr int maxFieldDepth = 16; ///< The deepest a line's fields nest; what is deeper is left out.

/// A value without the fields marked private. @param value The value. @param vocabulary Says which they are.
/// @param depth How deep the value is. @return What is left; null for a value nested too deep.
json withoutPrivate(const json& value, const Vocabulary& vocabulary, int depth) {
	if(!value.is_structured()) return value;
	if(depth >= maxFieldDepth) return {};
	json kept = value.is_array() ? json::array() : json::object();
	if(value.is_array()) {
		for(const json& item : value) kept.push_back(withoutPrivate(item, vocabulary, depth + 1));
		return kept;
	}
	for(const auto& [name, item] : value.items())
		if(!vocabulary.isPrivate(name)) kept[name] = withoutPrivate(item, vocabulary, depth + 1);
	return kept;
}

} // namespace

std::string oneLineText(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

json publicFields(const json& fields, const Vocabulary& vocabulary, std::size_t maxBytes) {
	if(!fields.is_object()) return json::object();
	json kept = withoutPrivate(fields, vocabulary, 0);
	if(oneLineText(kept).size() > maxBytes) return json{{"tooLarge", true}};
	return kept;
}

json toJson(const LogLine& line) {
	json object = {{"time", timeText(line.unixNanos, true)}, {"level", word(line.level)}, {"message", line.message}};
	if(!line.definition.empty()) object["definition"] = line.definition;
	if(!line.file.empty()) object["file"] = line.file;
	if(line.outcome != Outcome::none) object["outcome"] = word(line.outcome);
	if(line.trace) object["trace"] = line.trace.text();
	if(!line.commit.empty()) object["commit"] = line.commit;
	if(!line.event.empty()) object["event"] = line.event;
	if(!line.fields.empty()) object["fields"] = line.fields;
	return object;
}

} // namespace affresco::telemetry
