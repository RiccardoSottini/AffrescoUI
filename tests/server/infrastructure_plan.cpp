/// @file
/// The files a provider's tools apply, and what a change of infrastructure would do.

#include "Infrastructures.hpp"

#include <affresco/infrastructure/Plan.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

using namespace affresco;
using namespace affresco::infrastructure;
using namespace affresco::infrastructure::test;

namespace {

/// The example's server. @return It.
const server::Program& osteriaServer() { return *server::test::osteria(); }

/// What a change to one of the example's would do. @param name It. @param changes The change. @return The plan.
Plan planned(const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) {
	const Infrastructure before = example(name);
	const Infrastructure after(changed(changes, name), osteriaServer());
	const Revision was{before, osteriaServer()};
	return planOf(&was, {after, osteriaServer()});
}
/// What happens to a thing. @param plan The plan. @param address The thing. @return It, or std::nullopt.
std::optional<Change> changeOf(const Plan& plan, const std::string& address) {
	const auto step = std::ranges::find(plan.steps, address, &Step::address);
	return step == plan.steps.end() ? std::nullopt : std::optional(step->change);
}
/// The first cloud's configuration. @return It.
json configuration() {
	const Infrastructure aws = example("aws");
	return json::parse(filesOf(nullptr, {aws, osteriaServer()}).at("main.tf.json"));
}
/// The actions a role is allowed, joined. @param resources The configuration's. @param role `web`. @return They.
std::string actionsOf(const json& resources, const std::string& role) {
	const json policy = json::parse(resources["aws_iam_role_policy"][role]["policy"].get<std::string>());
	return policy.dump();
}

} // namespace

TEST_CASE("infrastructure: the first cloud's configuration follows the document, and nothing in it is a secret") {
	const json all = configuration();
	const json& made = all["resource"];
	CHECK(made["aws_sqs_queue"]["tickets"]["name"] == "osteria-tickets.fifo");
	CHECK(made["aws_sqs_queue"]["tickets"]["fifo_queue"] == true);
	const std::string redrive = made["aws_sqs_queue"]["tickets"]["redrive_policy"];
	CHECK(redrive.find("maxReceiveCount = 5") != std::string::npos); // the worker's :tries
	CHECK(made["aws_rds_cluster_instance"]["main"]["count"] == 2);
	CHECK(made["aws_rds_cluster"]["main"]["backup_retention_period"] == 30);
	CHECK(made["aws_rds_cluster"]["main"]["lifecycle"]["prevent_destroy"] == true);
	CHECK(made["aws_s3_bucket"]["photos"]["bucket"] == "osteria-photos");
	CHECK(made["aws_lb"]["front"]["idle_timeout"] == 60);
	CHECK(made["aws_lb_target_group"]["front_web"]["health_check"]["path"] == "/readyz");
	CHECK(made["aws_ecs_task_definition"].size() == 3);
	CHECK(made["aws_appautoscaling_target"]["web"]["max_capacity"] == 12);
	CHECK_FALSE(made["aws_appautoscaling_target"].contains("jobs"));
	CHECK(all["output"]["address"]["value"] == "${aws_lb.front.dns_name}");
	CHECK(all["provider"]["aws"]["region"] == "eu-south-1");
	CHECK_FALSE(all["provider"]["aws"].contains("access_key"));
	CHECK(all == configuration()); // the same for the same document
}

TEST_CASE("infrastructure: a role on the first cloud holds what its process reaches") {
	const json made = configuration()["resource"];
	const std::string web = actionsOf(made, "web");
	const std::string workers = actionsOf(made, "workers");
	const std::string jobs = actionsOf(made, "jobs");
	CHECK(web.find("sqs:SendMessage") != std::string::npos);
	CHECK(web.find("sqs:ReceiveMessage") == std::string::npos);
	CHECK(web.find("s3:PutObject") != std::string::npos);
	CHECK(web.find("bedrock:InvokeModel") != std::string::npos);
	CHECK(workers.find("sqs:ReceiveMessage") != std::string::npos);
	CHECK(workers.find("s3:") == std::string::npos);
	CHECK(jobs.find("sqs:") == std::string::npos);
	CHECK(jobs.find("s3:") == std::string::npos);
	CHECK(jobs.find("rds-db:connect") != std::string::npos);
	CHECK(actionsOf(made, "web_start").find("aws_secretsmanager_secret.paymentsKey.arn") != std::string::npos);
	CHECK(actionsOf(made, "jobs_start").find("secretsmanager") == std::string::npos);
	const std::string jobsTask = made["aws_ecs_task_definition"]["jobs"]["container_definitions"];
	CHECK(jobsTask.find("AFFRESCOUI_SECRET_") == std::string::npos);
}

TEST_CASE("infrastructure: a first plan creates everything, and the same document again changes nothing") {
	const Infrastructure aws = example("aws");
	const Revision now{aws, osteriaServer()};
	const Plan first = planOf(nullptr, now);
	CHECK(first.count(Change::Create) == first.steps.size());
	CHECK(first.outputs == std::vector<std::string>{"address"});
	CHECK(first.cost == "unknown: this build knows no prices; the limit is 400 EUR a month");
	REQUIRE(first.promises.size() == 1);
	CHECK(first.promises.front().what == ":orderBy table");
	CHECK(first.promises.front().product == "a queue of SQS");
	const Plan again = planOf(&now, now);
	CHECK(again.steps.empty());
	CHECK(again.gained.empty());
	CHECK(again.outputs.empty());
	CHECK(again.text().starts_with("nothing would be made, changed or taken away\n"));
}

TEST_CASE("infrastructure: a plan says what is changed, made anew and gained") {
	const Plan more = planned("aws", {{"photos", R"((defresource photos "Elsewhere." :is (s3 :bucket "other")))"}});
	CHECK(changeOf(more, "aws_s3_bucket.photos") == Change::Replace);
	CHECK(more.text().find("it keeps records, which nothing moves") != std::string::npos);
	CHECK(more.gained.empty());
	const Plan idle = planned(
	    "aws", {{"front", "(defentry front \"A longer wait.\" :balancer (http :product alb) :host \"osteria.example\" "
		                  ":tls managed :health \"/readyz\" :idle \"120s\" :drain \"30s\")"}});
	REQUIRE(idle.steps.size() == 1);
	CHECK(idle.steps.front().change == Change::Update);
	CHECK(idle.steps.front().differs == std::vector<std::string>{"/idle_timeout"});
	CHECK(idle.outputs.empty());
	json source = readInfrastructure(fileOf("aws"));
	json& shared = source["program"]["cloud.lisp"];
	shared["web"] = "(defprocess web \"Answers.\" :runs [live http graphql mcp clients printTicket] :count [2 12] "
	                ":grow {:on connections :per 2000})";
	const Infrastructure before = example("aws");
	const Infrastructure after(source, osteriaServer());
	const Revision was{before, osteriaServer()};
	const Plan plan = planOf(&was, {after, osteriaServer()});
	CHECK(plan.gained == std::vector<Right>{{"web", "printer.print", "call"}, {"web", "tickets", "receive"}});
	CHECK(changeOf(plan, "aws_iam_role_policy.web") == Change::Update);
	CHECK(plan.toJson()["rights"]["gained"][0]["on"] == "printer.print");
}

TEST_CASE("infrastructure: what keeps records is set aside when it goes, and the tool is told to leave it") {
	const Infrastructure before = example("aws");
	const Infrastructure after(
	    changed({{"tickets", R"((defresource tickets "A table." :is (table :in main)))"}}, "aws"), osteriaServer());
	const Revision was{before, osteriaServer()};
	const Plan plan = planOf(&was, {after, osteriaServer()});
	CHECK(changeOf(plan, "aws_sqs_queue.tickets") == Change::Aside);
	CHECK(plan.count(Change::Destroy) == 1); // the workers' growth, which counted the queue
	const auto files = filesOf(&was, {after, osteriaServer()});
	const json aside = json::parse(files.at("aside.tf.json"));
	CHECK(aside["removed"][0]["lifecycle"]["destroy"] == false);
	CHECK(aside["removed"].size() == 2); // the queue, and the one its failures are in
	CHECK(files.at("main.tf.json").find("aws_sqs_queue") == std::string::npos);
}

TEST_CASE("infrastructure: the container's Compose file has the volume, the secret and the copies") {
	const Infrastructure container = example("container");
	const auto files = filesOf(nullptr, {container, osteriaServer()});
	const std::string& file = files.at("compose.yaml");
	const auto has = [&](const std::string& part) {
		const bool found = file.contains(part);
		if(!found) MESSAGE(part << " isn't in\n" << file);
		return found;
	};
	CHECK(has("\nname: \"osteria\"\n"));
	CHECK(has("\n  all:\n    image: \"affrescoui-serve\"\n"));
	CHECK(has("command: "
	          "[\"serve\",\"/app\",\"--infrastructure\",\"container\",\"--process\",\"all\",\"--outside\",\"/data\","
	          "\"--outside\",\"/run/secrets\",\"--allow-remote\",\"--url\",\"${APP_URL:-}\"]"));
	CHECK(has("ports: [\"127.0.0.1:7420:7420\"]"));
	CHECK(has("secrets: [\"paymentsKey\"]"));
	CHECK(has("\n  paymentsKey:\n    file: \"./secrets/paymentsKey\""));
	CHECK(has("\n  main-copies:\n    image: \"litestream/litestream:0.3.13\""));
	CHECK(has("\nvolumes:\n  data: {}"));
	CHECK(filesOf(nullptr, {example("laptop"), osteriaServer()}).empty()); // a laptop needs nothing made
	const Infrastructure laptop = example("laptop");
	CHECK(planOf(nullptr, {laptop, osteriaServer()}).steps.empty());
}

TEST_CASE("infrastructure: the files, written where the tools that read them can be tried" *
          doctest::skip(!std::getenv("AFFRESCOUI_INFRASTRUCTURE_OUT"))) { // NOLINT(concurrency-mt-unsafe): only read
	const std::filesystem::path out(std::getenv("AFFRESCOUI_INFRASTRUCTURE_OUT")); // NOLINT(concurrency-mt-unsafe)
	for(const char* name : {"aws", "container"}) {
		std::filesystem::create_directories(out / name);
		const Infrastructure one = example(name);
		for(const auto& [file, text] : filesOf(nullptr, {one, osteriaServer()}))
			std::ofstream(out / name / file) << text;
	}
}
