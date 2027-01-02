/// @file
/// Subscriptions as event streams (Subscription.hpp).

#include "Subscription.hpp"

#include "Wire.hpp"

#include <affresco/api/Streams.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace affresco::graphql {

namespace {

/// A subscription under way: the answer as its caller has it. Used where the server lives only.
class Told {
public:
	/// One. @param execution The subscription. @param relay Where it is told.
	Told(std::shared_ptr<Execution> execution, std::shared_ptr<api::Relay> relay)
	    : execution_(std::move(execution)), relay_(std::move(relay)) {}
	/// Tells the first answer. @param result It.
	void first(const server::Result& result) {
		value_ = result.value;
		relay_->tell(nextEvent(execution_->told(value_, result.version)));
	}
	/// Tells a change. @param change It.
	void changed(const server::Change& change) {
		if(change.ended) {
			relay_->tell(nextEvent(execution_->ended(*change.ended)));
			relay_->tell(lastEvent(), true);
			return;
		}
		if(change.patch.is_array()) value_.patch_inplace(change.patch);
		else value_ = change.value; // a topic's event
		relay_->tell(nextEvent(execution_->told(value_, change.version)));
	}

private:
	std::shared_ptr<Execution> execution_; ///< The subscription.
	std::shared_ptr<api::Relay> relay_;    ///< Where it is told.
	json value_;                           ///< The server's answer, as it is now.
};

} // namespace

http::Answer subscribed(const std::shared_ptr<const Way>& way, const api::Caller& caller,
                        const std::shared_ptr<Execution>& execution) {
	static std::atomic<std::uint64_t> streams{0};
	const auto relay = std::make_shared<api::Relay>();
	const auto told = std::make_shared<Told>(execution, relay);
	const std::function<void()> release = way->streaming(caller, [relay] { relay->end(); });
	const std::string connection = "graphql-" + std::to_string(++streams);
	std::uint64_t watch = 0;
	const server::Answer answer = way->ask([&](server::Server& server) {
		server::Answer first = server.watch(
		    caller.viewer, execution->watched(), connection,
		    [told](const server::Change& change) { told->changed(change); }, watch);
		const auto* result = std::get_if<server::Result>(&first);
		const bool topic = server.program().find("deftopic", execution->watched().name) != nullptr;
		if(result && !topic) told->first(*result); // a topic has nothing to say until something happens
		return first;
	});
	if(const auto* refusal = std::get_if<server::Refusal>(&answer)) {
		if(release) release();
		return refusedAnswer(*refusal);
	}
	return api::streamAnswer(relay, [release, watch, way] {
		if(release) release();
		way->unwatch(watch);
	});
}

http::Answer toldOnce(const Response& response) {
	const auto relay = std::make_shared<api::Relay>();
	relay->tell(nextEvent(response));
	relay->tell(lastEvent(), true);
	return api::streamAnswer(relay, [] {});
}

} // namespace affresco::graphql
