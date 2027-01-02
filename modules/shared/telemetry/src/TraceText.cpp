/// @file
/// A trace as sentences, laid out in columns.

#include "affresco/telemetry/Trace.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace affresco::telemetry {

namespace {

constexpr std::size_t gap = 2; ///< The spaces between two columns.

/// One line of the trace, before the columns' widths are known.
struct Row {
	std::string text;    ///< What ran, and its sentence.
	std::string outcome; ///< How it ended.
	std::string whole;   ///< Its time before the decimal point; empty for no time.
	std::string rest;    ///< Its time from the decimal point on, with the unit.
	std::string note;    ///< What follows the time.
};

/// How many characters a text is wide. @param text UTF-8 text. @return Its code points.
std::size_t width(std::string_view text) {
	return static_cast<std::size_t>(
	    std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xc0u) != 0x80u; }));
}

/// A text padded with spaces on its right. @param text It. @param to The width. @return Both.
std::string padded(const std::string& text, std::size_t to) {
	return text + std::string(to - std::min(to, width(text)), ' ');
}

/// A number and what it counts. @param many The number. @param one The word for one. @return "1 read" or "3 reads".
std::string counted(std::int64_t many, std::string_view one) {
	return std::format("{} {}{}", many, one, many == 1 ? "" : "s");
}

/// What a store did. @param span Its span. @return "3 reads and 4 writes, in one transaction".
std::string storeText(const SpanText& span) {
	const auto reads = span.number(Count::reads);
	const auto writes = span.number(Count::writes);
	if(!reads && !writes) return span.sentence;
	std::string text = reads ? counted(*reads, "read") : std::string();
	if(!writes) return text;
	if(reads) text += " and ";
	return text + counted(*writes, "write") + ", in one transaction";
}

/// What a watch's watchers were told. @param span Its span. @return "1 watcher told, a patch of 142 bytes".
std::string watchText(const SpanText& span) {
	const auto watchers = span.number(Count::watchers);
	if(!watchers) return span.sentence;
	std::string text = counted(*watchers, "watcher") + " told";
	if(const auto bytes = span.number(Count::bytes)) text += ", a patch of " + counted(*bytes, "byte");
	return text;
}

/// What a span says after its name. @param span The span. @return Its sentence, or its numbers where they say more.
std::string saying(const SpanText& span) {
	if(span.kind == Kind::store) return storeText(span);
	if(span.kind == Kind::watch) return watchText(span);
	if(span.kind == Kind::journal)
		if(const auto entry = span.number(Count::entry)) return std::format("entry {}", *entry);
	if(span.kind == Kind::queue)
		if(const auto messages = span.number(Count::messages)) return counted(*messages, "message");
	return span.sentence;
}

/// How a span ended, in words. @param span The span. @return Another system's status, where it gave one.
std::string ending(const SpanText& span) {
	if(const auto status = span.number(Count::status)) return std::format("{}", *status);
	if(span.outcome == Outcome::setAside) return "set aside";
	if(span.outcome == Outcome::takenBack) return "taken back";
	return std::string(word(span.outcome));
}

/// Writes how long a span took. @param nanos Nanoseconds. @param row Where: tenths below 100 ms, seconds from 10 s.
void writeTime(std::int64_t nanos, Row& row) {
	if(nanos == SpanRecord::noDuration) return;
	const bool seconds = nanos >= 10'000'000'000;
	const std::int64_t tenths = (nanos / (seconds ? 50'000'000 : 50'000) + 1) / 2;
	const std::string_view unit = seconds ? " s" : " ms";
	if(!seconds && tenths >= 1000) {
		row.whole = std::format("{}", (tenths + 5) / 10);
		row.rest = std::string(unit);
		return;
	}
	row.whole = std::format("{}", tenths / 10);
	row.rest = std::format(".{}{}", tenths % 10, unit);
}

/// What follows a call's own time. @param call The call. @param commit The trace's commit. @return Its notes.
std::string noteOf(const CallText& call, const std::string& commit) {
	std::string note;
	const auto add = [&note](const std::string& text) { note += (note.empty() ? "" : "   ") + text; };
	if(const auto tries = call.spans.front().number(Count::tries)) add(std::format("try {}", *tries));
	if(!call.refusedBy.empty()) add("by " + call.refusedBy);
	else if(!call.refusal.empty()) add("for " + call.refusal);
	if(call.commit != commit) add("commit " + call.commit);
	return note;
}

/// A call's rows. @param call The call. @param commit The trace's commit. @param rows Where they are added.
void addRows(const CallText& call, const std::string& commit, std::vector<Row>& rows) {
	std::vector<std::size_t> depths;
	for(const SpanText& span : call.spans) {
		depths.push_back(span.parent < depths.size() ? depths[span.parent] + 1 : 0);
		Row& row = rows.emplace_back();
		row.text = std::string(gap * depths.back(), ' ') + std::string(word(span.kind));
		if(!span.name.empty()) row.text += " " + span.name;
		if(const std::string said = saying(span); !said.empty()) row.text += ": " + said;
		row.outcome = ending(span);
		writeTime(span.duration, row);
		if(depths.size() == 1) row.note = noteOf(call, commit);
	}
	if(call.droppedSpans != 0)
		rows.emplace_back().text = "  " + counted(call.droppedSpans, "more span") + " past the limit";
}

/// The trace's own line. @param call Its first call. @return The line.
std::string heading(const CallText& call) {
	constexpr std::string_view vowels = "aeiouAEIOU";
	std::string who = "nobody signed in";
	if(!call.role.empty()) who = (vowels.contains(call.role.front()) ? "an " : "a ") + call.role;
	const std::string where = call.binding == Binding::inside
	                              ? "the server itself"
	                              : std::format("{}, on the {} binding", who, word(call.binding));
	return std::format("trace {}   commit {}   {}   {}\n", call.trace, call.commit, where,
	                   timeText(call.unixNanos, false));
}

} // namespace

std::string traceText(std::span<const CallText> calls) {
	std::vector<const CallText*> order;
	for(const CallText& call : calls)
		if(!call.spans.empty()) order.push_back(&call);
	if(order.empty()) return {};
	std::ranges::stable_sort(order, {}, [](const CallText* call) { return call->unixNanos; });

	std::vector<std::vector<Row>> blocks;
	std::size_t texts = 0, outcomeWidth = 0, wholes = 0;
	for(const CallText* const call : order) {
		addRows(*call, order.front()->commit, blocks.emplace_back());
		for(const Row& row : blocks.back()) {
			texts = std::max(texts, width(row.text));
			outcomeWidth = std::max(outcomeWidth, row.outcome.size());
			wholes = std::max(wholes, row.whole.size());
		}
	}
	std::string text = heading(*order.front());
	for(const std::vector<Row>& block : blocks) {
		text += '\n';
		for(const Row& row : block) {
			std::string line = padded(row.text, texts + gap) + padded(row.outcome, outcomeWidth + gap);
			line += std::string(wholes - row.whole.size(), ' ') + row.whole + row.rest;
			if(!row.note.empty()) line += "   " + row.note;
			line.erase(line.find_last_not_of(' ') + 1);
			text += line + '\n';
		}
	}
	return text;
}

} // namespace affresco::telemetry
