/// @file
/// The configuration's frame: its things, its settings and its files (AwsConfiguration.hpp).

#include "AwsConfiguration.hpp"

#include "../Durations.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace affresco::infrastructure {

namespace {

constexpr std::int64_t dayMs = 86'400'000; ///< A day.

/// The arguments of a type that can't change without making it anew.
struct Fixed {
	std::string_view type;                      ///< The type.
	std::array<std::string_view, 4> names = {}; ///< The arguments; "" for no more.
};
/// They, by type.
constexpr std::array fixedOf = {Fixed{"aws_vpc", {"cidr_block"}},
                                Fixed{"aws_subnet", {"cidr_block", "vpc_id", "availability_zone"}},
                                Fixed{"aws_security_group", {"name", "vpc_id"}},
                                Fixed{"aws_lb", {"name", "internal", "load_balancer_type"}},
                                Fixed{"aws_lb_target_group", {"name", "port", "protocol", "target_type"}},
                                Fixed{"aws_acm_certificate", {"domain_name"}},
                                Fixed{"aws_rds_cluster", {"cluster_identifier", "engine", "master_username"}},
                                Fixed{"aws_rds_cluster_instance", {"identifier", "engine"}},
                                Fixed{"aws_db_instance", {"identifier", "engine", "username"}},
                                Fixed{"aws_db_subnet_group", {"name"}},
                                Fixed{"aws_sqs_queue", {"name", "fifo_queue"}},
                                Fixed{"aws_s3_bucket", {"bucket"}},
                                Fixed{"aws_secretsmanager_secret", {"name"}},
                                Fixed{"aws_cloudwatch_log_group", {"name"}},
                                Fixed{"aws_iam_role", {"name"}},
                                Fixed{"aws_ecs_cluster", {"name"}},
                                Fixed{"aws_ecs_service", {"name", "cluster"}}};

/// The types that hold what people wrote.
constexpr std::array<std::string_view, 5> keepers = {"aws_rds_cluster", "aws_db_instance", "aws_sqs_queue",
                                                     "aws_s3_bucket", "aws_secretsmanager_secret"};

} // namespace

AwsConfiguration::AwsConfiguration(const Infrastructure& infrastructure, const server::Program& program)
    : infrastructure_(infrastructure), program_(program) {
	addNetwork();
	addSecrets();
	for(const Resource& resource : infrastructure_.resources()) addResource(resource);
	for(const Entry& entry : infrastructure_.entries())
		if(!entry.balancer.is_null()) addEntry(entry);
	for(const Process& process : infrastructure_.processes()) addProcess(process);
	addOutputs();
}

Thing& AwsConfiguration::add(const std::string& type, const std::string& name, const std::string& from, json body) {
	Thing thing{type + "." + name, from, std::move(body), {}, std::ranges::contains(keepers, std::string_view(type))};
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	if(const auto fixed = std::ranges::find(fixedOf, std::string_view(type), &Fixed::type); fixed != fixedOf.end())
		for(const std::string_view one : fixed->names)
			if(!one.empty()) thing.fixed.emplace_back(one);
	if(thing.keepsRecords) thing.body["lifecycle"] = {{"prevent_destroy", true}};
	return things_.emplace_back(std::move(thing));
}

void AwsConfiguration::addData(const std::string& type, const std::string& name, json body) {
	data_[type][name] = std::move(body);
}

std::string AwsConfiguration::of(const Resource& resource, const std::string& type, const std::string& attribute) {
	return "${" + std::string(resource.existing ? "data." : "") + type + "." + resource.name + "." + attribute + "}";
}

std::int64_t AwsConfiguration::limitDays(const char* of, const char* key, std::int64_t otherwise) const {
	const json said = infrastructure_.document()["limits"].value(of, json::object()).value(key, json());
	if(!said.is_string()) return otherwise;
	return std::max<std::int64_t>(millisecondsOf(said.get<std::string>()).value_or(0) / dayMs, 1);
}

std::int64_t AwsConfiguration::daysAside() const {
	return std::clamp<std::int64_t>(limitDays("delete", "after", 7), 7, 30);
}

std::map<std::string, std::string> AwsConfiguration::files(const std::vector<std::string>& aside) const {
	json resources = json::object();
	for(const Thing& thing : things_) {
		const std::size_t dot = thing.address.find('.');
		resources[thing.address.substr(0, dot)][thing.address.substr(dot + 1)] = thing.body;
	}
	const json tags = {{"app", program_.server().name}, {"infrastructure", infrastructure_.name()}};
	const json main = {
	    {"//", "Written by affrescoui from " + infrastructure_.name() +
		           ".infrastructure.lisp: change that file, never this one. It holds no key and no secret's value."},
	    {"terraform",
		 {{"required_version", ">= 1.5"},
		  {"required_providers", {{"aws", {{"source", "hashicorp/aws"}, {"version", "~> 6.0"}}}}}}},
	    {"variable",
		 {{"image",
		   {{"type", "string"},
		    {"description", "The container image that runs: the server, with the app's folder at /app."}}}}},
	    {"provider",
		 {{"aws", {{"region", infrastructure_.document()["regions"][0]}, {"default_tags", {{"tags", tags}}}}}}},
	    {"data", data_},
	    {"resource", std::move(resources)},
	    {"output", outputs_}};
	std::map<std::string, std::string> files = {{"main.tf.json", main.dump(2) + "\n"}};
	if(aside.empty()) return files;
	json removed = json::array();
	for(const std::string& address : aside) removed.push_back({{"from", address}, {"lifecycle", {{"destroy", false}}}});
	const json left = {
	    {"//", "What kept records and is in the document no more. The tool forgets it and leaves it as it is: "
		       "a person deletes it, after " +
		           std::to_string(limitDays("delete", "after", 7)) + " days."},
	    {"terraform", {{"required_version", ">= 1.7"}}},
	    {"removed", std::move(removed)}};
	files["aside.tf.json"] = left.dump(2) + "\n";
	return files;
}

} // namespace affresco::infrastructure
