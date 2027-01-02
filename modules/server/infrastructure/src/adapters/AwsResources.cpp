/// @file
/// The server's resources on AWS, and what may be done with each (AwsConfiguration.hpp).

#include "AwsConfiguration.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace affresco::infrastructure {

namespace {

/// What a store's `:size` is: a machine of Aurora's, and one of RDS's.
struct Size {
	std::string_view name;   ///< `small`.
	std::string_view aurora; ///< Aurora's.
	std::string_view rds;    ///< RDS's.
	int gigabytes;           ///< RDS's disk, to begin with; Aurora's grows by itself.
};
/// They, the smallest first.
constexpr std::array sizes = {Size{"small", "db.t4g.medium", "db.t4g.small", 20},
                              Size{"medium", "db.r7g.large", "db.m7g.large", 100},
                              Size{"large", "db.r7g.2xlarge", "db.m7g.2xlarge", 500}};
/// How many days CloudWatch can keep lines for.
constexpr std::array<std::int64_t, 14> logDays = {1, 3, 5, 7, 14, 30, 60, 90, 120, 150, 180, 365, 731, 1827};
constexpr int defaultTries = 5; ///< The tries of a worker that says none.

} // namespace

void AwsConfiguration::addResource(const Resource& resource) {
	if(resource.kind.empty()) return;
	if(resource.product == "postgres") addPostgres(resource);
	if(resource.product == "sqs") addQueue(resource);
	if(resource.product == "s3") addBucket(resource);
	if(resource.kind == "telemetry") addLogs(resource);
}

void AwsConfiguration::addPostgres(const Resource& resource) {
	const std::string from = "/resources/" + resource.name;
	const bool aurora = resource.is.value("product", "aurora") == "aurora";
	const std::string type = aurora ? "aws_rds_cluster" : "aws_db_instance";
	const char* identifier = aurora ? "cluster_identifier" : "identifier";
	if(resource.existing) {
		const char* key = aurora ? "cluster_identifier" : "db_instance_identifier";
		return addData(type, resource.name, {{key, named(resource.name)}});
	}
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	const auto size = std::ranges::find(sizes, resource.is.value("size", "small"), &Size::name);
	const Size& chosen = size == sizes.end() ? sizes.front() : *size;
	const std::int64_t copies = std::clamp<std::int64_t>(resource.is.value("copies", std::int64_t{1}), 1, 15);
	add("aws_db_subnet_group", resource.name, from,
	    {{"name", named(resource.name)}, {"subnet_ids", "${aws_subnet.main[*].id}"}});
	json body = {{identifier, named(resource.name)},
	             {"engine", aurora ? "aurora-postgresql" : "postgres"},
	             {aurora ? "database_name" : "db_name", "affrescoui"},
	             {aurora ? "master_username" : "username", "affrescoui"},
	             {"manage_master_user_password", true}, // the provider makes it and keeps it: nobody reads it here
	             {"iam_database_authentication_enabled", true},
	             {"storage_encrypted", true},
	             {"db_subnet_group_name", "${aws_db_subnet_group." + resource.name + ".name}"},
	             {"vpc_security_group_ids", json::array({"${aws_security_group.stores.id}"})},
	             {"backup_retention_period", std::min<std::int64_t>(limitDays("backups", "keep", 7), 35)},
	             {"copy_tags_to_snapshot", true},
	             {"deletion_protection", true},
	             {"skip_final_snapshot", false},
	             {"final_snapshot_identifier", named(resource.name) + "-last"}};
	if(!aurora) {
		body["instance_class"] = chosen.rds;
		body["allocated_storage"] = chosen.gigabytes;
		body["multi_az"] = copies > 1;
	}
	add(type, resource.name, from, std::move(body));
	if(!aurora) return;
	add("aws_rds_cluster_instance", resource.name, from,
	    {{"count", copies},
	     {"identifier", named(resource.name) + "-${count.index}"},
	     {"cluster_identifier", "${aws_rds_cluster." + resource.name + ".id}"},
	     {"engine", "${aws_rds_cluster." + resource.name + ".engine}"},
	     {"instance_class", chosen.aurora}});
}

void AwsConfiguration::addQueue(const Resource& resource) {
	const std::string from = "/resources/" + resource.name;
	const bool fifo = resource.is.value("fifo", false);
	const std::string ending = fifo ? ".fifo" : ""; // SQS wants it in the name
	if(resource.existing) return addData("aws_sqs_queue", resource.name, {{"name", named(resource.name) + ending}});
	std::int64_t tries = defaultTries;
	for(const server::Definition* worker : program_.all("defworker"))
		if(worker->options.value("from", "") == resource.name)
			tries = std::max<std::int64_t>(worker->options.value("tries", std::int64_t{defaultTries}), 1);
	json queue = {{"name", named(resource.name) + ending},
	              {"sqs_managed_sse_enabled", true},
	              {"message_retention_seconds", 14 * 86400}}; // the longest there is
	if(fifo) queue["fifo_queue"] = true;
	json aside = queue;
	aside["name"] = named(resource.name) + "-aside" + ending;
	queue["visibility_timeout_seconds"] = 60;
	queue["redrive_policy"] = "${jsonencode({ deadLetterTargetArn = aws_sqs_queue." + resource.name +
	                          "_aside.arn, maxReceiveCount = " + std::to_string(tries) + " })}";
	add("aws_sqs_queue", resource.name + "_aside", from, std::move(aside));
	add("aws_sqs_queue", resource.name, from, std::move(queue));
}

void AwsConfiguration::addBucket(const Resource& resource) {
	const std::string from = "/resources/" + resource.name;
	const std::string bucket = resource.is.value("bucket", named(resource.name));
	if(resource.existing) return addData("aws_s3_bucket", resource.name, {{"bucket", bucket}});
	const std::string id = "${aws_s3_bucket." + resource.name + ".id}";
	add("aws_s3_bucket", resource.name, from, {{"bucket", bucket}});
	add("aws_s3_bucket_public_access_block", resource.name, from,
	    {{"bucket", id},
	     {"block_public_acls", true},
	     {"block_public_policy", true},
	     {"ignore_public_acls", true},
	     {"restrict_public_buckets", true}});
	add("aws_s3_bucket_versioning", resource.name, from,
	    {{"bucket", id}, {"versioning_configuration", {{"status", "Enabled"}}}});
	add("aws_s3_bucket_lifecycle_configuration", resource.name,
	    from, // a file taken away is set aside as an old version
	    {{"depends_on", json::array({"aws_s3_bucket_versioning." + resource.name})},
	     {"bucket", id},
	     {"rule",
	      {{"id", "aside"},
	       {"status", "Enabled"},
	       {"filter", json::object()},
	       {"noncurrent_version_expiration", {{"noncurrent_days", limitDays("delete", "after", 7)}}}}}});
}

void AwsConfiguration::addLogs(const Resource& resource) {
	const std::int64_t days = resource.keepMs == 0 ? 30 : std::max<std::int64_t>(resource.keepMs / 86'400'000, 1);
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	const auto kept = std::ranges::lower_bound(logDays, days);
	add("aws_cloudwatch_log_group", "main", "/resources/telemetry",
	    {{"name", "/affrescoui/" + program_.server().name},
	     {"retention_in_days", kept == logDays.end() ? logDays.back() : *kept}});
}

void AwsConfiguration::addSecrets() {
	for(const server::Definition* secret : program_.all("defsecret"))
		add("aws_secretsmanager_secret", secret->name,
		    "/secrets/" + secret->name, // its value is the owner's to put there
		    {{"name", named(secret->name)}, {"recovery_window_in_days", daysAside()}});
}

void AwsConfiguration::allow(const Resource& resource, const std::set<std::string>& rights, json& statements) {
	const auto let = [&](json actions, json on) {
		statements.push_back({{"Effect", "Allow"}, {"Action", std::move(actions)}, {"Resource", std::move(on)}});
	};
	if(resource.product == "sqs") {
		const std::string queue = of(resource, "aws_sqs_queue", "arn");
		if(rights.contains("send")) let(json::array({"sqs:SendMessage"}), queue);
		if(rights.contains("receive"))
			let({"sqs:ReceiveMessage", "sqs:DeleteMessage", "sqs:ChangeMessageVisibility", "sqs:GetQueueAttributes"},
			    queue);
	}
	if(resource.product == "s3") {
		json actions = json::array();
		if(rights.contains("read")) actions.push_back("s3:GetObject");
		if(rights.contains("write")) actions.insert(actions.end(), {"s3:PutObject", "s3:DeleteObject"});
		let(std::move(actions), of(resource, "aws_s3_bucket", "arn") + "/*");
	}
	if(resource.product == "postgres") {
		const bool aurora = resource.is.value("product", "aurora") == "aurora";
		const std::string id = of(resource, aurora ? "aws_rds_cluster" : "aws_db_instance",
		                          aurora ? "cluster_resource_id" : "resource_id");
		let(json::array({"rds-db:connect"}), "arn:aws:rds-db:*:*:dbuser:" + id + "/affrescoui");
	}
	if(resource.product == "model" && rights.contains("ask"))
		let({"bedrock:InvokeModel", "bedrock:InvokeModelWithResponseStream"}, "arn:aws:bedrock:*::foundation-model/*");
	if(resource.kind == "telemetry") // tracing takes no narrower resource
		let({"xray:PutTraceSegments", "xray:PutTelemetryRecords", "xray:GetSamplingRules", "xray:GetSamplingTargets"},
		    "*");
}

} // namespace affresco::infrastructure
