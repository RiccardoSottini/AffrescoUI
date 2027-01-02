/// @file
/// The network, the balancer and the outputs on AWS (AwsConfiguration.hpp).

#include "AwsConfiguration.hpp"

#include <algorithm>
#include <string>

namespace affresco::infrastructure {

namespace {

constexpr int serverPort = 7420;              ///< The port a process listens on, in its container.
constexpr int postgresPort = 5432;            ///< PostgreSQL's.
constexpr const char* everyone = "0.0.0.0/0"; ///< Every address.

} // namespace

void AwsConfiguration::addNetwork() {
	const std::string from = "/entries";
	addData("aws_availability_zones", "here", {{"state", "available"}});
	add("aws_vpc", "main", from, {{"cidr_block", "10.20.0.0/16"}, {"enable_dns_hostnames", true}});
	add("aws_internet_gateway", "main", from, {{"vpc_id", "${aws_vpc.main.id}"}});
	add("aws_route_table", "main", from, {{"vpc_id", "${aws_vpc.main.id}"}});
	add("aws_route", "out", from,
	    {{"route_table_id", "${aws_route_table.main.id}"},
	     {"destination_cidr_block", everyone},
	     {"gateway_id", "${aws_internet_gateway.main.id}"}});
	add("aws_subnet", "main", from, // two zones: a balancer and a database ask for them
	    {{"count", 2},
	     {"vpc_id", "${aws_vpc.main.id}"},
	     {"cidr_block", "${cidrsubnet(aws_vpc.main.cidr_block, 4, count.index)}"},
	     {"availability_zone", "${data.aws_availability_zones.here.names[count.index]}"}});
	add("aws_route_table_association", "main", from,
	    {{"count", 2},
	     {"subnet_id", "${aws_subnet.main[count.index].id}"},
	     {"route_table_id", "${aws_route_table.main.id}"}});
	for(const char* group : {"entry", "processes", "stores"})
		add("aws_security_group", group, from, {{"name", named(group)}, {"vpc_id", "${aws_vpc.main.id}"}});
	for(const int port : {80, 443})
		add("aws_vpc_security_group_ingress_rule", "entry_" + std::to_string(port), from,
		    {{"security_group_id", "${aws_security_group.entry.id}"},
		     {"cidr_ipv4", everyone},
		     {"ip_protocol", "tcp"},
		     {"from_port", port},
		     {"to_port", port}});
	letIn("processes", "processes", "entry", serverPort);
	letIn("stores", "stores", "processes", postgresPort);
	add("aws_vpc_security_group_egress_rule", "entry", from,
	    {{"security_group_id", "${aws_security_group.entry.id}"},
	     {"referenced_security_group_id", "${aws_security_group.processes.id}"},
	     {"ip_protocol", "tcp"},
	     {"from_port", serverPort},
	     {"to_port", serverPort}});
	add("aws_vpc_security_group_egress_rule", "processes", from, // the stores, the provider's services, the connections
	    {{"security_group_id", "${aws_security_group.processes.id}"}, {"cidr_ipv4", everyone}, {"ip_protocol", "-1"}});
}

void AwsConfiguration::letIn(const std::string& name, const std::string& to, const std::string& from, int port) {
	add("aws_vpc_security_group_ingress_rule", name, "/entries",
	    {{"security_group_id", "${aws_security_group." + to + ".id}"},
	     {"referenced_security_group_id", "${aws_security_group." + from + ".id}"},
	     {"ip_protocol", "tcp"},
	     {"from_port", port},
	     {"to_port", port}});
}

void AwsConfiguration::addEntry(const Entry& entry) {
	const std::string from = "/entries/" + entry.name;
	const std::string& name = entry.name;
	json balancer = {{"name", named(name)},
	                 {"load_balancer_type", "application"},
	                 {"internal", false},
	                 {"drop_invalid_header_fields", true},
	                 {"security_groups", json::array({"${aws_security_group.entry.id}"})},
	                 {"subnets", "${aws_subnet.main[*].id}"}};
	if(entry.idleMs > 0) balancer["idle_timeout"] = entry.idleMs / 1000;
	add("aws_lb", name, from, std::move(balancer));
	add("aws_acm_certificate", name, from,
	    {{"domain_name", entry.host}, {"validation_method", "DNS"}, {"lifecycle", {{"create_before_destroy", true}}}});
	add("aws_acm_certificate_validation", name, from, // waits until the owner added the record the output gives
	    {{"certificate_arn", "${aws_acm_certificate." + name + ".arn}"}});
	add("aws_lb_listener", name + "_plain", from,
	    {{"load_balancer_arn", "${aws_lb." + name + ".arn}"},
	     {"port", 80},
	     {"protocol", "HTTP"},
	     {"default_action",
	      {{"type", "redirect"},
	       {"redirect", {{"port", "443"}, {"protocol", "HTTPS"}, {"status_code", "HTTP_301"}}}}}});
	json listener = {{"load_balancer_arn", "${aws_lb." + name + ".arn}"},
	                 {"port", 443},
	                 {"protocol", "HTTPS"},
	                 {"ssl_policy", "ELBSecurityPolicy-TLS13-1-2-2021-06"},
	                 {"certificate_arn", "${aws_acm_certificate_validation." + name + ".certificate_arn}"}};
	const json serve = program_.server().options.value("serve", json::object());
	int priority = 1;
	for(const Process& process : infrastructure_.processes()) {
		if(process.bindings.empty()) continue;
		const std::string group = name + "_" + process.name;
		add("aws_lb_target_group", group, from,
		    {{"name", named(process.name)},
		     {"port", serverPort},
		     {"protocol", "HTTP"},
		     {"target_type", "ip"},
		     {"vpc_id", "${aws_vpc.main.id}"},
		     {"deregistration_delay", entry.drainMs / 1000},
		     {"health_check", {{"path", entry.health}, {"matcher", "200"}}}});
		const json forward = {{"type", "forward"}, {"target_group_arn", "${aws_lb_target_group." + group + ".arn}"}};
		if(!listener.contains("default_action")) { // the first that answers takes what no other says is its own
			listener["default_action"] = forward;
			continue;
		}
		json paths = json::array();
		for(const std::string& binding : process.bindings) {
			const std::string path = serve.value(binding, "/");
			for(const char* end : {"", "/*"}) paths.push_back((path == "/" ? "" : path) + (path == "/" ? "/*" : end));
		}
		add("aws_lb_listener_rule", group, from,
		    {{"listener_arn", "${aws_lb_listener." + name + ".arn}"},
		     {"priority", priority++},
		     {"action", forward},
		     {"condition", {{"path_pattern", {{"values", std::move(paths)}}}}}});
	}
	add("aws_lb_listener", name, from, std::move(listener));
}

void AwsConfiguration::addOutputs() {
	for(const Output& output : infrastructure_.outputs()) {
		const Resource* resource = infrastructure_.resource(output.from);
		std::string value = "${aws_lb." + output.from + ".dns_name}";
		if(output.value == "host") value = "${aws_acm_certificate." + output.from + ".domain_name}";
		if(resource) {
			const bool name = output.value == "name";
			if(resource->product == "sqs") value = of(*resource, "aws_sqs_queue", name ? "name" : "url");
			if(resource->product == "s3")
				value = of(*resource, "aws_s3_bucket", name ? "bucket" : "bucket_domain_name");
			if(resource->product == "postgres")
				value = resource->is.value("product", "aurora") == "aurora"
				            ? of(*resource, "aws_rds_cluster", name ? "cluster_identifier" : "endpoint")
				            : of(*resource, "aws_db_instance", name ? "identifier" : "address");
		}
		outputs_[output.name] = {{"description", output.about}, {"value", std::move(value)}};
	}
	for(const Entry& entry : infrastructure_.entries())
		if(!entry.balancer.is_null())
			outputs_["certificate_" + entry.name] = {
			    {"description", "The DNS record that proves the name is yours: the certificate waits for it."},
			    {"value", "${aws_acm_certificate." + entry.name + ".domain_validation_options}"}};
}

} // namespace affresco::infrastructure
