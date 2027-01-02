/// @file
/// The objectives of an infrastructure (RFC 0009 section 14.4): looked at while the server runs, and said when one
/// breaks, in a line of the log and, if the program has the topic `objectiveBroken`, to whoever listens to it.

#include "Parts.hpp"

#include <affresco/infrastructure/Judging.hpp>
#include <affresco/telemetry/Measurements.hpp>

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::serving {

namespace {

constexpr std::chrono::seconds between{2};                   ///< How often the objectives are looked at.
constexpr std::uint64_t enough = 100;                        ///< Calls a share or a quantile is judged from, at least.
constexpr std::chrono::seconds usually{300};                 ///< How far back a rule looks that doesn't say.
constexpr const char* const brokenTopic = "objectiveBroken"; ///< The topic, `:fields {:rule (string) :says (string)}`.

/// The objectives of a process, on its server's thread: each process judges the calls it answered and the queues it
/// works for.
class Objectives {
public:
	/// Holds them. @param running What is there.
	explicit Objectives(const Running& running)
	    : rules_(running.infrastructure.provided->objectives), telemetry_(running.telemetry),
	      commit_(running.program->commit()), hasTopic_(running.program->find("deftopic", brokenTopic) != nullptr) {}
	/// Looks at each rule, if it is time to. @param server The server.
	void look(server::Server& server) {
		const auto now = std::chrono::steady_clock::now();
		if(now - looked_ < between) return;
		looked_ = now;
		for(const infrastructure::Expectation& rule : rules_) {
			const std::optional<bool> holds =
			    infrastructure::holds(rule, [&](const std::string& what, const std::string& name) {
				    return read(what, name, rule.overMs > 0 ? std::chrono::seconds(rule.overMs / 1000) : usually);
			    });
			bool& isBroken = broken_[rule.name];
			if(!holds || *holds == !isBroken) continue;
			say(server, rule, !*holds);
			isBroken = !*holds;
		}
	}

private:
	/// Reads a measurement. @param what See infrastructure::Measuring. @param name Its name.
	/// @param over How far back. @return It, or std::nullopt.
	[[nodiscard]] std::optional<double> read(const std::string& what, const std::string& name,
	                                         std::chrono::seconds over) const {
		const std::optional<telemetry::Reading> found = what == "waiting"  ? telemetry_.waiting(name)
		                                                : what == "oldest" ? telemetry_.oldest(name)
		                                                                   : readCalls(name, over);
		return found ? std::optional(found->value) : std::nullopt;
	}
	/// Reads a measurement of calls. @param name `p99.placeOrder`. @param over How far back. @return It; std::nullopt
	/// when too few were made to say anything of.
	[[nodiscard]] std::optional<telemetry::Reading> readCalls(const std::string& name,
	                                                          std::chrono::seconds over) const {
		const telemetry::Measure measure = telemetry::parseMeasure(name);
		const std::optional<telemetry::Reading> found = telemetry_.read(measure, over);
		const bool isCount = measure.statistic == telemetry::Statistic::calls;
		return found && (isCount || found->samples >= enough) ? found : std::nullopt;
	}
	/// Says that a rule broke, or holds again. @param server The server. @param rule The rule. @param isBroken Which.
	void say(server::Server& server, const infrastructure::Expectation& rule, bool isBroken) {
		telemetry_.say(isBroken ? telemetry::Level::warn : telemetry::Level::info,
		               isBroken ? "An objective is broken." : "An objective holds again.",
		               {{"rule", rule.name}, {"says", rule.about}}, commit_);
		if(!isBroken || !hasTopic_) return;
		if(const auto refusal = server.publish(brokenTopic, {{"rule", rule.name}, {"says", rule.about}})) {
			hasTopic_ = false; // it would be refused each time
			telemetry_.say(telemetry::Level::warn,
			               "The topic objectiveBroken isn't told: its fields are :rule and :says, two texts.",
			               {{"why", refusal->message}}, commit_);
		}
	}

	const std::vector<infrastructure::Expectation> rules_; ///< The objectives.
	telemetry::Telemetry& telemetry_;                      ///< What is measured, and where to say things.
	const std::string commit_;                             ///< The program's.
	bool hasTopic_;                                        ///< The program has the topic, as far as is known.
	std::map<std::string, bool> broken_;                   ///< The rules that were broken when last looked at.
	std::chrono::steady_clock::time_point looked_{};       ///< When that was.
};

/// See objectives().
class ObjectivesPart final : public Part {
public:
	void join(Running& running) override {
		if(!running.infrastructure.provided || running.infrastructure.provided->objectives.empty()) return;
		running.home.everyMoment([kept = std::make_shared<Objectives>(running)](server::Server& server) {
			kept->look(server); // it lasts as long as the server's thread, and not this part
		});
	}
};

} // namespace

std::unique_ptr<Part> objectives() { return std::make_unique<ObjectivesPart>(); }

} // namespace affresco::serving
