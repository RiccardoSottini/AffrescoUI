/// @file
/// Fuzzes a server program over the Model Context Protocol (modules/server/agents): what an agent sends, a request a
/// line. A line's first byte says which request it is: `g` listens, `d` ends, `n` has no conversation, `x` has
/// another's name, `b` begins one, and anything else is a message of the conversation under way.
///
/// Nothing is thrown, every body is JSON, no answer shows what no rule gives, and conversations stay within their
/// bound.

#include "Fuzz.hpp"

#include <affresco/agents/Agents.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/server/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::json;
namespace agents = affresco::agents;
namespace http = affresco::http;
namespace server = affresco::server;

namespace {

constexpr std::string_view hushed = "hushed-4711"; ///< What no answer may show.

/// The server's definitions. @return They, as a document.
json document() {
	const json files = json::parse(R"json({
		"index.server.lisp": {"small": "(defserver small \"A small server.\" :limits {:runMs 50 :runsPerMinute 100000 :operations 100000})"},
		"shop": {
			"models.lisp": {
				"main": "(defresource main \"The records.\" :is store)",
				"things": "(defmodel things \"What is sold.\" :one thing :fields {:name (string :required true :maxLength 40) :cost (string :maxLength 40) :hidden (boolean) :count (integer)})"},
			"rules.lisp": {
				"guest": "(defrole guest \"Anyone.\" :from code)",
				"seen": "(defrule seen \"Guests see most.\" :who guest :may [read change] :on things :when (not it.hidden) :fields [name hidden count])"},
			"controller.lisp": {
				"list": "(defquery list \"Things.\" :arguments {:name {:type (string :maxLength 40) :description \"Its name.\"}} :from things :where {:name ~name} :sort [name] :pull [name count])",
				"least": "(defquery least \"Those there are enough of.\" :arguments {:least {:type (integer :required true) :description \"How many at least.\"}} :from things :where {:count {\">=\" ~least}} :pull [name count])",
				"change": "(defcommand change \"Changes one.\" :arguments {:thing {:type (reference :to things :required true) :description \"It.\"} :count {:type (integer) :description \"How many.\"}} :returns thing [thing count] (update-record \"things\" :id thing :fields {:count count}))"}}})json");
	return {{"format", server::serverFormat}, {"version", 1}, {"program", files}};
}

/// Where a stream's events go.
class Heard final : public http::EventStream {
public:
	/// Keeps an event. @param event It. @return Whether the stream goes on.
	bool send(const http::Event& event) override {
		said += event.data;
		return !over;
	}
	/// Ends it.
	void close() override { over = true; }
	/// Whether it goes on. @return true if so.
	[[nodiscard]] bool open() const override { return !over; }

	std::string said;  ///< What was told.
	bool over = false; ///< Whether it was ended.
};

/// A server with two things in it, and its agents.
struct Shop {
	Shop()
	    : program(std::make_shared<const server::Program>(document(), "c1")), home(program, environment()),
	      binding(program, options()) {
		store.insert("things", {{"id", "a"}, {"name", "Chair"}, {"cost", hushed}, {"count", 2}}, "fuzz");
		store.insert("things", {{"id", "c"}, {"name", hushed}, {"hidden", true}}, "fuzz");
	}
	/// What the server is handed. @return It.
	server::Environment environment() {
		server::Environment made = server::fixedEnvironment(std::make_shared<const std::int64_t>(1), 1);
		made.stores.emplace("main", server::openRecords(store));
		return made;
	}
	/// What the binding is handed. @return It.
	agents::AgentsOptions options() {
		agents::AgentsOptions made;
		made.ask = [this](const std::function<server::Answer(server::Server&)>& question) { return question(home); };
		made.post = [this](const std::function<void(server::Server&)>& job) {
			job(home);
			return true;
		};
		made.signIn = [](const http::Call& /*call*/) -> std::variant<agents::Caller, server::Refusal> {
			return agents::Caller{.viewer = {.id = "guest", .roles = {"guest"}, .way = "code"}, .session = "guest"};
		};
		made.proposed = [](const server::Viewer& /*viewer*/, const json& message, const auto& reply) {
			if(!message["message"].is_string()) affresco::fuzz::broken("a proposal has no message");
			reply({{"type", "proposed"}, {"proposal", "p_1"}, {"evidence", hushed}});
		};
		made.clock = [] { return std::int64_t{1}; };
		return made;
	}
	/// Sends a request, and looks at its answer. @param method Its method. @param session The conversation, or "".
	/// @param body Its body. @param echo Whether it may say what it was sent. @return The answer's session, or "".
	std::string send(const char* method, const std::string& session, std::string_view body, bool echo) {
		http::Call call;
		call.method = method;
		call.path = "/mcp";
		if(!session.empty()) call.headers["mcp-session-id"] = session;
		call.body = std::string(body);
		call.wantsEvents = true;
		const http::Answer answer = binding.answer(call);
		if(http::answerFault(answer)) affresco::fuzz::broken("an answer can't be sent");
		std::string said = answer.body && answer.type == "application/json" ? *answer.body : "";
		if(!said.empty() && json::parse(said, nullptr, false).is_discarded())
			affresco::fuzz::broken("a body isn't JSON");
		if(answer.stream) {
			const auto heard = std::make_shared<Heard>();
			const http::StreamEvents events = answer.stream(heard);
			said += heard->said;
			if(events.closed) events.closed();
		}
		if(!echo && said.contains(hushed)) affresco::fuzz::broken("an answer shows what no rule gives");
		for(const http::Header& header : answer.headers)
			if(header.name == "Mcp-Session-Id") return header.value;
		return "";
	}

	affresco::data::Store store{{}};                ///< The records.
	std::shared_ptr<const server::Program> program; ///< The program.
	server::Server home;                            ///< The server.
	agents::Agents binding;                         ///< Its agents.
};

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
	constexpr std::string_view hello =
	    R"({"jsonrpc":"2.0","id":0,"method":"initialize","params":{"protocolVersion":"2025-11-25"}})";
	std::string_view text = affresco::fuzz::text(data, size);
	const bool echo = json(std::string(text)).dump(-1, ' ', false, json::error_handler_t::replace).contains(hushed) ||
	                  text.contains("\\u") || text.contains('%'); // its own words may come back
	Shop shop;
	std::string session = shop.send("POST", "", hello, false);
	(void)shop.send("POST", session, R"({"jsonrpc":"2.0","method":"notifications/initialized"})", false);
	for(int left = 24; left > 0 && !text.empty(); --left) {
		const std::size_t end = text.find('\n');
		const std::string_view line = text.substr(0, end);
		text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
		const char kind = line.empty() ? ' ' : line.front();
		if(kind == 'g') (void)shop.send("GET", session, "", echo);
		else if(kind == 'd') (void)shop.send("DELETE", session, "", echo);
		else if(kind == 'n') (void)shop.send("POST", "", line.substr(1), echo);
		else if(kind == 'x') (void)shop.send("POST", std::string(line.substr(1, 64)), hello, echo);
		else if(kind == 'b') session = shop.send("POST", "", hello, echo);
		else (void)shop.send("POST", session, line, echo);
		if(shop.binding.open() > 8) affresco::fuzz::broken("one sign-in has too many conversations");
	}
	return 0;
}
