/// @file
/// usualInfrastructure(): what an app runs on when it says nothing (Infrastructure.hpp, RFC 0009 section 15).

#include "affresco/infrastructure/Infrastructure.hpp"

#include <array>
#include <string>
#include <utility>

namespace affresco::infrastructure {

namespace {

/// What a kind of resource is on a laptop, with the store's name for `~`. Memory has everything in `(memory)`.
constexpr std::array<std::pair<std::string_view, std::string_view>, 5> laptop = {{{"queue", "(table :in ~)"},
                                                                                  {"bus", "(journal :in ~)"},
                                                                                  {"cache", "(memory)"},
                                                                                  {"model", "(model :on machine)"},
                                                                                  {"telemetry", "(table :in ~)"}}};

/// A product, written. @param kind The resource's kind. @param name Its name. @param store The first store's.
/// @param server The server's name. @param memory Whether it is in memory. @return `(table :in main)`.
std::string productFor(const std::string& kind, const std::string& name, const std::string& store,
                       const std::string& server, bool memory) {
	if(memory) return kind == "model" ? "(answers)" : "(memory)";
	if(kind == "store") return "(sqlite \"" + (name == store ? server : name) + ".sqlite\")";
	if(kind == "files") return "(folder \"" + name + "\")";
	for(const auto& [known, product] : laptop) {
		if(known != kind) continue;
		std::string written(product);
		if(const std::size_t at = written.find('~'); at != std::string::npos) written.replace(at, 1, store);
		return written;
	}
	return "(memory)";
}

} // namespace

json usualInfrastructure(std::string_view name, const server::Program& program) {
	const bool memory = name == "memory";
	if(!memory && name != "laptop") return nullptr;
	std::string store = "main";
	for(const server::Definition* one : program.all("defresource"))
		if(one->options.value("is", "") == "store") {
			store = one->name;
			break;
		}
	json definitions = json::object();
	const std::string server = program.server().name;
	definitions[std::string(name)] =
	    memory ? "(definfrastructure memory \"Nothing real: a fixed clock, and records in memory.\"\n"
	             "  :clock (fixed \"2027-01-15T19:30:00Z\") :seed 7\n"
	             "  :faults {:deliverTwice true :stopBetweenSteps true})"
		       : "(definfrastructure laptop \"One process on this machine.\"\n  :secrets (file \".secrets.lisp\")\n"
		         "  :limits {:delete {:after \"1d\"}})";
	const auto add = [&](const std::string& resource, const std::string& kind) {
		definitions[resource] = "(defresource " + resource + " \"" + (memory ? "In memory." : "On this machine.") +
		                        "\"\n  :is " + productFor(kind, resource, store, server, memory) +
		                        (kind == "telemetry" && !memory ? " :keep \"1d\")" : ")");
	};
	for(const server::Definition* one : program.all("defresource")) add(one->name, one->options.value("is", ""));
	if(!definitions.contains("telemetry")) add("telemetry", "telemetry");
	definitions[memory ? "inside" : "local"] =
	    memory ? R"((defentry inside "Clients in the same process: no socket." :loopback true))"
		       : R"((defentry local "This machine only." :listen "127.0.0.1:7420"))";
	json files = json::object();
	files[std::string(name) + ".infrastructure.lisp"] = std::move(definitions);
	return {{"format", infrastructureFormat}, {"version", 1}, {"program", std::move(files)}};
}

} // namespace affresco::infrastructure
