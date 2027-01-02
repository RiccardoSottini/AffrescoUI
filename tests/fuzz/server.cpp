/// @file
/// Fuzzes a server's core (modules/server/server) on what its callers send: requests of every verb, by name and by
/// shape, against a small program whose rules hide a field and a record.
///
/// No request may throw, and no answer may show what no rule gives. An input that is JSON with a `program` is read as
/// a server's document instead, and one that isn't JSON as a time zone file.

#include "Fuzz.hpp"

#include <affresco/data/Store.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/server/Zones.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

using affresco::json;
namespace server = affresco::server;

namespace {

constexpr std::string_view hushed = "hushed-4711"; ///< What no answer may show.

/// The server's definitions, by file.
/// @return They, as a document.
json document() {
	const json files = json::parse(R"json({
		"index.server.lisp": {"small": "(defserver small \"A small server.\" :limits {:runMs 50 :runsPerMinute 100000 :operations 100000})"},
		"shop": {
			"models.lisp": {
				"main": "(defresource main \"The records.\" :is store)",
				"things": "(defmodel things \"What is sold.\" :one thing :fields {:name (string :required true :maxLength 40) :cost (string :maxLength 40) :hidden (boolean) :count (integer) :part (reference :to things)} :has {:parts (many :of things :by part)})"},
			"rules.lisp": {
				"guest": "(defrole guest \"Anyone.\" :from code)",
				"seen": "(defrule seen \"Guests see most.\" :who guest :may [read change] :on things :when (not it.hidden) :fields [name hidden count part])",
				"positive": "(defrule positive \"Never below none.\" :on things :always (or (nil? it.count) (>= it.count 0)))"},
			"controller.lisp": {
				"list": "(defquery list \"Things.\" :arguments {:name {:type (string :maxLength 40) :description \"Its name.\"} :least {:type (integer) :description \"How many at least.\"}} :from things :where {:name ~name :count {\">=\" ~least}} :sort [name] :pull [name count {:part [name count]} {:parts [name]}])",
				"all": "(defquery all \"How many.\" [] {:n (count data.list) :first (first data.list)})",
				"change": "(defcommand change \"Changes one.\" :arguments {:thing {:type (reference :to things :required true) :description \"It.\"} :count {:type (integer) :description \"How many.\"}} :returns thing [thing count] (update-record \"things\" :id thing :fields {:count count}))"}}})json");
	return {{"format", server::serverFormat}, {"version", 1}, {"program", files}};
}

/// A server with three things in it.
struct Shop {
	Shop() : server(std::make_shared<const server::Program>(document(), "c1"), environment()) {
		store.insert("things", {{"id", "a"}, {"name", "Chair"}, {"cost", hushed}, {"count", 2}}, "fuzz");
		store.insert("things", {{"id", "b"}, {"name", "Leg"}, {"cost", hushed}, {"part", "a"}}, "fuzz");
		store.insert("things", {{"id", "c"}, {"name", hushed}, {"hidden", true}, {"part", "a"}}, "fuzz");
	}
	/// What the server is handed.
	/// @return It.
	server::Environment environment() {
		server::Environment made = server::fixedEnvironment(std::make_shared<const std::int64_t>(1), 1);
		made.stores.emplace("main", server::openRecords(store));
		return made;
	}

	affresco::data::Store store{{}}; ///< The records.
	server::Server server;           ///< The server.
};

/// Fails if an answer shows what it may not.
/// @param answer The answer.
/// @param asked What the caller sent: its own words may come back.
void check(const server::Answer& answer, const json& asked) {
	if(asked.dump(-1, ' ', false, json::error_handler_t::replace).contains(hushed)) return;
	const auto* result = std::get_if<server::Result>(&answer);
	const json said = result ? result->value : std::get<server::Refusal>(answer).toJson();
	if(said.dump(-1, ' ', false, json::error_handler_t::replace).contains(hushed))
		affresco::fuzz::broken("an answer shows what no rule gives");
}

/// Makes the calls of an input.
/// @param input `[{verb, name, node, with, pull, key, since}]`, or one of them.
void call(const json& input) {
	Shop shop;
	server::Viewer guest;
	guest.id = "guest";
	guest.roles = {"guest"};
	guest.way = "code";
	int left = 16;
	for(const json& one : input.is_array() ? input : json::array({input})) {
		if(!one.is_object() || left-- == 0) return;
		const auto textOf = [&](const char* name) {
			return one.contains(name) && one[name].is_string() ? one[name].get<std::string>() : std::string();
		};
		server::Request request;
		request.name = textOf("name");
		request.node = textOf("node");
		request.key = textOf("key");
		request.with = one.value("with", json::object());
		request.pull = one.value("pull", json());
		const std::string verb = textOf("verb");
		if(verb == "undo") {
			check(shop.server.undo(guest, request.name, request.key), one);
		} else if(verb == "watch") {
			std::uint64_t id = 0;
			request.verb = server::Verb::Watch;
			check(shop.server.watch(
			          guest, request, "one",
			          [&](const server::Change& change) { check(server::Result{.value = change.patch}, input); }, id),
			      one);
		} else {
			request.verb = verb == "run" ? server::Verb::Run : server::Verb::Read;
			check(shop.server.call(guest, request), one);
		}
	}
}

} // namespace

/// Silences the log.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point.
/// @param data The input.
/// @param size How many bytes.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	const json input = affresco::fuzz::untrusted(text);
	if(input.is_discarded()) {
		(void)server::offsetIn(text, 1800041400);
		(void)server::offsetIn(text, 4102444800);
		return 0;
	}
	if(input.is_object() && input.contains("program")) {
		try {
			const server::Program program(input);
			(void)program.warnings();
		} catch(const affresco::DocumentError&) {
			return 0; // refused, with what is wrong
		}
		return 0;
	}
	call(input);
	return 0;
}
