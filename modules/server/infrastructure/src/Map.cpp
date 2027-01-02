/// @file
/// Drawing an infrastructure as a Mermaid flowchart (Map.hpp).

#include "affresco/infrastructure/Map.hpp"

#include "Builder.hpp"
#include "Durations.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::infrastructure {

namespace {

constexpr std::string_view heading =
    "%%{init: {\"theme\": \"base\", \"themeVariables\": {\"fontFamily\": \"Helvetica, Arial, sans-serif\", "
    "\"fontSize\": \"14px\"}}}%%\nflowchart TB\n"; ///< How every map starts.

/// A text a label can hold, whatever is in it. @param text It. @return It, escaped.
std::string escaped(std::string_view text) {
	std::string safe;
	for(const char c : text) {
		if(c == '"') safe += "#quot;";
		else if(c == '<') safe += "#lt;";
		else if(c == '>') safe += "#gt;";
		else if(c == '#') safe += "#35;";
		else safe += c == '\n' ? ' ' : c;
	}
	return safe;
}
/// Names, joined. @param names They. @return `live, http`.
std::string joined(const std::vector<std::string>& names) {
	std::string all;
	for(const std::string& name : names) all += (all.empty() ? "" : ", ") + escaped(name);
	return all;
}

/// Draws one.
class Drawer {
public:
	/// Starts one. @param infrastructure What to draw. @param program Its server.
	Drawer(const Infrastructure& infrastructure, const server::Program& program)
	    : infrastructure_(infrastructure), program_(program) {}

	/// Draws it. @return The diagram.
	std::string drawn() {
		text_ = heading;
		drawCallers();
		std::string title = infrastructure_.name();
		for(const json& region : infrastructure_.document().value("regions", json::array()))
			title += ", " + region.get<std::string>();
		text_ += "    subgraph infrastructure[\"Infrastructure: " + escaped(title) + "\"]\n";
		for(const Entry& entry : infrastructure_.entries()) drawEntry(entry);
		for(const Process& process : infrastructure_.processes()) drawProcess(process);
		for(const Resource& resource : infrastructure_.resources())
			if(!resource.kind.empty() && standsAlone(resource)) drawResource(resource);
		text_ += "    end\n";
		for(const std::string& name : called_) {
			const server::Definition* connection = program_.find("defconnection", name);
			text_ += "    connection_" + name + "[\"" + bold(name) + escaped(connection->about) + "\"]\n";
		}
		for(const std::string& edge : edges_) text_ += "    " + edge + "\n";
		return std::move(text_);
	}

private:
	/// A name above what is said of it. @param name It. @return The start of a label.
	static std::string bold(const std::string& name) { return "<b>" + escaped(name) + "</b><br/>"; }
	/// Whether a resource is something of its own, not a part of a store. @param resource It. @return Whether it is.
	static bool standsAlone(const Resource& resource) { return !resource.is.contains("in"); }
	/// The node a resource is drawn as. @param name Its name. @return `resource_main`.
	[[nodiscard]] std::string nodeOf(const std::string& name) const {
		const Resource* resource = infrastructure_.resource(name);
		return "resource_" + (resource && !standsAlone(*resource) ? resource->is["in"].get<std::string>() : name);
	}
	/// Adds an edge, once. @param from Where from. @param arrow How it is drawn. @param to Where to.
	void join(const std::string& from, std::string_view arrow, const std::string& to) {
		std::string edge = from;
		edge.append(arrow).append(to);
		if(!std::ranges::contains(edges_, edge)) edges_.push_back(std::move(edge));
	}

	/// Draws who can come in: each role, and the callers of each public route.
	void drawCallers() {
		const auto draw = [&](const std::string& node, const server::Definition& caller) {
			text_ += "    " + node + "[\"" + bold(caller.name) + escaped(caller.about) + "\"]\n";
			for(const Entry& entry : infrastructure_.entries()) join(node, " --> ", "entry_" + entry.name);
		};
		for(const server::Definition* role : program_.all("defrole")) draw("role_" + role->name, *role);
		for(const server::Definition* route : program_.all("defroute"))
			if(route->options.value("public", false)) draw("route_" + route->name, *route);
	}
	/// Draws an entry. @param entry It.
	void drawEntry(const Entry& entry) {
		std::vector<std::string> says;
		if(entry.loopback) says.emplace_back("in the same process, no socket");
		if(!entry.listen.empty()) says.push_back(entry.listen);
		if(entry.behindProxy) says.emplace_back("behind a proxy");
		if(!entry.balancer.is_null()) says.push_back("balancer for " + entry.host);
		if(!entry.tls.empty()) says.emplace_back("a certificate that is renewed");
		if(entry.idleMs > 0) says.push_back("closes after " + std::to_string(entry.idleMs / 1000) + " s of silence");
		if(entry.cutAfterMs > 0) says.push_back("closes after " + std::to_string(entry.cutAfterMs / 1000) + " s");
		text_ += "        entry_" + entry.name + "[\"" + bold(entry.name) + joined(says) + "\"]\n";
	}
	/// Draws a process, with what it runs in three parts. @param process It.
	void drawProcess(const Process& process) {
		std::string count = std::to_string(process.least);
		if(process.most != process.least) count += " to " + std::to_string(process.most);
		text_ +=
		    "        subgraph process_" + process.name + "[\"process " + escaped(process.name) + ": " + count + "\"]\n";
		Process web;
		web.bindings = process.bindings;
		drawPart(process.name + "_web", {web.bindings.begin(), web.bindings.end()}, web);
		Process work;
		work.workers = process.workers;
		work.workflows = process.workflows;
		std::vector<std::string> names = work.workers;
		names.insert(names.end(), work.workflows.begin(), work.workflows.end());
		drawPart(process.name + "_work", names, work);
		Process jobs;
		jobs.jobs = process.jobs;
		drawPart(process.name + "_jobs", jobs.jobs, jobs);
		text_ += "        end\n";
	}
	/// Draws a part of a process, and what it reaches. @param node Its node. @param names What it runs. @param part It.
	void drawPart(const std::string& node, const std::vector<std::string>& names, const Process& part) {
		if(names.empty()) return;
		text_ += "            " + node + "[\"" + joined(names) + "\"]\n";
		if(!part.bindings.empty())
			for(const Entry& entry : infrastructure_.entries()) join("entry_" + entry.name, " --> ", node);
		const Grant grant = grantOf(part, program_);
		for(const auto& [name, rights] : grant.resources) {
			if(!infrastructure_.resource(name)) continue;
			const std::string resource = nodeOf(name);
			const bool stored = !standsAlone(*infrastructure_.resource(name));
			if(name == "telemetry" && !stored) join(node, " -.-> ", resource);
			else if(stored || rights != std::set<std::string>{"receive"}) join(node, " --> ", resource);
			if(!stored && rights.contains("receive")) join(resource, " --> ", node);
		}
		for(const std::string& operation : grant.operations) {
			const std::string connection = operation.substr(0, operation.find('.'));
			called_.insert(connection);
			join(node, " --> ", "connection_" + connection);
		}
	}
	/// Draws a resource, and those kept in it. @param resource It.
	void drawResource(const Resource& resource) {
		const Product* product = productFor(resource.product, adapterFor(infrastructure_.provider()));
		std::string says = product ? std::string(product->sentence) : resource.product;
		if(resource.is.contains("product")) says += " (" + resource.is["product"].get<std::string>() + ")";
		if(resource.asks.contains("orderBy"))
			says += ", in order within a " + resource.asks["orderBy"].get<std::string>();
		if(resource.sample < 1)
			says += ", " + std::to_string(static_cast<int>(resource.sample * 100)) + " traces in 100";
		if(resource.existing) says += ", there already";
		std::vector<std::string> kept;
		for(const Resource& other : infrastructure_.resources())
			if(other.is.value("in", "") == resource.name) kept.push_back(other.name);
		says = escaped(says);
		if(!kept.empty()) says += "<br/>and in it: " + joined(kept);
		text_ += "        resource_" + resource.name + "[(\"" + bold(resource.name) + says + "\")]\n";
	}

	const Infrastructure& infrastructure_; ///< What is drawn.
	const server::Program& program_;       ///< Its server.
	std::string text_;                     ///< The nodes so far.
	std::vector<std::string> edges_;       ///< The edges, drawn last.
	std::set<std::string> called_;         ///< The connections that are called.
};

} // namespace

std::string mapOf(const Infrastructure& infrastructure, const server::Program& program) {
	return Drawer(infrastructure, program).drawn();
}

} // namespace affresco::infrastructure
