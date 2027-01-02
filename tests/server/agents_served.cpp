/// @file
/// A served app and the agents people use, over real connections and the Model Context Protocol: they read and order,
/// they ask in words, they propose, and a person decides.

#include "Agent.hpp"
#include "Changed.hpp"
#include "Served.hpp"

#include <memory>
#include <string>

namespace affresco::serving {

namespace {

using test::Agent;
using test::Evening;
using test::HttpClient;

} // namespace

TEST_CASE("agents served: one orders for its person, asks in words, and its conversation ends with the sign-in") {
	const Evening evening(
	    {}, test::usualDishes(), false,
	    std::make_shared<ask::Written>(
	        json{{"resource", "assistant"},
			     {"answers", json::array({{{"words", "What is good?"},
			                               {"answer", {{"kind", "words"}, {"message", "Carbonara."}}}}})}}));
	const std::string device = evening.device();
	Agent agent(evening, device);
	CHECK(agent.tool("menu", {{"course", "main"}})["structuredContent"]["data"].size() == 2);
	const json order = agent.tool("placeOrder", server::test::carbonara());
	CHECK_FALSE(order.value("isError", false));
	CHECK(agent.tool("ask", {{"words", "What is good?"}})["structuredContent"]["data"]["message"] == "Carbonara.");
	CHECK(agent.tool("decide", {{"proposal", "p_1"}}).is_null());

	HttpClient other(evening.serving->port());
	CHECK(other.ask("POST", "/mcp", "Content-Type: application/json\r\n", "{}").contains(" 401 "));
	CHECK(other.ask("GET", "/.well-known/affrescoui").contains(R"("mcp":"/mcp")"));

	evening.serving->signIn().leaveWith(device);
	CHECK(HttpClient(evening.serving->port())
	          .ask("POST", "/mcp",
	               "Content-Type: application/json\r\nAccept: application/json, text/event-stream\r\nAuthorization: "
	               "Bearer " +
	                   device + "\r\n",
	               "{}")
	          .contains(" 401 "));
}

TEST_CASE("agents served: the owner's assistant finds a definition and proposes a change, which waits for them") {
	const Evening evening({}, test::usualDishes(), true);
	Agent agent(evening, evening.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"}));
	const json found = agent.tool("find", {{"words", "where is a price changed?"}});
	CHECK(found.dump().contains("setPrice"));
	const std::string text = server::test::Edited()
	                             .replace("menu", "models.lisp", "dishes", ":left (",
	                                      ":allergens (list :of (string) :maxItems 14 :default [])\n           :left (")
	                             .text("menu", "models.lisp", "dishes");
	const json made = agent.tool("propose", {{"message", "Dishes say their allergens."},
	                                         {"set", {{"/server/program/menu/models.lisp/dishes", text}}}});
	REQUIRE_MESSAGE(made.is_object(), made.dump());
	CHECK_MESSAGE(!made.value("isError", false), made.dump());
	const json& said = made["structuredContent"]["data"];
	CHECK(said["author"] == "agent/assistant of leo");
	CHECK(said["proposal"].is_string());
	CHECK_FALSE(HttpClient(evening.serving->port()).ask("GET", "/menu.json").contains("allergens"));
	CHECK(agent.leave().contains(" 204 "));
}

} // namespace affresco::serving
