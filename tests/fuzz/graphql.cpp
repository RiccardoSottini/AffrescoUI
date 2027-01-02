/// @file
/// Fuzzes the GraphQL binding (modules/server/graphql) on what its callers send: a document, and after a line of three
/// dashes the variables that came with it, answered by a small server whose rules hide a field and a record; and the
/// same bytes as a request over HTTP.
///
/// A document is refused with SyntaxError or with errors, and its variables with Untried. What is answered has no more
/// than was asked for, and never shows what no rule gives; what a subscription asks for is a watch the server takes.

#include "Fuzz.hpp"
#include "Wire.hpp"

#include <affresco/contract/Contract.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/graphql/Execution.hpp>
#include <affresco/graphql/Schema.hpp>
#include <affresco/server/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using affresco::json;
namespace server = affresco::server;
namespace graphql = affresco::graphql;

namespace {

constexpr std::string_view hushed = "hushed-4711"; ///< What no answer may show.
constexpr std::string_view between = "\n---\n";    ///< Between a document and its variables.

/// The server's definitions, by file.
/// @return They, as a document.
json document() {
	const json files = json::parse(R"json({
		"index.server.lisp": {"small": "(defserver small \"A small server.\" :limits {:runMs 50 :runsPerMinute 100000 :operations 100000})"},
		"shop": {
			"models.lisp": {
				"main": "(defresource main \"The records.\" :is store)",
				"things": "(defmodel things \"What is sold.\" :one thing :fields {:name (string :required true :maxLength 40) :cost (string :maxLength 40) :kind (enum :values [chair leg]) :madeAt (dateTime) :hidden (boolean) :count (integer) :part (reference :to things)} :has {:parts (many :of things :by part)})"},
			"rules.lisp": {
				"guest": "(defrole guest \"Anyone.\" :from code)",
				"seen": "(defrule seen \"Guests see most.\" :who guest :may [read change] :on things :when (not it.hidden) :fields [name kind madeAt hidden count part])",
				"positive": "(defrule positive \"Never below none.\" :on things :always (or (nil? it.count) (>= it.count 0)))"},
			"controller.lisp": {
				"list": "(defquery list \"Things.\" :arguments {:name {:type (string :maxLength 40) :description \"Its name.\"} :least {:type (integer) :description \"How many at least.\"}} :from things :where {:name ~name :count {\">=\" ~least}} :sort [name] :pull [name count kind madeAt {:part [name count]} {:parts [name]}])",
				"all": "(defquery all \"How many.\" [] {:n (count data.list) :first (first data.list)})",
				"change": "(defcommand change \"Changes one.\" :arguments {:thing {:type (reference :to things :required true) :description \"It.\"} :count {:type (integer) :description \"How many.\"} :counts {:type (list :of (object :fields {:at (dateTime) :n (integer :required true)})) :description \"Others.\"}} :returns thing :undo {} [thing count] (update-record \"things\" :id thing :fields {:count count}))"}}})json");
	return {{"format", server::serverFormat}, {"version", 1}, {"program", files}};
}

/// The program every input is asked of.
/// @return It.
const std::shared_ptr<const server::Program>& program() {
	static const auto made = std::make_shared<const server::Program>(document(), "c1");
	return made;
}

/// What a guest may ask of it.
/// @return The schema.
const std::shared_ptr<const graphql::Schema>& schema() {
	static const auto made =
	    std::make_shared<const graphql::Schema>(graphql::schemaOf(affresco::contract::contractOf(*program(), "guest")));
	return made;
}

/// A server with three things in it.
struct Shop {
	Shop() : server(program(), environment()) {
		store.insert("things", {{"id", "a"}, {"name", "Chair"}, {"cost", hushed}, {"count", 2}, {"kind", "chair"}},
		             "fuzz");
		store.insert("things",
		             {{"id", "b"}, {"name", "Leg"}, {"cost", hushed}, {"part", "a"}, {"madeAt", 1800041400000}},
		             "fuzz");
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
/// @param answer The answer. @param asked What the caller sent: its own words may come back.
void check(const graphql::Response& answer, std::string_view asked) {
	const std::string said = answer.toJson().dump(-1, ' ', false, json::error_handler_t::replace);
	if(said.size() > graphql::Limits::answerBytes * 8) affresco::fuzz::broken("an answer is bounded");
	if(!asked.contains(hushed) && said.contains(hushed)) affresco::fuzz::broken("an answer shows what no rule gives");
}

/// Answers an operation.
/// @param prepared The document. @param asked What came with it. @param text What the caller sent.
void answer(const std::shared_ptr<const graphql::Prepared>& prepared, const graphql::Asked& asked,
            std::string_view text) {
	Shop shop;
	server::Viewer guest;
	guest.id = "guest";
	guest.roles = {"guest"};
	guest.way = "code";
	graphql::Execution execution(prepared, asked);
	if(execution.kind() != graphql::Operation::Kind::Subscription) {
		if(execution.asks()) execution.ask(shop.server, guest);
		check(execution.answer(), text);
		return;
	}
	std::uint64_t id = 0;
	const server::Answer first = shop.server.watch(guest, execution.watched(), "one", [](const server::Change&) {}, id);
	if(const auto* result = std::get_if<server::Result>(&first))
		check(execution.told(result->value, result->version), text);
	else check(execution.ended(std::get<server::Refusal>(first)), text);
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
	for(const char* method : {"GET", "POST"}) { // the same bytes as a request over HTTP, and as its Accept header
		affresco::http::Call call{.method = method, .query = std::string(text), .body = std::string(text)};
		call.headers.emplace("content-type", "application/json");
		(void)graphql::formOf(text);
		(void)graphql::readRequest(call);
	}
	const std::size_t cut = text.find(between);
	const auto made = graphql::prepare(text.substr(0, cut), schema());
	if(const auto* errors = std::get_if<std::vector<graphql::Error>>(&made)) {
		if(errors->empty()) affresco::fuzz::broken("a document that is refused is told why");
		for(const graphql::Error& error : *errors) (void)error.toJson();
		return 0;
	}
	const auto& prepared = std::get<std::shared_ptr<const graphql::Prepared>>(made);
	graphql::Asked asked{.key = "k"};
	if(cut != std::string_view::npos) asked.variables = affresco::fuzz::untrusted(text.substr(cut + between.size()));
	if(asked.variables.is_discarded()) return 0;
	for(const graphql::Operation& operation : prepared->document.operations) {
		asked.operation = operation.name;
		try {
			answer(prepared, asked, text);
		} catch(const graphql::Untried& untried) { // refused, with what is wrong
			(void)untried.error().toJson();
		}
	}
	return 0;
}
