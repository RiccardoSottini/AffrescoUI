/// @file
/// A contract as OpenAPI: its paths, its schemas, and that the same contract gives the same text (RFC 0009
/// section 6.1).

#include "Osteria.hpp"

#include <affresco/contract/OpenApi.hpp>

#include <functional>

using namespace affresco;
using namespace affresco::contract;
using server::test::osteria;

TEST_CASE("a query is a GET, a command a POST, a topic a stream") {
	const json api = openApiOf(contractOf(*osteria(), "guest"));
	CHECK(api["openapi"] == "3.2.0");
	CHECK(api["info"]["title"] == "Osteria, for the role guest");
	CHECK(api["info"]["version"] == "c1");
	std::vector<std::string> paths;
	for(const auto& [path, operations] : api["paths"].items()) {
		REQUIRE(operations.size() == 1);
		paths.push_back(operations.begin().key() + " " + path);
	}
	CHECK(paths == std::vector<std::string>{"get /api/menu", "get /api/tableOrder", "post /api/cancelLine",
	                                        "post /api/payBill", "post /api/placeOrder", "get /api/topics/lineReady",
	                                        "get /api/nodes/{id}", "post /api/undo/{token}", "post /api/ask"});
	const json& course = api["paths"]["/api/menu"]["get"]["parameters"][0];
	CHECK(course == json::parse(R"({"name":"course","in":"query","description":"Only this course.",
		"schema":{"type":"string","enum":["starter","main","dessert","drink"]}})"));
	const json& dish = api["components"]["schemas"]["Dish"];
	CHECK(dish["required"] == json::parse(R"(["id","name","course","price"])"));
	CHECK(dish["properties"]["price"] == json{{"description", "In cents."}, {"type", "integer"}});
	CHECK_FALSE(dish["properties"].contains("left"));
}

TEST_CASE("what a command is given, and what a pull gives, are typed") {
	const json api = openApiOf(contractOf(*osteria(), "guest"));
	const json& place = api["paths"]["/api/placeOrder"]["post"];
	const json& lines = place["requestBody"]["content"]["application/json"]["schema"]["properties"]["lines"];
	CHECK(lines["maxItems"] == 40);
	CHECK(lines["items"]["required"] == json::parse(R"(["dish","count"])"));
	CHECK(lines["items"]["properties"]["count"] == json::parse(R"({"type":"integer","minimum":1,"maximum":20})"));
	CHECK(place["description"] ==
	      "It can be taken back. While the kitchen hasn't started any of its lines. Outside the "
	      "server: Prints an order's ticket on the kitchen's printer.");
	CHECK_FALSE(api["paths"]["/api/payBill"]["post"].contains("requestBody"));
	const json& value = api["paths"]["/api/tableOrder"]["get"]["responses"]["200"]["content"]["application/json"]
	                       ["schema"]["properties"]["value"];
	const json& order = value["oneOf"][0];
	CHECK(value["oneOf"][1] == json{{"type", "null"}});
	CHECK(order["properties"]["lines"]["items"]["properties"]["dish"]["oneOf"][0]["properties"].contains("price"));
	CHECK_FALSE(order["properties"].contains("placedAt"));
}

TEST_CASE("every link of the document leads somewhere") {
	for(const char* role : {"guest", "kitchen", "owner"}) {
		const json api = openApiOf(contractOf(*osteria(), role));
		int links = 0;
		const std::function<void(const json&)> follow = [&](const json& part) {
			if(!part.is_structured()) return;
			if(part.is_object() && part.contains("$ref")) {
				++links;
				CHECK(api.contains(json::json_pointer(part["$ref"].get<std::string>().substr(1))));
			}
			for(const json& inner : part) follow(inner);
		};
		follow(api);
		CHECK(links > 10);
	}
}

TEST_CASE("the same contract gives the same document, laid out or minified") {
	const Contract guest = contractOf(*osteria(), "guest");
	const std::string text = writeOpenApi(guest);
	CHECK(text == writeOpenApi(read(write(guest))));
	const std::string small = writeOpenApi(guest, {.path = "/api", .minified = true});
	CHECK(small.size() < text.size());
	CHECK(json::parse(small) == json::parse(text));
	CHECK(openApiOf(guest, "/v1")["paths"].contains("/v1/menu"));
	for(const char* hidden : {"setPrice", "markPaid", "todaysOrders", "paymentsKey", "tickets"})
		CHECK_FALSE(text.contains(hidden));
}
