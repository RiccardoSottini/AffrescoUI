/// @file
/// The processes on AWS: containers of Fargate, each with the rights it was granted (AwsConfiguration.hpp).

#include "AwsConfiguration.hpp"
#include "Command.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace affresco::infrastructure {

namespace {

constexpr int serverPort = 7420; ///< The port a process listens on, in its container.
constexpr int cpuUnits = 1024;   ///< Of one processor.
constexpr int longestStop = 120; ///< The most seconds Fargate waits for a container to end.
constexpr const char* collector = "public.ecr.aws/aws-observability/aws-otel-collector:v0.43.3"; ///< OTLP's way in.

/// A document that lets a service of AWS take a role. @param service `ecs-tasks`. @return It, as a text.
std::string trusting(const std::string& service) {
	return json{{"Version", "2012-10-17"},
	            {"Statement", json::array({{{"Effect", "Allow"},
	                                        {"Principal", {{"Service", service + ".amazonaws.com"}}},
	                                        {"Action", "sts:AssumeRole"}}})}}
	    .dump();
}

} // namespace

void AwsConfiguration::addProcess(const Process& process) {
	const std::string from = "/processes/" + process.name;
	const Grant& grant = infrastructure_.grants().at(process.name);
	if(!std::ranges::contains(things_, std::string("aws_ecs_cluster.main"), &Thing::address))
		add("aws_ecs_cluster", "main", "/processes",
		    {{"name", program_.server().name}, {"setting", {{"name", "containerInsights"}, {"value", "enabled"}}}});
	addRoles(process, grant);
	const json runtime = infrastructure_.document().value("runtime", json::object());
	const int cpu = static_cast<int>(runtime.value("cpu", 0.5) * cpuUnits);
	add("aws_ecs_task_definition", process.name, from,
	    {{"family", named(process.name)},
	     {"requires_compatibilities", json::array({"FARGATE"})},
	     {"network_mode", "awsvpc"},
	     {"cpu", std::to_string(cpu)},
	     {"memory", std::to_string(runtime.value("memoryMb", 1024))},
	     {"execution_role_arn", "${aws_iam_role." + process.name + "_start.arn}"},
	     {"task_role_arn", "${aws_iam_role." + process.name + ".arn}"},
	     {"container_definitions", containersOf(process, grant).dump()}});
	json service = {{"name", process.name},
	                {"cluster", "${aws_ecs_cluster.main.id}"},
	                {"task_definition", "${aws_ecs_task_definition." + process.name + ".arn}"},
	                {"desired_count", process.least},
	                {"launch_type", "FARGATE"},
	                {"deployment_circuit_breaker", {{"enable", true}, {"rollback", true}}},
	                {"network_configuration",
	                 {{"subnets", "${aws_subnet.main[*].id}"},
	                  {"security_groups", json::array({"${aws_security_group.processes.id}"})},
	                  {"assign_public_ip", true}}}}; // the way out; only the balancer's group is let in
	json balancers = json::array();
	json waits = json::array();
	for(const Entry& entry : infrastructure_.entries()) {
		if(entry.balancer.is_null() || process.bindings.empty()) continue;
		balancers.push_back({{"target_group_arn", "${aws_lb_target_group." + entry.name + "_" + process.name + ".arn}"},
		                     {"container_name", "server"},
		                     {"container_port", serverPort}});
		waits.push_back("aws_lb_listener." + entry.name);
	}
	if(!balancers.empty()) {
		service["load_balancer"] = std::move(balancers);
		service["depends_on"] = std::move(waits);
	}
	if(process.most > process.least) service["lifecycle"] = {{"ignore_changes", json::array({"desired_count"})}};
	add("aws_ecs_service", process.name, from, std::move(service));
	if(process.most > process.least) addGrowth(process);
}

void AwsConfiguration::addRoles(const Process& process, const Grant& grant) {
	const std::string from = "/processes/" + process.name;
	json starts = json::array({{{"Effect", "Allow"},
	                            {"Action", {"logs:CreateLogStream", "logs:PutLogEvents"}},
	                            {"Resource", "${aws_cloudwatch_log_group.main.arn}:*"}},
	                           {{"Effect", "Allow"},
	                            {"Action",
	                             {"ecr:GetAuthorizationToken", "ecr:BatchCheckLayerAvailability",
	                              "ecr:GetDownloadUrlForLayer", "ecr:BatchGetImage"}},
	                            {"Resource", "*"}}}); // the token takes no narrower resource
	for(const std::string& secret : grant.secrets)
		starts.push_back({{"Effect", "Allow"},
		                  {"Action", json::array({"secretsmanager:GetSecretValue"})},
		                  {"Resource", "${aws_secretsmanager_secret." + secret + ".arn}"}});
	json does = json::array();
	for(const auto& [name, rights] : grant.resources)
		if(const Resource* resource = infrastructure_.resource(name)) allow(*resource, rights, does);
	const auto role = [&](const std::string& name, json statements) {
		add("aws_iam_role", name, from, {{"name", named(name)}, {"assume_role_policy", trusting("ecs-tasks")}});
		add("aws_iam_role_policy", name, from,
		    {{"name", "reaches"},
		     {"role", "${aws_iam_role." + name + ".id}"},
		     {"policy", json{{"Version", "2012-10-17"}, {"Statement", std::move(statements)}}.dump()}});
	};
	role(process.name + "_start", std::move(starts));
	role(process.name, std::move(does));
}

json AwsConfiguration::variables() const {
	json variables = json::array();
	const auto say = [&](const std::string& name, const std::string& value) {
		variables.push_back({{"name", name}, {"value", value}});
	};
	for(const Resource& resource : infrastructure_.resources()) {
		const std::string name = "AFFRESCOUI_RESOURCE_" + resource.name;
		if(resource.product == "sqs") say(name, of(resource, "aws_sqs_queue", "url"));
		if(resource.product == "s3") say(name, of(resource, "aws_s3_bucket", "bucket"));
		if(resource.product == "postgres")
			say(name, resource.is.value("product", "aurora") == "aurora" ? of(resource, "aws_rds_cluster", "endpoint")
			                                                             : of(resource, "aws_db_instance", "address"));
	}
	return variables;
}

json AwsConfiguration::containersOf(const Process& process, const Grant& grant) const {
	const auto lines = [&](const std::string& prefix) {
		return json{{"logDriver", "awslogs"},
		            {"options",
		             {{"awslogs-group", "${aws_cloudwatch_log_group.main.name}"},
		              {"awslogs-region", infrastructure_.document()["regions"][0]},
		              {"awslogs-stream-prefix", prefix}}}};
	};
	std::int64_t drain = 30;
	for(const Entry& entry : infrastructure_.entries()) drain = std::max(drain, entry.drainMs / 1000);
	json server = {{"name", "server"},
	               {"image", "${var.image}"},
	               {"essential", true},
	               {"command", commandOf(infrastructure_, process)},
	               {"readonlyRootFilesystem", true},
	               {"stopTimeout", std::min<std::int64_t>(drain, longestStop)},
	               {"environment", variables()},
	               {"logConfiguration", lines(process.name)}};
	json secrets = json::array();
	for(const std::string& secret : grant.secrets)
		secrets.push_back({{"name", "AFFRESCOUI_SECRET_" + secret},
		                   {"valueFrom", "${aws_secretsmanager_secret." + secret + ".arn}"}});
	if(!secrets.empty()) server["secrets"] = std::move(secrets);
	if(!process.bindings.empty())
		server["portMappings"] = json::array({{{"containerPort", serverPort}, {"protocol", "tcp"}}});
	json containers = json::array({std::move(server)});
	const Resource* telemetry = infrastructure_.resource("telemetry");
	if(telemetry && telemetry->product == "otlp" && !telemetry->is.contains("to"))
		containers.push_back({{"name", "collector"},
		                      {"image", collector},
		                      {"essential", false},
		                      {"command", json::array({"--config=/etc/ecs/ecs-default-config.yaml"})},
		                      {"logConfiguration", lines("collector")}});
	return containers;
}

void AwsConfiguration::addGrowth(const Process& process) {
	const std::string from = "/processes/" + process.name;
	const std::string service = "service/${aws_ecs_cluster.main.name}/${aws_ecs_service." + process.name + ".name}";
	add("aws_appautoscaling_target", process.name, from,
	    {{"service_namespace", "ecs"},
	     {"resource_id", service},
	     {"scalable_dimension", "ecs:service:DesiredCount"},
	     {"min_capacity", process.least},
	     {"max_capacity", process.most}});
	if(process.growsOn.empty()) return;
	const auto metric = [](const char* id, const char* space, const char* name, const char* statistic,
	                       json dimensions) {
		return json{
		    {"id", id},
		    {"return_data", false},
		    {"metric_stat",
			 {{"stat", statistic},
			  {"metric", {{"namespace", space}, {"metric_name", name}, {"dimensions", std::move(dimensions)}}}}}};
	};
	json load;
	if(process.growsOn == "connections") {
		const auto entry =
		    std::ranges::find_if(infrastructure_.entries(), [](const Entry& one) { return !one.balancer.is_null(); });
		if(entry == infrastructure_.entries().end()) return;
		load = metric("load", "AWS/ApplicationELB", "ActiveConnectionCount", "Sum",
		              json::array({{{"name", "LoadBalancer"}, {"value", "${aws_lb." + entry->name + ".arn_suffix}"}}}));
	} else {
		const Resource* queue = infrastructure_.resource(process.growsOn.substr(process.growsOn.find(' ') + 1));
		if(!queue || queue->product != "sqs") return; // a table's length is the store's to say, not the provider's
		load = metric("load", "AWS/SQS", "ApproximateNumberOfMessagesVisible", "Average",
		              json::array({{{"name", "QueueName"}, {"value", of(*queue, "aws_sqs_queue", "name")}}}));
	}
	const json running =
	    metric("running", "ECS/ContainerInsights", "RunningTaskCount", "Average",
		       json::array({{{"name", "ClusterName"}, {"value", "${aws_ecs_cluster.main.name}"}},
		                    {{"name", "ServiceName"}, {"value", "${aws_ecs_service." + process.name + ".name}"}}}));
	add("aws_appautoscaling_policy", process.name, from,
	    {{"name", named(process.name)},
	     {"policy_type", "TargetTrackingScaling"},
	     {"service_namespace", "${aws_appautoscaling_target." + process.name + ".service_namespace}"},
	     {"resource_id", "${aws_appautoscaling_target." + process.name + ".resource_id}"},
	     {"scalable_dimension", "${aws_appautoscaling_target." + process.name + ".scalable_dimension}"},
	     {"target_tracking_scaling_policy_configuration",
	      {{"target_value", process.growsPer},
	       {"customized_metric_specification",
	        {{"metrics", json::array({load,
	                                  running,
	                                  {{"id", "each"},
	                                   {"label", "How much one process has"},
	                                   {"expression", "load / running"},
	                                   {"return_data", true}}})}}}}}});
}

} // namespace affresco::infrastructure
