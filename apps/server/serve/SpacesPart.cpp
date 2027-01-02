/// @file
/// People's own spaces beside a served program (Serving.hpp): modules/server/spaces, on the server's own thread.

#include "Parts.hpp"

#include <affresco/live/Messages.hpp>
#include <affresco/server/Beside.hpp>
#include <affresco/server/Environment.hpp>
#include <affresco/spaces/Spaces.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

/// Which roles' people may each have a space of their own (`:spaces {:alone [guest]}`). @param program The program.
/// @return Their names.
std::set<std::string> aloneIn(const server::Program& program) {
	const json says = program.server().options.value("spaces", json::object());
	const json alone = says.value("alone", json::array());
	return alone.is_string() ? std::set<std::string>{alone.get<std::string>()} : alone.get<std::set<std::string>>();
}

/// What a call that names a space is told where spaces can't be: everyone the same, whatever the name.
/// @return The refusal.
server::Refusal nowhere() {
	return {.kind = server::RefusalKind::Missing,
	        .message = "People's own spaces aren't served here: several processes share this server's records, and a "
	                   "space's are one process's."};
}

/// Stands where spaces would, on a store that several processes share, and refuses each by name. A space's records and
/// programs are files beside one process's: with several, each would have a kitchen's list of its own, and lose it.
class Nowhere final : public server::Beside {
public:
	[[nodiscard]] server::Answer call(server::Server& /*server*/, const server::Viewer& /*viewer*/,
	                                  const server::Request& /*request*/) override {
		return nowhere();
	}
	/// Refuses it, as call() does. @return The refusal.
	[[nodiscard]] server::Answer watch(server::Server& /*server*/, const server::Viewer& /*viewer*/,
	                                   const server::Request& /*request*/, const std::string& /*connection*/,
	                                   std::function<void(const server::Change&)> /*told*/,
	                                   std::uint64_t& /*id*/) override {
		return nowhere();
	}
	[[nodiscard]] server::Answer undo(server::Server& /*server*/, const server::Viewer& /*viewer*/,
	                                  const std::string& /*token*/, const std::string& /*key*/) override {
		return nowhere();
	}
	[[nodiscard]] bool offers(server::Server& /*server*/, const server::Viewer& /*viewer*/,
	                          const std::string& /*command*/) override {
		return false;
	}
	void unwatch(std::uint64_t /*id*/) override {}
	void leave(const std::string& /*connection*/) override {}
	void told(server::Server& /*server*/, const std::string& /*topic*/, const json& /*event*/,
	          const std::string& /*id*/) override {}
	void moved(server::Server& /*server*/) override {}
};

/// The spaces, on the server's thread. What waits there holds them, so they outlive their part if need be.
class Beside : public std::enable_shared_from_this<Beside> {
public:
	/// Holds what they are joined to. @param running What is there.
	explicit Beside(const Running& running) : home_(running.home), telemetry_(running.telemetry) {
		const std::filesystem::path& store = running.infrastructure.store.file;
		options_.folder = running.folder.empty() ? std::filesystem::path() : running.folder / "spaces";
		options_.alone = aloneIn(*running.program);
		options_.kept = spacesFolder(store);
		options_.clock = running.clock;
		const server::Environment real = server::realEnvironment();
		options_.ids = real.ids;
		options_.stopwatch = real.stopwatch;
		options_.grants = running.signIn->grants();
		const auto propose = running.links.verbs.find("propose"); // the changes join before this
		if(propose != running.links.verbs.end()) propose_ = propose->second;
	}

	/// Whether the app has any, or may. @return true if so.
	[[nodiscard]] bool any() const {
		std::error_code error;
		return !options_.alone.empty() ||
		       (!options_.folder.empty() && std::filesystem::is_directory(options_.folder, error));
	}
	/// Opens them: a job of the home. @param server The server.
	void open(server::Server& server) {
		options_.wake = [there = weak_from_this()] {
			if(const auto still = there.lock()) still->wake();
		};
		try {
			spaces_ = std::make_shared<spaces::Spaces>(server, options_);
		} catch(const std::exception& error) { // the server serves all the same
			telemetry_.say(telemetry::Level::error, "People's spaces can't be opened.", {{"why", error.what()}},
			               server.program().commit());
			return;
		}
		server.stand(spaces_);
		sayProblems(server);
		wake(); // what waited while nobody served
	}
	/// Closes them: a job of the home. @param server The server.
	void close(server::Server& server) {
		server.stand(nullptr);
		spaces_.reset();
	}
	/// Sees to what is due, each second too: a job of the home. @param server The server.
	void turn(const server::Server& server) {
		woken_ = false;
		if(!spaces_) return;
		if(spaces_->turn() && !stopping_) wake(); // in turns with whoever asks
		sayProblems(server);
	}
	/// Takes what somebody asks about spaces themselves: `{"type": "space", "do": "list"}`. What a space made goes to
	/// the changes of the server as their proposal of it, which is judged, reviewed and decided like any other, never
	/// by the space. @param server The server. @param viewer Who. @param asked What. @param reply Answers it.
	void take(server::Server& server, const server::Viewer& viewer, const live::Other& asked,
	          const live::Reply& reply) {
		const server::Answer answer = spaces_
		                                  ? spaces_->ask(viewer, asked.message)
		                                  : server::Answer(server::Refusal{.kind = server::RefusalKind::Missing,
		                                                                   .message = "This server has no spaces."});
		const auto* const made = std::get_if<server::Result>(&answer);
		if(made && asked.message.value("do", json()) == "adopt" && propose_) {
			json message = made->value; // what to propose, and why
			for(const char* key : {"wait", "saw", "signature"})
				if(const auto said = asked.message.find(key); said != asked.message.end()) message[key] = *said;
			propose_(server, viewer, live::Other{.id = asked.id, .verb = "propose", .message = std::move(message)},
			         reply);
			return;
		}
		reply(json::parse(live::answerText(asked.id, server::Verb::Read, answer)));
	}
	/// Begins no more work.
	void stop() { stopping_ = true; }

private:
	/// Asks for a turn soon.
	void wake() {
		if(stopping_ || woken_.exchange(true)) return;
		const bool left = home_.post([there = weak_from_this()](server::Server& server) {
			if(const auto still = there.lock()) still->turn(server);
		});
		if(!left) woken_ = false; // the next moment does
	}
	/// Says what is newly wrong with them. @param server The server.
	void sayProblems(const server::Server& server) {
		std::vector<std::string> now = spaces_->problems();
		if(now == said_) return;
		for(const std::string& problem : now)
			telemetry_.say(telemetry::Level::warn, problem, json::object(), server.program().commit());
		said_ = std::move(now);
	}

	server::Home& home_;                     ///< The server's thread.
	telemetry::Telemetry& telemetry_;        ///< Where to say things.
	live::Verb propose_;                     ///< Takes a proposal of a change of the server; empty: nobody does.
	spaces::Options options_;                ///< What the spaces are handed.
	std::shared_ptr<spaces::Spaces> spaces_; ///< They, once open: the home's thread only.
	std::vector<std::string> said_;          ///< The problems last said: the home's thread only.
	std::atomic<bool> woken_{false};         ///< A turn is on its way.
	std::atomic<bool> stopping_{false};      ///< See stop().
};

/// See spacesBeside().
class SpacesPart final : public Part {
public:
	SpacesPart() = default;
	~SpacesPart() override {
		if(!beside_) return;
		beside_->stop();
		(void)home_->post([beside = beside_](server::Server& server) { beside->close(server); });
	}
	SpacesPart(const SpacesPart&) = delete;
	SpacesPart& operator=(const SpacesPart&) = delete;
	SpacesPart(SpacesPart&&) = delete;
	SpacesPart& operator=(SpacesPart&&) = delete;

	void join(Running& running) override {
		auto beside = std::make_shared<Beside>(running);
		if(!beside->any()) return;
		if(running.infrastructure.store.isShared()) return refuse(running);
		beside_ = std::move(beside);
		home_ = &running.home;
		(void)home_->post([there = beside_](server::Server& server) { there->open(server); });
		home_->everyMoment([there = std::weak_ptr(beside_)](server::Server& server) {
			if(const auto still = there.lock()) still->turn(server);
		});
		running.links.verbs["space"] =
		    [there = std::weak_ptr(beside_)](server::Server& server, const server::Viewer& viewer,
			                                 const live::Other& asked, const live::Reply& reply) {
			    if(const auto still = there.lock()) still->take(server, viewer, asked, reply);
		    };
	}
	void stopping() override {
		if(beside_) beside_->stop();
	}

private:
	/// Serves none, and says so: as it starts, and to whoever asks. @param running What is there.
	static void refuse(Running& running) {
		running.telemetry.say(telemetry::Level::warn,
		                      "People's own spaces (spaces/, :spaces) aren't served: the records are in " +
		                          running.infrastructure.store.text() +
		                          ", which several processes share, and a space's are a file beside one process's.",
		                      json::object(), running.program->commit());
		(void)running.home.post([](server::Server& server) { server.stand(std::make_shared<Nowhere>()); });
		running.links.verbs["space"] = [](server::Server& /*server*/, const server::Viewer& /*viewer*/,
		                                  const live::Other& asked, const live::Reply& reply) {
			reply(json::parse(live::answerText(asked.id, server::Verb::Read, nowhere())));
		};
	}

	std::shared_ptr<Beside> beside_; ///< Once joined, if there are any.
	server::Home* home_ = nullptr;   ///< The server's thread, with beside_.
};

} // namespace

std::filesystem::path spacesFolder(const std::filesystem::path& store) {
	if(store.empty()) return {};
	std::filesystem::path folder = store;
	return folder.replace_extension(".spaces");
}

std::unique_ptr<Part> spacesBeside() { return std::make_unique<SpacesPart>(); }

} // namespace affresco::serving
