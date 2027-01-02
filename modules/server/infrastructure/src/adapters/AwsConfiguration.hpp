#pragma once

/// @file
/// What Terraform (or OpenTofu) makes of an infrastructure on AWS, written in its JSON syntax. The engine applies
/// nothing: the files are for the owner's own tool, with the owner's own credentials.

#include "affresco/infrastructure/Infrastructure.hpp"
#include "affresco/infrastructure/Products.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

/// Builds the configuration of one infrastructure.
class AwsConfiguration {
public:
	/// Builds it. @param infrastructure The infrastructure, on AWS. @param program Its server.
	AwsConfiguration(const Infrastructure& infrastructure, const server::Program& program);

	/// What it makes. @return The things, in the order written.
	[[nodiscard]] const std::vector<Thing>& things() const noexcept { return things_; }
	/// Its files. @param aside See Adapter::files(). @return `main.tf.json`, and `aside.tf.json` if there is any.
	[[nodiscard]] std::map<std::string, std::string> files(const std::vector<std::string>& aside) const;

private:
	// AwsConfiguration.cpp
	/// Adds a thing. @param type `aws_sqs_queue`. @param name `tickets`. @param from What it is there for.
	/// @param body Its arguments. @return It, for what add() doesn't say.
	Thing& add(const std::string& type, const std::string& name, const std::string& from, json body);
	/// Adds something the configuration reads and never changes. @param type Its type. @param name Its name.
	/// @param body How it is found.
	void addData(const std::string& type, const std::string& name, json body);
	/// A name in the account: the app's, then a part. @param part The part. @return `osteria-tickets`.
	[[nodiscard]] std::string named(const std::string& part) const { return program_.server().name + "-" + part; }
	/// Reads an attribute of a resource's thing, made here or there already. @param resource The resource.
	/// @param type Its type. @param attribute The attribute. @return `${aws_sqs_queue.tickets.arn}`.
	[[nodiscard]] static std::string of(const Resource& resource, const std::string& type,
	                                    const std::string& attribute);
	/// How long what is taken away is set aside. @return Days, 7 to 30, as Secrets Manager takes them.
	[[nodiscard]] std::int64_t daysAside() const;
	/// A length of time of `:limits`. @param of `backups`. @param key `keep`. @param otherwise If it isn't said.
	/// @return It in days, 1 at least.
	[[nodiscard]] std::int64_t limitDays(const char* of, const char* key, std::int64_t otherwise) const;

	// AwsNetwork.cpp
	/// The network, and who may speak to whom in it.
	void addNetwork();
	/// Lets one group in to another. @param name The rule's. @param to The group let in to. @param from The other.
	/// @param port The port.
	void letIn(const std::string& name, const std::string& to, const std::string& from, int port);
	/// The balancer, its certificate and its listeners. @param entry The entry.
	void addEntry(const Entry& entry);
	/// The outputs, and what the owner does by hand.
	void addOutputs();

	// AwsResources.cpp
	/// A resource of the server. @param resource It.
	void addResource(const Resource& resource);
	/// A PostgreSQL. @param resource It.
	void addPostgres(const Resource& resource);
	/// A queue, and the one its failures are put in. @param resource It.
	void addQueue(const Resource& resource);
	/// A bucket. @param resource It.
	void addBucket(const Resource& resource);
	/// Where the processes' lines go. @param resource The telemetry.
	void addLogs(const Resource& resource);
	/// The secrets: their names, never a value.
	void addSecrets();
	/// What a process may do with a resource, as statements of a policy. @param resource It. @param rights `send`...
	/// @param statements Gets them.
	static void allow(const Resource& resource, const std::set<std::string>& rights, json& statements);

	// AwsProcesses.cpp
	/// A process: its roles, its task and its service. @param process It.
	void addProcess(const Process& process);
	/// Its two roles: what starts it, and what it may do. @param process It. @param grant What it reaches.
	void addRoles(const Process& process, const Grant& grant);
	/// Its containers: the server, and the collector its telemetry goes to. @param process It. @param grant What it
	/// reaches. @return They.
	[[nodiscard]] json containersOf(const Process& process, const Grant& grant) const;
	/// What it is told of its resources, as variables. @return `[{"name", "value"}]`.
	[[nodiscard]] json variables() const;
	/// Its growth. @param process It.
	void addGrowth(const Process& process);

	const Infrastructure& infrastructure_; ///< What is built.
	const server::Program& program_;       ///< Its server.
	std::vector<Thing> things_;            ///< See things().
	json data_ = json::object();           ///< What is only read.
	json outputs_ = json::object();        ///< What it gives back.
};

} // namespace affresco::infrastructure
