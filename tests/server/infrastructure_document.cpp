/// @file
/// An infrastructure's document: read, checked against its server, and what each process may reach.

#include "Infrastructures.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <string>

using namespace affresco;
using namespace affresco::infrastructure;
using namespace affresco::infrastructure::test;

namespace {

/// Whether a text says something. @param text It. @param part What. @return Whether it does.
bool says(const std::string& text, const std::string& part) {
	const bool found = text.contains(part);
	if(!found) MESSAGE(text);
	return found;
}
/// The names of what a grant lets a process do with a resource. @param grant It. @param name The resource.
/// @return `read write`.
std::string rights(const Grant& grant, const std::string& name) {
	const auto found = grant.resources.find(name);
	std::string all;
	if(found != grant.resources.end())
		for(const std::string& right : found->second) all += (all.empty() ? "" : " ") + right;
	return all;
}

TEST_CASE("infrastructure: no text holds an expression that a provider's tool would work out") {
	const auto photos = [](const std::string& bucket) {
		return refusal(changed(
		    {{"photos", std::format(R"((defresource photos "Pictures." :is (s3 :bucket "{}")))", bucket)}}, "aws"));
	};
	CHECK(photos("osteria-photos").empty());
	CHECK(photos("${file(1)}").contains("only itself"));
	CHECK(photos("%{if true}x%{endif}").contains("only itself"));
	CHECK(refusal(changed({{"local", R"((defentry local "${path.cwd}" :listen "127.0.0.1:7420"))"}}))
	          .contains("only itself"));
}

} // namespace

TEST_CASE("infrastructure: the example's laptop, memory, container and first cloud are built") {
	for(const char* name : {"laptop", "memory", "container", "aws"}) {
		CAPTURE(name);
		const Infrastructure one = example(name);
		CHECK(one.name() == name);
		CHECK(one.document()["format"] == json(infrastructureFormat));
		CHECK(one.resources().size() == 6);
		CHECK(one.resources().back().name == "telemetry");
		CHECK(one.warnings().empty());
		CHECK(one.changes() == "live");
	}
}

TEST_CASE("infrastructure: values shared by several are read from the file they require") {
	const Infrastructure aws = example("aws");
	CHECK(aws.provider() == "aws");
	CHECK(aws.document()["limits"]["cost"]["month"] == 400);
	CHECK(aws.document()["permissions"]["ask"][0] == "agent(/processes)");
	const Rollout rollout = server::test::the(aws.rollout());
	CHECK(rollout.steps == std::vector<int>{5, 25, 100});
	CHECK(rollout.holdMs == 600'000);
	CHECK(aws.objectives() == std::vector<std::string>{"ordersAnswerFast", "ticketsDontWait"});
	const Expectation& fast = aws.expectations().at("ordersAnswerFast");
	CHECK(fast.about == "Ninety-nine orders in a hundred are answered within 300 ms.");
	CHECK(fast.always == json::array({"<=", {{"read", "p99.placeOrder"}}, 300}));
	CHECK(aws.expectations().at("ticketsDontWait").always ==
	      json::array({"<", json::array({"oldest", {{"read", "tickets"}}}), 60000}));
	CHECK(aws.processes().front().growsOn == "connections");
	CHECK(aws.processes()[1].growsOn == "waiting tickets");
	CHECK(aws.outputs().front().from == "front");
}

TEST_CASE("infrastructure: a provider without an adapter is refused by name") {
	CHECK(says(refusal(readInfrastructure(fileOf("gcp"))),
	           "there is no adapter for Google Cloud yet: this build has aws"));
	CHECK(says(refusal(readInfrastructure(fileOf("azure"))), "there is no adapter for Azure yet"));
}

TEST_CASE("infrastructure: a resource the server uses can't be left out, and one it doesn't use is reported") {
	CHECK(says(refusal(changed({{"tickets", ""}})),
	           "it leaves out tickets, a queue the server uses: Orders waiting to be printed"));
	const Infrastructure more(changed({{"extra", R"((defresource extra "Nobody's." :is (folder "extra")))"}}),
	                          *server::test::osteria());
	REQUIRE(more.warnings().size() == 1);
	CHECK(more.warnings().front().message == "the server uses no resource called extra");
	CHECK(more.warnings().front().definition == "extra");
}

TEST_CASE("infrastructure: a product that can't keep the promise asked for is refused, and the promise named") {
	const std::string plain =
	    refusal(changed({{"tickets", "(defresource tickets \"A plain queue.\"\n  :is (sqs))"}}, "aws"));
	CHECK(says(plain,
	           "the server asks of tickets that each table's messages come in order (:orderBy table), and it is a "
	           "plain queue, which keeps no order: say :fifo true"));
	CHECK(says(plain, "aws.infrastructure.lisp: line "));
	CHECK(says(refusal(changed({{"tickets", R"((defresource tickets "A broker." :is (amqp)))"}})),
	           "keeps no order without its sessions"));
	CHECK(says(refusal(changed({{"tickets", R"((defresource tickets "A folder." :is (folder "x")))"}})),
	           "tickets is a queue to the server, and a folder can't be one"));
	CHECK(says(refusal(changed({{"tickets", R"((defresource tickets "A table." :is (table :in photos)))"}})),
	           "there is no store called photos"));
	CHECK(says(refusal(changed({{"tickets", R"((defresource tickets "SQS." :is (sqs :fifo true)))"}})),
	           "there is no product called sqs, without a :provider"));
	CHECK(says(refusal(changed({{"main", R"((defresource main "X." :is (postgres :product cloud-sql)))"}}, "aws")),
	           "aws has no \"postgres\" called cloud-sql: it is aurora or rds"));
}

TEST_CASE("infrastructure: one file has one writer, and everything of the server runs somewhere") {
	CHECK(says(refusal(changed({{"all", "(defprocess all \"All.\" :runs [web workers jobs] :count [1 3])"}})),
	           "main is one file, which one process writes, and there may be 3"));
	CHECK(
	    says(refusal(changed({{"all", "(defprocess all \"All.\" :runs [web workers])"}})), "no process runs closeDay"));
	CHECK(says(refusal(changed({{"all", "(defprocess all \"All.\" :runs [web workers jobs sweep])"}})),
	           "it runs sweep, which is no binding, worker, workflow or job of the server"));
	const Infrastructure without(changed({{"all", ""}}), *server::test::osteria());
	REQUIRE(without.processes().size() == 1);
	CHECK(without.processes().front().jobs == std::vector<std::string>{"closeDay"});
	CHECK(without.document()["processes"].contains("all"));
}

TEST_CASE("infrastructure: the entry, the limits, the permissions and the secrets are checked") {
	const auto top = [](const std::string& keys) {
		return refusal(changed({{"laptop", "(definfrastructure laptop \"L.\" " + keys + ")"}}));
	};
	CHECK(says(top(""), "it needs :secrets: the server has paymentsKey"));
	CHECK(says(top(":secrets (file \"s\") :limits {:delete {:after \"soon\"}}"), ":limits :delete :after is a length"));
	CHECK(says(top(":secrets (file \"s\") :limits {:rows 3}"), ":limits has no key :rows"));
	CHECK(says(top(":secrets (file \"s\") :permissions {:reviewers [boss]}"), "names boss, which is no role"));
	CHECK(says(top(":secrets (file \"s\") :connections {:bank {:url \"https://a.example\"}}"), "names bank"));
	CHECK(says(top(":secrets (file \"s\") :connections {:payments {:url \"http://a.example\"}}"), "without https"));
	CHECK(says(top(":secrets (file \"s\") :changes sometimes"), ":changes is live or frozen"));
	CHECK(says(top(":secrets (file \"s\") :clock (fixed \"2027-01-15T19:30:00Z\")"), "for records in memory"));
	CHECK(says(top(":secrets (store :product vault)"), "there is no :provider"));
	CHECK(says(top(":secrets (file \"s\") :speed 3"), "has no key :speed"));
	const auto entry = [](const std::string& keys) {
		return refusal(changed({{"local", "(defentry local \"E.\" " + keys + ")"}}));
	};
	CHECK(says(entry(":listen \"7420\""), ":listen is an address and a port"));
	CHECK(says(entry(":listen \"127.0.0.1:1\" :loopback true"), "one of :listen, :balancer and :loopback"));
	CHECK(says(entry(":listen \"127.0.0.1:1\" :idle \"60\""), ":idle is a length of time"));
	CHECK(says(entry(":balancer (http :product alb) :host \"a.example\""), "there is no :provider"));
	const Infrastructure open(changed({{"local", R"((defentry local "E." :listen "0.0.0.0:7420"))"}}),
	                          *server::test::osteria());
	REQUIRE(open.warnings().size() == 1);
	CHECK(says(open.warnings().front().message, "without a certificate"));
}

TEST_CASE("infrastructure: a rule's test reads what the server is measured by") {
	const auto rule = [](const std::string& on, const std::string& test) {
		return refusal(changed({{"r", "(defrule r \"R.\" :on " + on + " :always " + test + ")"}}));
	};
	CHECK(rule("server", "(and (< p95.watch 200) (not (> (waiting tickets) 50)))").empty());
	CHECK(rule("rollout", "(<= new.failed (* old.failed 1.1))").empty());
	CHECK(says(rule("server", "(< p95.placeOrders 200)"), "no query and no command called placeOrders"));
	CHECK(says(rule("server", "(< new.failed 1)"), "new and old are a rollout's"));
	CHECK(says(rule("rollout", "(< failed 1)"), "a rollout compares new with old"));
	CHECK(says(rule("server", "(< (oldest photos) \"60s\")"), "no such queue"));
	CHECK(says(rule("server", "(+ 1 2)"), ":always is a test"));
	CHECK(says(rule("server", "(shell \"rm\")"), "a test uses < <="));
	CHECK(says(rule("places", "(< failed 1)"), ":on is rollout or server"));
}

TEST_CASE("infrastructure: each process is granted what it runs reaches, and nothing else") {
	const Infrastructure aws = example("aws");
	const Grant& web = aws.grants().at("web");
	const Grant& workers = aws.grants().at("workers");
	const Grant& jobs = aws.grants().at("jobs");
	CHECK(rights(web, "main") == "read write");
	CHECK(rights(web, "tickets") == "send"); // placeOrder leaves a ticket
	CHECK(rights(web, "photos") == "read write");
	CHECK(rights(web, "assistant") == "ask");
	CHECK(rights(web, "bus") == "receive send");
	CHECK(web.operations.empty());                              // never the printer
	CHECK(web.secrets == std::set<std::string>{"paymentsKey"}); // the hook's signature
	CHECK(rights(workers, "tickets") == "receive send");        // a receipt is printed too
	CHECK(workers.operations == std::set<std::string>{"payments.charge", "payments.refund", "printer.print"});
	CHECK(workers.secrets == std::set<std::string>{"paymentsKey"});
	CHECK(rights(workers, "photos").empty());
	CHECK(rights(jobs, "photos").empty()); // closing the day needs no picture
	CHECK(rights(jobs, "tickets").empty());
	CHECK(jobs.secrets.empty());
	CHECK(rights(jobs, "telemetry") == "write");
	const server::Program& program = *server::test::osteria();
	const Grant order = reachOf(program, program.commands().at("placeOrder"));
	CHECK(order.resources.size() == 3); // main, tickets and bus
	CHECK(order.resources.contains("bus"));
}

TEST_CASE("infrastructure: a text that isn't UTF-8 is refused") {
	CHECK(refusal(changed({{"broken", "(def broken \"\x91\")"}})).contains("aren't UTF-8"));
}

TEST_CASE("infrastructure: an app with no file for it has a laptop and a memory of its own") {
	const server::Program& program = *server::test::osteria();
	for(const char* name : {"laptop", "memory"}) {
		CAPTURE(name);
		const Infrastructure usual(usualInfrastructure(name, program), program);
		CHECK(usual.warnings().empty());
		CHECK(usual.changes() == "live");
		CHECK(usual.resources().size() == 6);
	}
	CHECK(usualInfrastructure("aws", program).is_null());
}

TEST_CASE("infrastructure: a source that isn't one is refused, with where") {
	CHECK(says(refusal(json::object()), "this isn't an infrastructure"));
	CHECK(says(refusal(changed({{"laptop", ""}})), "one definfrastructure"));
	CHECK(says(refusal(changed({{"x", "(defquery x \"X.\" :from orders)"}})), "isn't a word of an infrastructure"));
	CHECK(says(refusal(changed({{"x", "(defresource x)"}})), "every definition has a sentence"));
	CHECK(says(
	    refusal(changed({{"a", "(def a b)"}, {"b", "(def b a)"}, {"p", "(defprocess p \"P.\" :runs [web] :count a)"}})),
	    "or names itself"));
	CHECK(says(refusal(changed({{"p", "(defprocess p \"P.\" :runs [~(web)])"}})), "holds no code"));
	CHECK_THROWS_AS((void)readInfrastructure(fileOf("nowhere")), ProgramError);
}
