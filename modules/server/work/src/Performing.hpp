#pragma once

/// @file
/// One try at a message: what the program's body asks for while it runs (server::Work), and how it went.

#include "affresco/server/Works.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace affresco::server {

/// What one try is given.
struct Try {
	Server& server;                                         ///< The server.
	const WorksOptions& options;                            ///< What the work is handed.
	const data::Message& message;                           ///< What it is about, taken.
	const Definition& definition;                           ///< What runs.
	std::set<std::pair<std::string, std::string>>& stopped; ///< The steps a fault has stopped at already.
};

/// One try, while it runs.
class Performing final : public Work {
public:
	/// Begins. @param about What it is given.
	explicit Performing(const Try& about);

	json request(const std::string& operation, const json& with) override;
	std::optional<json> finished(const std::string& step) override;
	void finish(const std::string& step, const json& result) override;
	std::string stepKey(const std::string& step) override;

	/// Runs the body. @param step A workflow's step to take back, or "" to go on with it.
	/// @return true if it ended well.
	bool run(const std::string& step = "");

	/// Whether another process took the message meanwhile: nothing more is to be said about it. @return true if so.
	[[nodiscard]] bool lost() const noexcept { return lost_; }
	/// Whether a fault stopped it, as a process that dies. @return true if so.
	[[nodiscard]] bool stopped() const noexcept { return stopped_; }
	/// Why it failed, in a sentence with the step it came to. @return It.
	[[nodiscard]] std::string why() const;
	/// Whether it may do better later. @return false for what a rule or another system refused for good.
	[[nodiscard]] bool again() const noexcept { return again_; }
	/// The tries before this one that count: a workflow's are of the step it is at. @return How many.
	[[nodiscard]] std::int64_t before() const noexcept { return progressed_ ? 0 : about_.message.tries; }
	/// Says what comes of the failure, for its span. @param outcome Set aside, or failed.
	void ends(telemetry::Outcome outcome);

private:
	/// Shows that this process lives. @param extraMs How much longer than the lease it may be silent.
	/// @throws std::runtime_error If the message is another's now.
	void hold(std::int64_t extraMs);
	/// Stops once at a place in a workflow, if a fault says so. @param on Whether it does. @param place The place.
	/// @throws std::runtime_error Then.
	void stopOnce(bool on, const std::string& place);
	/// Begins to watch a try, or a step. @param kind Which. @param sort What it is in the vocabulary.
	/// @param name Its name. @param owner Its workflow, or "".
	void watch(telemetry::Kind kind, telemetry::Sort sort, const std::string& name, const std::string& owner);

	Try about_;                           ///< See the constructor.
	std::map<std::string, json> steps_;   ///< A workflow's finished steps.
	std::optional<telemetry::Call> call_; ///< What is watched now: the try, or the step.
	std::string step_;                    ///< The step that runs, or "".
	std::string back_;                    ///< The step being taken back, or "".
	std::string why_;                     ///< See why().
	bool lost_ = false;                   ///< See lost().
	bool stopped_ = false;                ///< See stopped().
	bool progressed_ = false;             ///< Whether it finished a step.
	bool again_ = true;                   ///< See again().
};

} // namespace affresco::server
