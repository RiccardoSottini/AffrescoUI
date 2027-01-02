/// @file
/// Writing a call's names out, and a call as a table's record and back.

#include "affresco/telemetry/Trace.hpp"

#include <algorithm>
#include <utility>

namespace affresco::telemetry {

namespace {

constexpr std::size_t maxSpansRead = 100000; ///< The most spans a record read back may have.

/// A field that is text. @param object The object. @param name The field. @return Its text; empty if it has none.
std::string textIn(const json& object, const char* name) {
	const auto found = object.find(name);
	return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A field that is a whole number. @param object The object. @param name The field. @return It, or std::nullopt.
std::optional<std::int64_t> wholeIn(const json& object, const char* name) {
	const auto found = object.find(name);
	if(found == object.end() || !found->is_number_integer()) return std::nullopt;
	return found->get<std::int64_t>();
}

/// A span as a record keeps it: only what it has. @param span The span. @return The object.
json spanJson(const SpanText& span) {
	json object = {{"kind", word(span.kind)}, {"startNanos", span.start}};
	if(!span.name.empty()) object["name"] = span.name;
	if(!span.sentence.empty()) object["sentence"] = span.sentence;
	if(span.outcome != Outcome::none) object["outcome"] = word(span.outcome);
	if(span.duration != SpanRecord::noDuration) object["nanos"] = span.duration;
	if(span.parent != SpanRecord::noParent) object["parent"] = span.parent;
	for(const Number& number : span.numbers) object["numbers"][word(number.of)] = number.value;
	return object;
}

/// Reads a span back. @param object The object. @param at Its place among its call's. @return It, or std::nullopt.
std::optional<SpanText> spanFrom(const json& object, std::size_t at) {
	if(!object.is_object()) return std::nullopt;
	const std::optional<Kind> kind = kindOf(textIn(object, "kind"));
	const std::optional<Outcome> outcome = outcomeOf(textIn(object, "outcome"));
	if(!kind || !outcome) return std::nullopt;
	SpanText span;
	span.kind = *kind;
	span.outcome = *outcome;
	span.name = textIn(object, "name");
	span.sentence = textIn(object, "sentence");
	span.start = wholeIn(object, "startNanos").value_or(0);
	span.duration = std::max(SpanRecord::noDuration, wholeIn(object, "nanos").value_or(SpanRecord::noDuration));
	const std::int64_t parent = wholeIn(object, "parent").value_or(-1);
	if(at == 0 ? parent >= 0 : parent < 0 || std::cmp_greater_equal(parent, at)) return std::nullopt;
	if(at != 0) span.parent = static_cast<std::uint32_t>(parent);
	const auto numbers = object.find("numbers");
	if(numbers == object.end() || !numbers->is_object()) return span;
	for(const auto& [name, value] : numbers->items()) {
		const std::optional<Count> of = countOf(name);
		if(of && *of != Count::none && value.is_number_integer())
			span.numbers.push_back({*of, value.get<std::int64_t>()});
	}
	return span;
}

} // namespace

std::optional<std::int64_t> SpanText::number(Count of) const noexcept {
	const auto found = std::ranges::find(numbers, of, &Number::of);
	return found == numbers.end() ? std::nullopt : std::optional(found->value);
}

CallText textOf(const CallRecord& record) {
	const Vocabulary& vocabulary = *record.vocabulary;
	CallText call;
	call.trace = record.trace.text();
	call.span = record.firstSpan.text();
	if(record.caller) call.caller = record.caller.text();
	call.commit = vocabulary.commit();
	call.role = std::string(vocabulary.name(record.role));
	call.binding = record.binding;
	call.refusal = std::string(word(record.refusal));
	call.refusedBy = std::string(vocabulary.name(record.refusedBy));
	call.unixNanos = record.unixNanos;
	call.droppedSpans = record.droppedSpans;
	call.spans.reserve(record.spans.size());
	for(const SpanRecord& from : record.spans) {
		SpanText& span = call.spans.emplace_back();
		span.kind = from.kind;
		span.name = std::string(vocabulary.name(from.definition));
		if(const Named* const named = vocabulary.named(from.definition)) span.sentence = named->sentence;
		span.outcome = from.outcome;
		span.start = from.start;
		span.duration = from.duration;
		span.parent = from.parent;
		for(const Number& number : from.numbers)
			if(number.of != Count::none) span.numbers.push_back(number);
	}
	return call;
}

json toJson(const CallText& call) {
	const SpanText& own = call.spans.front();
	json record = {{"trace", call.trace},
	               {"span", call.span},
	               {"at", call.unixNanos / 1'000'000},
	               {"atNanos", call.unixNanos % 1'000'000},
	               {"commit", call.commit},
	               {"kind", word(own.kind)},
	               {"binding", word(call.binding)},
	               {"outcome", word(own.outcome)},
	               {"milliseconds", static_cast<double>(std::max<std::int64_t>(0, own.duration)) / 1e6},
	               {"droppedSpans", call.droppedSpans}};
	if(!call.caller.empty()) record["caller"] = call.caller;
	if(!own.name.empty()) record["definition"] = own.name;
	if(!call.role.empty()) record["role"] = call.role;
	if(!call.refusal.empty()) record["refusal"] = call.refusal;
	if(!call.refusedBy.empty()) record["rule"] = call.refusedBy;
	json& spans = record["spans"] = json::array();
	for(const SpanText& span : call.spans) spans.push_back(spanJson(span));
	return record;
}

std::optional<CallText> callFrom(const json& record) {
	if(!record.is_object()) return std::nullopt;
	const auto spans = record.find("spans");
	if(spans == record.end() || !spans->is_array() || spans->empty() || spans->size() > maxSpansRead)
		return std::nullopt;
	CallText call;
	call.trace = textIn(record, "trace");
	call.span = textIn(record, "span");
	call.caller = textIn(record, "caller");
	call.commit = textIn(record, "commit");
	call.role = textIn(record, "role");
	call.refusal = textIn(record, "refusal");
	call.refusedBy = textIn(record, "rule");
	const std::optional<Binding> binding = bindingOf(textIn(record, "binding"));
	const std::int64_t at = wholeIn(record, "at").value_or(-1);
	constexpr std::int64_t lastMillisecond = 9'000'000'000'000; // the year 2255, which nanoseconds still hold
	if(!binding || at < 0 || at > lastMillisecond) return std::nullopt;
	call.binding = *binding;
	call.unixNanos = at * 1'000'000 + std::clamp<std::int64_t>(wholeIn(record, "atNanos").value_or(0), 0, 999'999);
	call.droppedSpans = static_cast<std::uint32_t>(
	    std::clamp<std::int64_t>(wholeIn(record, "droppedSpans").value_or(0), 0, 0xffffffffLL));
	for(const json& object : *spans) {
		std::optional<SpanText> span = spanFrom(object, call.spans.size());
		if(!span) return std::nullopt;
		call.spans.push_back(std::move(*span));
	}
	return call;
}

} // namespace affresco::telemetry
