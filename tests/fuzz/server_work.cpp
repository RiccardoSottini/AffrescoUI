/// @file
/// Fuzzes a server's work (modules/server/work) on what comes from other systems: events, answers, and values that go
/// into a call.
///
/// The bytes are read as an event, as an answer, and as a text that a program puts into an address, a header and a
/// body. Then a worker and a workflow run on them. Nothing may throw but what the headers name, no value may lead a
/// call elsewhere, no secret may be kept, and the work must end.

#include "Fuzz.hpp"

#include <affresco/data/Delivery.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/net/Url.hpp>
#include <affresco/server/CloudEvent.hpp>
#include <affresco/server/Connections.hpp>
#include <affresco/server/Server.hpp>
#include <affresco/server/Works.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using affresco::json;
using affresco::fuzz::broken;
namespace data = affresco::data;
namespace server = affresco::server;

namespace {

constexpr std::string_view hushed = "hushed-4711";                                ///< The connection's secret.
constexpr std::string_view host = "bank.example.com";                             ///< Its host.
constexpr std::array<int, 8> statuses = {200, 200, 204, 201, 404, 429, 500, 302}; ///< What the first byte picks.

/// The server's program. @return It.
std::shared_ptr<const server::Program> program() {
	const json files = json::parse(R"json({
		"index.server.lisp": {"small": "(defserver small \"A small server.\" :limits {:runMs 1000 :operations 100000})"},
		"bank": {
			"connections.lisp": {
				"bank": "(defconnection bank \"A bank.\" :url \"https://bank.example.com\" :auth {:secret bankKey} (operation go \"Pays.\" :post \"/pay/{text}/now\" :query {:q text} :body {:text text}) (operation back \"Pays back.\" :post \"/back\" :headers {\"X-Text\" id} :body {:id id}))"},
			"models.lisp": {
				"main": "(defresource main \"The records.\" :is store)",
				"calls": "(defresource calls \"Calls to make.\" :is queue)",
				"notes": "(defmodel notes \"What was said.\" :one note :fields {:text (string :maxLength 40)})"},
			"rules.lisp": {
				"guest": "(defrole guest \"Anyone.\" :from code)",
				"all": "(defrule all \"Everything.\" :who guest :may [read begin keep] :on notes)"},
			"controller.lisp": {
				"begin": "(defcommand begin \"Begins.\" :arguments {:text {:type (string) :description \"A text.\"}} [text] (enqueue calls {:text text}) (start pay {:text text}))",
				"keep": "(defcommand keep \"Keeps.\" :arguments {:text {:type (string) :description \"A text.\"}} [text] (insert \"notes\" :fields {:text text}))"},
			"work.lisp": {
				"call": "(defworker call \"Calls.\" :from calls :tries 3 :as guest [message] (request \"bank.go\" :with {:text message.text}))",
				"pay": "(defworkflow pay \"Pays.\" :arguments {:text {:type (string) :description \"A text.\"}} :as guest [text] (let [answer (step paid \"Pays.\" (request \"bank.go\" :with {:text text}) :undo (request \"bank.back\" :with {:id it.id}))] (step kept \"Keeps it.\" (run keep {:text (str answer)}) :undo :none \"It stays.\")))"}}})json");
	const json document = {{"format", server::serverFormat}, {"version", 1}, {"program", files}};
	return std::make_shared<const server::Program>(document, "c1");
}

/// Reads bytes as an event: what was read is read again as itself. @param text The bytes.
void event(std::string_view text) {
	const std::optional<server::CloudEvent> read = server::readEvent(text);
	if(!read) return;
	const json written = read->toJson();
	const std::string bytes = written.dump(-1, ' ', false, json::error_handler_t::replace);
	if(bytes.size() > server::CloudEvent::maxBytes) return; // escapes may take more than the bytes they stand for
	const std::optional<server::CloudEvent> again = server::readEvent(bytes);
	if(!again || again->toJson() != written) broken("an event isn't read back as it was written");
}

/// Checks where a call goes. @param call It.
void check(const server::OutgoingCall& call) {
	const std::optional<affresco::net::Url> url = affresco::net::parseUrl(call.url);
	if(!url || url->host != host || url->scheme != "https") broken("a value leads a call to another host");
	const std::string path = call.url.substr(0, call.url.find('?'));
	const std::ptrdiff_t parts = std::ranges::count(path, '/');
	if(parts != (call.operation == "go" ? 5 : 3)) broken("a value leaves its part of a path");
	if(call.operation == "go" && (!path.ends_with("/now") || path.contains("/%2E%2E/") || path.contains("/%2E/") ||
	                              path.contains("/../") || path.contains("/./")))
		broken("a value climbs out of its part of a path");
	for(const auto& [name, value] : call.headers)
		if(value.find_first_of(std::string_view("\r\n\0", 3)) != std::string::npos) broken("a header breaks its line");
}

/// Runs a worker and a workflow until nothing waits. @param text What the program is given. @param reply What the
/// other system answers.
void work(const std::string& text, const server::Reply& reply) {
	static const std::shared_ptr<const server::Program> made = program();
	const auto clock = std::make_shared<std::int64_t>(1);
	data::Store store{{}};
	server::Environment environment = server::fixedEnvironment(clock, 1);
	environment.stores.emplace("main", server::openRecords(store));
	server::WorksOptions options;
	options.ids = environment.ids;
	server::Server small(made, std::move(environment));
	options.store = &store;
	options.clock = [clock] { return *clock; };
	server::ConnectionOptions doors;
	doors.secret = [](const std::string&) { return std::string(hushed); };
	options.connections =
	    std::make_shared<const server::Connections>(std::move(doors), [&](const server::OutgoingCall& call) {
		    check(call);
		    return reply;
	    });
	server::Works works(small, options);

	server::Viewer guest;
	guest.id = "guest";
	guest.roles = {"guest"};
	guest.way = "code";
	server::Request request;
	request.verb = server::Verb::Run;
	request.name = "begin";
	request.with = {{"text", text}};
	(void)small.call(guest, request);
	for(int turns = 0; works.turn() > 0 || works.nextMessage(); ++turns) {
		if(turns == 200) broken("the work never ends");
		*clock = std::max(*clock, works.nextMessage().value_or(0));
	}
	if(text.contains(hushed) || reply.body.contains(hushed)) return;
	for(const data::Message& message : data::setAside(store, 10))
		if(message.error.contains(hushed) || message.back.contains(hushed)) broken("a secret is kept with an error");
}

} // namespace

/// Reads the bytes as an event, an answer and a text. @param bytes They; the first picks a status. @param size How
/// many.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view text = affresco::fuzz::text(bytes + 1, size - 1);
	event(text);
	const server::Reply reply{.status = statuses.at(bytes[0] % statuses.size()), .body = std::string(text)};
	try {
		(void)server::readReply("bank.go", reply, 4096).dump(); // what was read can be written
	} catch(const server::CallFailed& error) {
		if(error.again() && reply.status < 400) broken("an answer that came is asked for again");
	}
	if(size <= 2048) work(std::string(text.substr(0, 200)), reply);
	return 0;
}
