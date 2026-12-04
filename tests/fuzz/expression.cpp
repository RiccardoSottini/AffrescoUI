/// @file
/// @brief Fuzzes the expression parser and evaluator (format/src/Expression.hpp): a revision can put any template,
/// expression or operator into a screen, and the screen evaluates it on every update.
///
/// The input is a JSON value to evaluate (a `{{...}}` template, a `$` operator, or anything holding them) or, when it
/// isn't JSON, the inside of a `{{ }}`. Evaluating either gives a value or throws DocumentError, as the runtime
/// expects, within a work budget as every update and event has one (SECURITY.md, "Limits"): with none, nothing
/// bounds a fold inside a fold (regressions/expression/). Its operations are fewer than an update's, so that the
/// most this build can be made to do takes about a second, not the 15 s that ten million operations take here.

#include "Expression.hpp"
#include "ExpressionMachine.hpp" // detail::setReadMemo
#include "Fuzz.hpp"
#include "Reads.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

using affresco::json;

namespace {

/// @brief The operations one input may evaluate: a fiftieth of an update's (operationsPerEvent), as the lisp target's.
constexpr std::size_t fuzzOperations = 200000;

/// @brief Evaluates a value as a screen would, with the JSON template's state.
/// @param value The value.
/// @param reads Where to record what it reads, or null.
/// @return Its value.
/// @throws DocumentError If the value is invalid.
json evaluate(const json& value, affresco::format::ReadSet* reads = nullptr) {
	static const json state = affresco::fuzz::jsonTemplate().at("state");
	static const json window = {{"width", 1280}, {"height", 800}};
	static const json revision = 3, event = {{"x", 10}, {"y", 20}, {"key", "Enter"}, {"text", "a"}};
	static const json globals = {{"mode", "default"},        {"proposals", json::array()},
	                             {"history", json::array()}, {"theme", {{"name", "light"}}},
	                             {"screen", "main"},         {"preview", nullptr}};
	static const affresco::format::Scope locals{nullptr, nullptr, {{"card", {{"title", "x"}, {"points", 3}}}}, {}, {}};
	static const affresco::format::NodeLookup nodes = [](std::string_view id) {
		return id == "board" ? json{{"x", 0}, {"y", 0}, {"width", 800}, {"height", 600}, {"visible", true}} : json();
	};
	affresco::format::WorkBudget budget{affresco::format::stepsPerEvent, fuzzOperations,
	                                    affresco::format::bytesPerEvent};
	affresco::format::Context context{state, window, revision, event, locals, globals, &nodes, nullptr, &budget};
	context.reads = reads;
	return affresco::format::evaluate(value, context, "fuzz");
}

/// @brief What evaluating a value gave, recording its reads with the read memo on or off.
struct Tracked {
	std::string result;                ///< The value as JSON text, or the error's message.
	affresco::format::ReadSet reads{}; ///< What it read.
};

/// @brief Evaluates a value recording what it reads.
/// @param value The value.
/// @param memo Whether the read memo is on.
/// @return What it gave and read.
Tracked tracked(const json& value, bool memo) {
	Tracked result;
	affresco::format::detail::setReadMemo(memo);
	try {
		result.result = evaluate(value, &result.reads).dump();
	} catch(const affresco::DocumentError& error) {
		result.result = std::string("error: ") + error.what();
	}
	affresco::format::detail::setReadMemo(true);
	return result;
}

} // namespace

/// @brief libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	json value;
	try {
		value = affresco::parseUntrusted(text);
	} catch(const json::parse_error&) {
		value = "{{" + std::string(text) + "}}";
		if(!affresco::fuzz::isUtf8(value)) return 0; // documents are parsed JSON: their strings are always UTF-8
	} catch(const affresco::DocumentError&) {
		return 0; // too deep: never reaches the evaluator
	}
	try {
		static_cast<void>(evaluate(value));
	} catch(const affresco::DocumentError&) {
	}
	const Tracked off = tracked(value, false), on = tracked(value, true);
	if(on.result != off.result || on.reads.paths != off.reads.paths || on.reads.always != off.reads.always ||
	   on.reads.why != off.reads.why)
		__builtin_trap(); // the memo changed what an update would record
	return 0;
}
