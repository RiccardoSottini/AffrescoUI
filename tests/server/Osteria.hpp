#pragma once

/// @file
/// Osteria, the example server (examples/osteria), on nothing real: a store of its own, a clock that stands still and
/// ids from a seed.

#include "../Stores.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/server/Server.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server::test {

using affresco::places::openStore;
using affresco::places::Place;

/// 2027-01-15T19:30:00Z: half past eight in the evening in Rome, when the kitchen takes orders.
inline constexpr std::int64_t evening = 1800041400000;

/// Keeps what a server says of itself.
class Heard final : public Observer {
public:
	void ended(const Span& span) override {
		spans.push_back(span);
		if(!span.failure.empty()) failures += span.name + ": " + span.failure + "\n";
	}
	void logged(const std::string& level, const std::string& message, const json& fields, const std::string&) override {
		lines.push_back({{"level", level}, {"message", message}, {"fields", fields}});
	}
	void queued() override { ++wakes; }

	std::vector<Span> spans;    ///< The spans.
	json lines = json::array(); ///< The log.
	std::string failures;       ///< Why spans failed, for whoever reads a failing test.
	int wakes = 0;              ///< How often messages were left.
};

/// The example's program, read once. @return It.
inline std::shared_ptr<const Program> osteria() {
	static const std::shared_ptr<const Program> program = std::make_shared<const Program>(
	    readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp"), "c1");
	return program;
}

/// A server in memory with a menu and nothing else.
struct Room {
	/// Opens it. @param program The program. @param known The grants there are; without them, whoever comes with one
	/// may do nothing.
	explicit Room(std::shared_ptr<const Program> program = osteria(), std::shared_ptr<Grants> known = nullptr)
	    : grants(std::move(known)), server(std::move(program), environment()) {
		if(!server.program().models().contains("dishes")) return; // another server than the example's
		give("dishes",
		     {{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"course", "main"}, {"price", 1400}, {"left", 5}});
		give("dishes", {{"id", "dish_tiramisu"}, {"name", "Tiramisu"}, {"course", "dessert"}, {"price", 700}});
		give("dishes", {{"id", "dish_secret"}, {"name", "Secret"}, {"course", "main"}, {"price", 1}, {"hidden", true}});
	}
	/// What the server is handed. @return It.
	Environment environment() {
		Environment made = fixedEnvironment(clock, 7);
		made.stores.emplace("main", openRecords(store));
		made.observer = heard;
		made.grants = grants;
		return made;
	}
	/// Stores a record, past every rule. @param model The model. @param fields It.
	void give(const std::string& model, const json& fields) { store.insert(model, fields, "test"); }
	/// Someone at a table. @param table The table. @return Them.
	static Viewer guest(int table) {
		return {.id = "table-" + std::to_string(table),
		        .roles = {"guest"},
		        .way = "code",
		        .agent = "",
		        .names = {{"table", table}}};
	}
	/// One of the staff. @param role `kitchen` or `owner`. @return Them.
	static Viewer staff(const std::string& role) {
		return {.id = role, .roles = {role}, .way = "token", .agent = "", .names = json::object()};
	}
	/// Reads a query. @param viewer Who. @param query The query. @param with Its arguments. @param pull What to take.
	/// @return The answer.
	Answer read(const Viewer& viewer, const std::string& query, const json& with = json::object(),
	            const json& pull = nullptr) {
		Request request;
		request.name = query;
		request.with = with;
		request.pull = pull;
		return said(server.call(viewer, request));
	}
	/// Runs a command. @param viewer Who. @param command The command. @param with Its arguments. @param key The key.
	/// @return The answer.
	Answer run(const Viewer& viewer, const std::string& command, const json& with = json::object(),
	           const std::string& key = "") {
		Request request;
		request.verb = Verb::Run;
		request.name = command;
		request.with = with;
		request.key = key;
		return said(server.call(viewer, request));
	}
	/// Prints why an answer failed, which the answer keeps to itself. @param answer It. @return It.
	Answer said(Answer answer) {
		const auto* refusal = std::get_if<Refusal>(&answer);
		if(refusal && refusal->kind == RefusalKind::Failed) MESSAGE(heard->failures);
		return answer;
	}

	std::shared_ptr<std::int64_t> clock = std::make_shared<std::int64_t>(evening); ///< The time.
	std::shared_ptr<Heard> heard = std::make_shared<Heard>();                      ///< What it said.
	data::Store store = openStore();                                               ///< Its records.
	std::shared_ptr<Grants> grants;                                                ///< Who may do what, if it asks.
	Server server;                                                                 ///< The server.
};

/// The value of an answer, which must not be a refusal. @param answer It. @return The result.
inline Result done(const Answer& answer) {
	const auto* refusal = std::get_if<Refusal>(&answer);
	REQUIRE_MESSAGE(!refusal, (refusal ? refusal->toJson().dump() : ""));
	return std::get<Result>(answer);
}
/// A refusal, which it must be. @param answer It. @return The refusal.
inline Refusal refused(const Answer& answer) {
	const auto* result = std::get_if<Result>(&answer);
	REQUIRE_MESSAGE(!result, (result ? result->value.dump() : ""));
	return std::get<Refusal>(answer);
}

/// What is there. @param one It, or nothing, which fails the test. @return It.
template <typename T> T the(const std::optional<T>& one) {
	REQUIRE(one.has_value());
	return one.value_or(T{});
}

/// Two carbonara. @param count How many. @return The arguments of placeOrder.
inline json carbonara(int count = 2) {
	return {{"lines", json::array({{{"dish", "dish_carbonara"}, {"count", count}}})}};
}

} // namespace affresco::server::test
