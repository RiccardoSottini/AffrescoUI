/// @file
/// An infrastructure drawn as a picture.

#include "Infrastructures.hpp"

#include <affresco/infrastructure/Map.hpp>

#include <doctest/doctest.h>

#include <string>

using namespace affresco;
using namespace affresco::infrastructure::test;

namespace {

/// Whether a map has a line, whatever its indent. @param map It. @param line The line. @return Whether it has.
bool has(const std::string& map, const std::string& line) {
	const bool found = map.contains(line + "\n");
	if(!found) MESSAGE(line << " isn't in\n" << map);
	return found;
}

} // namespace

TEST_CASE("infrastructure: the first cloud's map shows who comes in, what runs, what it reaches and what is called") {
	const std::string map = infrastructure::mapOf(example("aws"), *server::test::osteria());
	CHECK(map.starts_with("%%{init: "));
	CHECK(has(map, "subgraph infrastructure[\"Infrastructure: aws, eu-south-1\"]"));
	CHECK(has(map, "subgraph process_web[\"process web: 2 to 12\"]"));
	CHECK(has(map, "web_web[\"clients, graphql, http, live, mcp\"]"));
	CHECK(has(map, "workers_work[\"printTicket, settleBill\"]"));
	CHECK(has(map, "resource_tickets[(\"<b>tickets</b><br/>a queue of SQS, in order within a table\")]"));
	CHECK(has(map, "resource_main[(\"<b>main</b><br/>a PostgreSQL (aurora)<br/>and in it: bus\")]"));
	CHECK(has(map, "    role_guest --> entry_front"));
	CHECK(has(map, "    route_paymentHook --> entry_front"));
	CHECK(has(map, "    entry_front --> web_web"));
	CHECK(has(map, "    web_web --> resource_tickets"));
	CHECK(has(map, "    resource_tickets --> workers_work"));
	CHECK(has(map, "    workers_work --> connection_printer"));
	CHECK(has(map, "    jobs_jobs --> resource_main"));
	CHECK(has(map, "    jobs_jobs -.-> resource_telemetry"));
	CHECK(map.find("web_web --> connection_") == std::string::npos); // only the workers call out
	CHECK(map.find("jobs_jobs --> resource_photos") == std::string::npos);
	CHECK(map == infrastructure::mapOf(example("aws"), *server::test::osteria()));
}

TEST_CASE("infrastructure: a laptop's map folds what is kept in the store into it") {
	const std::string map = infrastructure::mapOf(example("laptop"), *server::test::osteria());
	CHECK(has(map, "resource_main[(\"<b>main</b><br/>a SQLite file<br/>and in it: tickets, bus, telemetry\")]"));
	CHECK(map.find("resource_tickets") == std::string::npos);
	CHECK(has(map, "entry_local[\"<b>local</b><br/>127.0.0.1:7420\"]"));
}
