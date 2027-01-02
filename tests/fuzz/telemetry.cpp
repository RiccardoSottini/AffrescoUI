/// @file
/// Fuzzes what telemetry reads from outside (modules/shared/telemetry): a `traceparent`, a measurement's name, and the
/// records of its tables.
///
/// The input is tried as the text of a `traceparent` and of a measurement, then as JSON: one record, or a list of them,
/// given back as each of the three tables. A `traceparent` that is read is written back as itself but for its version
/// and its other flags, a call that is read gives the same sentences after another round, and nothing else gets
/// through.

#include "Fuzz.hpp"

#include <affresco/telemetry/OtlpSink.hpp>
#include <affresco/telemetry/TableSink.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using namespace affresco::fuzz;
using namespace affresco::telemetry;

namespace {

/// A table whose records are the input.
class Given final : public Table {
public:
	/// Holds records. @param records Them.
	explicit Given(std::vector<json> records) : records_(std::move(records)) {}
	void append(std::string_view /*collection*/, const std::vector<json>& /*records*/) override {}
	[[nodiscard]] std::vector<json> read(std::string_view /*collection*/, const TableQuery& /*query*/) const override {
		return records_;
	}
	void forget(std::string_view /*collection*/, std::int64_t /*before*/) override {}
	void keepWithin(std::string_view /*collection*/, std::size_t /*records*/, std::size_t /*bytes*/) override {}

private:
	std::vector<json> records_; ///< The input's.
};

/// Reads the input as a `traceparent`. @param text The input.
void readTraceparent(std::string_view text) {
	const auto context = parseTraceparent(text);
	if(!context) return;
	const std::string written = traceparent(*context);
	if(text.size() != traceparentLength || written.substr(3, 49) != text.substr(3, 49)) broken("traceparent changed");
	if(parseTraceparent(written) != context) broken("traceparent isn't read back");
}

/// Reads the input as a measurement's name. @param text The input.
void readName(std::string_view text) {
	try {
		const Measure measure = parseMeasure(text);
		if(measure.name.size() >= text.size()) broken("a measurement of nothing");
	} catch(const affresco::DocumentError&) {
		return;
	}
}

/// Reads the input as a table's records. @param table The table.
void readRecords(const Table& table) {
	for(const CallText& call : readCalls(table, {})) {
		const std::string text = traceText({&call, 1});
		const auto again = callFrom(toJson(call));
		if(text.empty() || !again || traceText({&*again, 1}) != text) broken("a call isn't read back");
	}
	for(const json& line : readLines(table, {})) (void)oneLineText(line);
	for(const json& record : table.read(tracesTable, {})) (void)importanceOf(record);
	for(const char* const name : {"p99", "failed", "calls.placeOrder"})
		if(const auto reading = readMeasure(table, parseMeasure(name), {}))
			if(std::isnan(reading->value) || reading->value < 0) broken("a measurement isn't a number");
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view input = text(data, size);
	readTraceparent(input);
	readName(input);
	const json value = untrusted(input);
	if(value.is_discarded()) return 0;
	readRecords(Given(value.is_array() ? value.get<std::vector<json>>() : std::vector<json>{value}));
	return 0;
}
