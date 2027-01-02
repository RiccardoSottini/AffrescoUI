/// @file
/// A server given what an infrastructure's document says (apps/server/serve): which it can be served from, what it says
/// it doesn't do, and its telemetry sent to a collector beside it.

#include "Collector.hpp"
#include "Infrastructure.hpp"
#include "Serving.hpp"

#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>
#include <affresco/server/Connections.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>

namespace affresco::serving {

namespace {

/// The example's server. @return It.
ServerApp osteria() { return readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria"); }

} // namespace

TEST_CASE("serving: the app's laptop and its container are what their documents say") {
	const ServerApp app = osteria();
	const Infrastructure laptop = infrastructureOf(app, "laptop");
	CHECK(laptop.store.file == app.folder / "osteria.sqlite");
	CHECK(laptop.listen == "127.0.0.1:7420");
	CHECK_FALSE(laptop.allowRemote);
	CHECK_FALSE(laptop.everySecret);
	CHECK(laptop.connections.at("payments") == "https://sandbox.payments.example.com");
	CHECK(laptop.privateHosts == std::set<std::string>{"printer.local"});
	CHECK(laptop.openGraphql);
	CHECK_FALSE(laptop.frozen);

	const Infrastructure container = infrastructureOf(app, "container", "all", {"/data", "/run/secrets"});
	CHECK(container.store.file == "/data/osteria.sqlite");
	CHECK(container.listen == "0.0.0.0:7420");
	CHECK_FALSE(container.allowRemote); // the document asks for it, and only the person who starts it allows it
	CHECK(container.provided->allowRemote);
	CHECK_FALSE(container.openGraphql); // others reach it: registered operations only
	CHECK(container.everySecret);
	CHECK(container.drain == std::chrono::seconds(10));
	CHECK(container.collector.empty()); // http, and on another machine
	REQUIRE(container.notes.size() == 1);
	CHECK(container.notes[0].contains("http://collector:4318"));
}

TEST_CASE("serving: a connection the laptop doesn't provide is refused by name, and no call leaves") {
	const ServerApp app = osteria();
	const auto charge = [&](const Infrastructure& where) -> std::string {
		int status = 0;
		try {
			(void)connectionsOf(where, *app.program)
			    ->call(*app.program, "payments.charge", {{"amount", 100}, {"key", "one"}}, "", status);
		} catch(const server::CallFailed& error) {
			return error.what();
		}
		return "it was answered";
	};
	Infrastructure usual = laptop(std::filesystem::path(AFFRESCOUI_EXAMPLES) / "nowhere", *app.program);
	usual.secret = [](const std::string&) { return "a key"; };
	CHECK(usual.refused.size() == 2);
	CHECK(charge(usual).contains(":connections {:payments {:url"));

	Infrastructure given = infrastructureOf(app, "laptop");
	CHECK(given.refused.empty());
	given.secret = usual.secret;
	given.recorded["payments"] = app.folder / "infrastructure/cases/payments.answers.lisp";
	CHECK(charge(given) == "it was answered");

	usual.exchange = [](const server::OutgoingCall&) { return server::Reply{.status = 200, .body = "{}"}; };
	CHECK(charge(usual) == "it was answered"); // what answers every call here, such as --answers
}

TEST_CASE("serving: a model is reached the way other systems are, so nothing leaves where answers are read") {
	const ServerApp app = osteria();
	Infrastructure given = laptop(std::filesystem::path(AFFRESCOUI_EXAMPLES) / "nowhere", *app.program);
	CHECK(modelOf(given, *app.program) == nullptr); // a laptop that names none
	given.modelUrl = "http://127.0.0.1:1";
	std::vector<std::string> sent;
	given.exchange = [&sent](const server::OutgoingCall& call) {
		sent.push_back(call.url);
		return server::Reply{.status = 200, .body = R"({"choices":[{"message":{"content":"Carbonara."}}]})"};
	};
	const auto model = modelOf(given, *app.program);
	REQUIRE(model);
	CHECK(model->answer({.said = {}}).text == "Carbonara.");
	CHECK(sent == std::vector<std::string>{"http://127.0.0.1:1/v1/chat/completions"});
}

TEST_CASE("serving: what can't be served from here is refused by name") {
	const ServerApp app = osteria();
	const auto why = [&](const std::string& name, const std::string& process = "",
	                     const std::vector<std::filesystem::path>& outside = {}) -> std::string {
		try {
			(void)infrastructureOf(app, name, process, outside);
		} catch(const std::runtime_error& error) {
			return error.what();
		}
		return "";
	};
	CHECK(why("memory").contains("in the same process"));
#ifdef AFFRESCOUI_WITH_POSTGRES
	CHECK(why("aws", "web").contains("no address this build can sign in to"));
#else
	CHECK(why("aws", "web").contains("can't use yet. A store can be written as one of: sqlite, memory"));
	CHECK(why("aws").contains("main is a PostgreSQL there")); // what no --process would help
#endif
	CHECK(why("gcp").contains("no adapter for Google Cloud"));
	CHECK(why("nowhere").contains("it has laptop, memory, container"));
	CHECK(why("container").contains("--outside /data --outside /run/secrets"));
	CHECK(why("container", "kitchen", {"/data", "/run/secrets"}).contains("no process called \"kitchen\""));
}

TEST_CASE("serving: telemetry goes to a collector on this machine or over TLS, and to no other") {
	CHECK(mayCollect("https://collector.example.com"));
	CHECK(mayCollect("http://127.0.0.1:4318"));
	CHECK_FALSE(mayCollect("http://collector:4318"));
	CHECK_FALSE(mayCollect("collector:4318"));

	const auto routes = std::make_shared<http::Router>();
	std::atomic<int> logs = 0;
	routes->add({.method = "POST", .path = "/v1/logs", .handler = [&logs](const http::Call& call) {
		             if(call.body.contains("The oven is hot.")) ++logs;
		             return http::textAnswer(200, "application/json", "{}");
	             }});
	const http::Server collector(routes, {.listen = "127.0.0.1:0"});
	const auto sink = openCollector("http://127.0.0.1:" + std::to_string(collector.port()) + "/", "osteria");
	telemetry::LogLine line;
	line.unixNanos = 1;
	line.message = "The oven is hot.";
	sink->line(line);
	sink->flush(1'000'000'000);
	CHECK(logs == 1);
	CHECK(sink->counts().sent == 1);
}

} // namespace affresco::serving
