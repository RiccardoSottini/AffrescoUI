/// @file
/// What `check` finds in an infrastructure besides its resources (Builder.hpp).

#include "Builder.hpp"
#include "Durations.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::infrastructure {

namespace {

/// The providers whose adapters don't exist, by the name `:provider` gives them.
constexpr std::array<std::pair<std::string_view, std::string_view>, 2> missing = {
    {{"gcp", "Google Cloud"}, {"azure", "Azure"}}};

/// Whether a text is an address and a port: `127.0.0.1:7420`, `[::1]:7420`. @param text It. @return Whether it is.
bool isAddress(std::string_view text) {
	const std::size_t colon = text.rfind(':');
	if(colon == std::string_view::npos || colon == 0) return false;
	const std::string_view port = text.substr(colon + 1);
	int number = -1;
	const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), number);
	return error == std::errc{} && end == port.data() + port.size() && number >= 0 && number <= 65535;
}

/// Whether a text is a path that is the same wherever it is written, in a command too: `/readyz`. @param text It.
/// @return Whether it is.
bool isPlainPath(std::string_view text) {
	const auto fits = [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		       std::string_view("/-_.").contains(c);
	};
	return text.starts_with('/') && text.size() <= 200 && std::ranges::all_of(text, fits);
}

/// Whether a text is a host's name: `shop.example`. @param text It. @return Whether it is.
bool isHost(std::string_view text) {
	const auto fits = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.'; };
	return !text.empty() && text.size() <= 253 && text.front() != '.' && text.back() != '.' && text.contains('.') &&
	       !text.contains("..") && std::ranges::all_of(text, fits);
}

/// Whether a connection may lead to an address: over TLS, or to this computer. @param url It. @return Whether it may.
bool isSafeUrl(std::string_view url) {
	return url.starts_with("https://") || url.starts_with("http://127.0.0.1") || url.starts_with("http://localhost");
}

} // namespace

void Builder::checkProvider() {
	const std::string& provider = out_.provider_;
	const auto& options = top_->options;
	if(provider.empty()) {
		for(const char* key : {"regions", "runtime", "identity"})
			if(options.contains(key))
				find(*top_, ":" + std::string(key) + " is a provider's, and there is no :provider");
		return;
	}
	adapter_ = adapterFor(provider);
	if(!adapter_) {
		// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
		const auto known = std::ranges::find(missing, provider, &std::pair<std::string_view, std::string_view>::first);
		std::string says = "there is no adapter for ";
		says.append(known == missing.end() ? std::string_view(provider) : known->second);
		says.append(known == missing.end() ? ": this build has " : " yet: this build has ").append(adaptersThere());
		find(*top_, says);
		throw ProgramError(std::move(findings_)); // its products can't be told from mistakes
	}
	const auto regions = options.value("regions", std::vector<std::string>());
	if(regions.empty()) find(*top_, "it needs :regions, where it runs");
	if(regions.size() > 1) find(*top_, "one region at a time: what a second one would do isn't decided");
	const std::string none = provider + " has no region called ";
	for(const std::string& region : regions)
		if(!adapter_->isRegion(region)) find(*top_, none + region);
	if(options.contains("runtime")) checkProductName(*top_, options["runtime"]);
	if(options.value("identity", "workload") != "workload") find(*top_, ":identity is workload");
}

void Builder::check() {
	for(const auto& step :
	    {&Builder::checkSecrets, &Builder::checkTop, &Builder::checkLimits, &Builder::checkPermissions,
	     &Builder::checkConnections, &Builder::checkProcesses, &Builder::checkEntries, &Builder::checkNames})
		collect([&] { (this->*step)(); }, top_);
}

void Builder::checkMembers(const char* key, std::initializer_list<std::string_view> members) {
	const json value = top_->options.value(key, json::object());
	if(!value.is_object()) return find(*top_, ":" + std::string(key) + " is a map: {:name value}");
	for(const auto& [name, member] : value.items())
		if(!std::ranges::contains(members, std::string_view(name)))
			find(*top_, ":" + std::string(key) + " has no key :" + name);
}

void Builder::checkSecrets() {
	const json& options = top_->options;
	const json secrets = options.value("secrets", json());
	if(secrets.is_null()) {
		if(!options.contains("clock") && !program_.all("defsecret").empty())
			find(*top_, "it needs :secrets: the server has " + program_.all("defsecret").front()->name);
		return;
	}
	const std::string type = secrets["type"];
	const bool path = type == "file" || type == "files";
	if(!path && type != "store") find(*top_, R"(:secrets is (file "..."), (files "...") or (store :product ...))");
	if(path && !secrets.value("value", json()).is_string()) find(*top_, ":secrets needs its path");
	if(type == "store" && !adapter_) find(*top_, "a store of secrets is a provider's, and there is no :provider");
	checkProductName(*top_, secrets);
}

void Builder::checkTop() {
	const json clock = top_->options.value("clock", json());
	if(clock.is_null()) {
		if(top_->options.contains("faults") || top_->options.contains("seed"))
			find(*top_, ":faults and :seed go with a :clock that stands still");
	} else {
		if(clock["type"] != "fixed" || !momentOf(clock.value("value", "")))
			find(*top_, R"(:clock is (fixed "2027-01-15T19:30:00Z"))");
		if(std::ranges::any_of(out_.resources_,
		                       [](const Resource& one) { return one.kind == "store" && one.product != "memory"; }))
			find(*top_, "a clock that stands still is for records in memory");
	}
	checkMembers("faults", {"deliverTwice", "stopBetweenSteps"});
	checkMembers("graphql", {"open"});
	checkMembers("rollout", {"steps", "hold", "keep"});
	if(out_.changes_ != "live" && out_.changes_ != "frozen") find(*top_, ":changes is live or frozen");
}

void Builder::checkLimits() {
	checkMembers("limits", {"cost", "delete", "backups", "replay"});
	const json limits = top_->options.value("limits", json::object());
	const auto time = [&](const char* of, const char* key) {
		const json part = limits.value(of, json::object());
		if(!part.contains(key)) return;
		if(!part[key].is_string() || !millisecondsOf(part[key].get<std::string>()))
			find(*top_, ":limits :" + std::string(of) + " :" + key + " is a length of time: \"7d\"");
	};
	time("delete", "after");
	time("backups", "every");
	time("backups", "keep");
	time("replay", "keep");
	const json cost = limits.value("cost", json());
	if(!cost.is_null() && (!cost.value("month", json()).is_number() || !cost.value("currency", json()).is_string()))
		find(*top_, ":limits :cost is {:month 400 :currency EUR}");
}

void Builder::checkPermissions() {
	checkMembers("permissions", {"allow", "ask", "deny", "reviewers"});
	const json permissions = top_->options.value("permissions", json::object());
	for(const auto& [name, list] : permissions.items())
		if(!list.is_array() || !std::ranges::all_of(list, [](const json& one) { return one.is_string(); }))
			find(*top_, ":permissions :" + name + " is a list of names or texts");
	for(const json& reviewer : permissions.value("reviewers", json::array()))
		if(!program_.roles().contains(reviewer.get<std::string>()))
			find(*top_, ":reviewers names " + reviewer.get<std::string>() + ", which is no role of the server");
}

void Builder::checkConnections() {
	const json connections = top_->options.value("connections", json::object());
	for(const auto& [name, said] : connections.items()) {
		if(!program_.find("defconnection", name)) {
			find(*top_, ":connections names " + name + ", which the server doesn't have");
			continue;
		}
		if(said.value("type", "") == "answers") {
			if(!said.value("value", json()).is_string()) find(*top_, "the answers of " + name + " need their file");
			continue;
		}
		for(const auto& [key, value] : said.items())
			if(key != "url" && key != "private")
				find(*top_,
				     std::string("the connection ").append(name).append(" has no key :").append(key).append(" here"));
		if(said.contains("url") && !isSafeUrl(said["url"].get<std::string>()))
			find(*top_, "the connection " + name + " leads to an address without https");
	}
}

void Builder::checkProcesses() {
	std::set<std::string> run;
	std::size_t most = 0;
	for(const Process& process : out_.processes_) {
		run.insert(process.bindings.begin(), process.bindings.end());
		for(const auto* some : {&process.workers, &process.workflows, &process.jobs})
			run.insert(some->begin(), some->end());
		most += process.most;
	}
	const auto expect = [&](const std::string& name, const std::string& what) {
		if(!run.contains(name)) find(*top_, "no process runs " + name + what);
	};
	for(const std::string& binding : bindingsOf(program_)) expect(binding, ", which the server serves");
	for(const char* kind : {"defworker", "defworkflow", "defjob"})
		for(const server::Definition* one : program_.all(kind)) expect(one->name, ": " + one->about);
	if(most == 1) return;
	for(const Resource& one : out_.resources_)
		if(one.kind == "store" && (one.product == "sqlite" || one.product == "memory"))
			find(*top_, one.name + " is " + (one.product == "memory" ? "in memory" : "one file") +
			                ", which one process writes, and there may be " + std::to_string(most));
}

void Builder::checkEntries() {
	const bool answers = std::ranges::any_of(out_.processes_, [](const Process& one) { return !one.bindings.empty(); });
	if(answers && out_.entries_.empty()) find(*top_, "it has no entry: nobody can reach the server (defentry)");
	for(const Entry& entry : out_.entries_) checkEntry(*written("defentry", entry.name), entry);
}

void Builder::checkEntry(const Written& written, const Entry& entry) {
	const int ways = (entry.listen.empty() ? 0 : 1) + (entry.loopback ? 1 : 0) + (entry.balancer.is_null() ? 0 : 1);
	if(ways != 1) return find(written, "an entry has one of :listen, :balancer and :loopback");
	if(written.options.contains("behind") && !entry.behindProxy) find(written, ":behind is proxy");
	if(!entry.host.empty() && !isHost(entry.host)) find(written, R"(:host is a name: "shop.example")");
	if(!isPlainPath(entry.health)) find(written, R"(:health is a path of letters, digits, /, -, _ and .: "/readyz")");
	if(!entry.balancer.is_null()) return checkBalancer(written, entry);
	if(!entry.tls.empty()) find(written, ":tls is a balancer's: a server listens without one");
	if(!entry.listen.empty()) checkListening(written, entry);
}

void Builder::checkListening(const Written& written, const Entry& entry) {
	if(!isAddress(entry.listen)) find(written, R"(:listen is an address and a port: "127.0.0.1:7420")");
	const bool own = entry.listen.starts_with("127.") || entry.listen.starts_with("localhost:") ||
	                 entry.listen.starts_with("[::1]:");
	if(!own && !entry.behindProxy)
		find(written, "it listens to other machines without a certificate: put a proxy in front, and say :behind proxy",
		     false);
}

void Builder::checkBalancer(const Written& written, const Entry& entry) {
	if(!adapter_) return find(written, "a balancer is a provider's, and there is no :provider");
	checkProductName(written, entry.balancer);
	if(entry.host.empty()) find(written, "a balancer needs :host, the name people open");
	if(entry.tls != "managed") find(written, "a balancer needs :tls managed: nothing is served in the clear");
}

void Builder::checkNames() {
	for(const Output& output : out_.outputs_) {
		const bool entry = std::ranges::contains(out_.entries_, output.from, &Entry::name);
		const Written& at = *written("defoutput", output.name);
		if(!entry && !out_.resource(output.from)) find(at, "there is no entry and no resource called " + output.from);
		else if(output.value != "address" && output.value != (entry ? "host" : "name"))
			find(at, output.from + " gives its address or its " + (entry ? "host" : "name") + ", not " + output.value);
	}
	const auto expect = [&](const std::string& name, const char* on, const char* key) {
		const auto rule = out_.expectations_.find(name);
		if(rule == out_.expectations_.end())
			find(*top_, std::string(key) + " names " + name + ", which no defrule says");
		else if(rule->second.on != on)
			find(*top_, std::string(key) + " names " + name + ", which is a rule :on " + rule->second.on);
	};
	for(const std::string& name : out_.objectives_) expect(name, "server", ":objectives");
	if(out_.rollout_)
		for(const std::string& name : out_.rollout_->keep) expect(name, "rollout", ":rollout :keep");
}

} // namespace affresco::infrastructure
