/// @file
/// A rule's test over measurements, read as a tree and checked against what the server is measured by (Builder.hpp).

#include "Builder.hpp"
#include "Durations.hpp"

#include <affresco/notation/Notation.hpp>
#include <affresco/telemetry/Measurements.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <string>
#include <string_view>

namespace affresco::infrastructure {

using server::failAt;
using server::Form;

namespace {

/// What a test's lists may start with, and how many parts follow.
struct Operator {
	std::string_view name; ///< `<=`.
	std::size_t least;     ///< The fewest parts.
	std::size_t most;      ///< The most.
};
constexpr std::size_t many = 16; ///< The most parts of any list.
/// What a list of a test may start with.
constexpr std::array operators = {Operator{"<", 2, 2},    Operator{"<=", 2, 2},      Operator{">", 2, 2},
                                  Operator{">=", 2, 2},   Operator{"=", 2, 2},       Operator{"not=", 2, 2},
                                  Operator{"+", 2, many}, Operator{"-", 1, many},    Operator{"*", 2, many},
                                  Operator{"/", 2, 2},    Operator{"and", 1, many},  Operator{"or", 1, many},
                                  Operator{"not", 1, 1},  Operator{"waiting", 1, 1}, Operator{"oldest", 1, 1}};
/// The ones whose answer is true or false.
constexpr std::array<std::string_view, 9> answersYes = {"<", "<=", ">", ">=", "=", "not=", "and", "or", "not"};
/// What a caller does, which measurements are kept for.
constexpr std::array<std::string_view, 6> verbs = {"read", "watch", "run", "undo", "use", "ask"};

} // namespace

bool decides(const json& test) {
	return test.is_array() &&
	       std::ranges::contains(answersYes, std::string_view(test[0].get_ref<const std::string&>()));
}

json Builder::testOf(const Form& form, int depth) const {
	if(depth > SourceLimits::depth) failAt(form, "", "a test goes too deep");
	if(form.starts('(')) return testListOf(form, depth);
	if(form.isWord()) return {{"read", form.text}};
	if(const std::optional<std::string> text = server::textOf(form)) {
		if(const std::optional<std::int64_t> length = millisecondsOf(*text)) return *length;
		failAt(form, "", form.text + " isn't a length of time: \"60s\"");
	}
	try {
		if(json value = notation::read(form.text, notation::Notation::Lisp); value.is_number()) return value;
		// NOLINTNEXTLINE(bugprone-empty-catch): said below, with its place
	} catch(const std::exception&) {
	}
	failAt(form, "", "a test compares measurements, numbers and lengths of time");
}

json Builder::testListOf(const Form& form, int depth) const {
	const std::vector<Form> items = server::inside(form);
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	const auto known =
	    items.empty() ? operators.end() : std::ranges::find(operators, items.front().text, &Operator::name);
	if(known == operators.end()) failAt(form, "", "a test uses < <= > >= = not= and or not + - * / waiting and oldest");
	if(items.size() - 1 < known->least || items.size() - 1 > known->most)
		failAt(form, "", items.front().text + " takes another number of parts");
	json list = json::array({items.front().text});
	for(std::size_t i = 1; i < items.size(); ++i) list.push_back(testOf(items[i], depth + 1));
	return list;
}

void Builder::checkTest(const Written& written, const json& test) {
	const auto isQueue = [&](const std::string& name) {
		const server::Definition* resource = program_.find("defresource", name);
		return resource && resource->options.value("is", "") == "queue";
	};
	if(test.is_array() && (test[0] == "waiting" || test[0] == "oldest")) {
		const std::string name = test[1].is_object() ? test[1]["read"].get<std::string>() : "";
		if(!isQueue(name))
			find(written, "(" + test[0].get<std::string>() + " " + name + "): the server has no such queue");
	} else if(test.is_array()) {
		for(std::size_t i = 1; i < test.size(); ++i) checkTest(written, test[i]);
	} else if(test.is_object()) {
		checkMeasure(written, test["read"].get<std::string>());
	}
}

void Builder::checkMeasure(const Written& written, const std::string& text) {
	const telemetry::Measure measure = telemetry::parseMeasure(text);
	const bool compared = measure.side != telemetry::Side::every;
	if(compared != (written.options.value("on", "") == "rollout"))
		find(written, text + (compared ? ": new and old are a rollout's, and this is about the server"
		                               : ": a rollout compares new with old: new." + text));
	if(!measure.name.empty() && !std::ranges::contains(verbs, std::string_view(measure.name)) &&
	   !program_.queries().contains(measure.name) && !program_.commands().contains(measure.name))
		find(written, text + ": the server has no query and no command called " + measure.name);
}

} // namespace affresco::infrastructure
