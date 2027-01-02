/// @file
/// The work of a served program (Serving.hpp): modules/server/work, on a thread of its own.

#include "Parts.hpp"

#include <affresco/server/Exchanges.hpp>
#include <affresco/server/Works.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

/// The work, and the thread it is done on. The members up to the home are that thread's.
class Engine {
public:
	/// Holds what it is joined to. @param running What is there.
	explicit Engine(const Running& running)
	    : infrastructure_(running.infrastructure), program_(running.program), serving_(running.home),
	      telemetry_(running.telemetry), clock_(running.clock), neighbours_(running.neighbours), holds_(running.holds) {
	}
	~Engine() {
		if(!home_) return;
		stopping_ = true;
		(void)home_->post([this](server::Server&) { works_.reset(); }); // it goes before its server
		home_.reset();
	}
	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	Engine(Engine&&) = delete;
	Engine& operator=(Engine&&) = delete;

	/// Begins. @param served The program as the serving server's telemetry has it.
	void begin(const std::shared_ptr<telemetry::Program>& served) {
		home_ = std::make_unique<server::Home>([this, &served] { return made(served); });
		home_->everyMoment([this](server::Server& server) { turn(server); }); // what is due by the clock
		wake();                                                               // what waited while nobody served
	}
	/// Says that there may be something to do.
	void wake() {
		if(stopping_ || woken_.exchange(true)) return;
		if(!home_->post([this](server::Server& server) { turn(server); })) woken_ = false; // the next moment does
	}
	/// Puts the work off. @param most The longest wait. @return Whether nothing of it is under way now.
	bool pause(std::chrono::milliseconds most) {
		paused_ = true;
		return settle(most);
	}
	/// Goes on. @param program What runs from now on. @param served It, as telemetry has it.
	void resume(const std::shared_ptr<const server::Program>& program,
	            const std::shared_ptr<telemetry::Program>& served) {
		{
			const std::scoped_lock lock(mutex_);
			next_ = {program, served};
		}
		paused_ = false;
		wake();
	}
	/// Begins nothing more.
	void stop() { stopping_ = true; }
	/// Waits until what it does is done. @param most The longest wait. @return Whether it was in time.
	bool settle(std::chrono::milliseconds most) { return !home_ || home_->settle(most); }

private:
	/// Makes the server the work is done with, on its thread. @param served See begin(). @return It.
	std::unique_ptr<server::Server> made(const std::shared_ptr<telemetry::Program>& served) {
		store_ = infrastructure_.store.openOwned();
		if(neighbours_) data::readThrough(*store_, neighbours_->readsThrough());
		watched_ = std::make_shared<server::Watched>(telemetry_);
		watched_->serve(*program_, served);
		server::Environment environment = server::realEnvironment();
		environment.clock = clock_;
		environment.stores.emplace("main", server::openRecords(*store_));
		environment.waited = [this] { return store_->waited(); };
		environment.observer = watched_;
		auto server = std::make_unique<server::Server>(program_, std::move(environment));
		seen_ = store_->changes();
		workOn(*server, served);
		return server;
	}
	/// Begins the work of the program that a server runs. @param server It. @param served See begin().
	void workOn(server::Server& server, const std::shared_ptr<telemetry::Program>& served) {
		server::WorksOptions options;
		options.store = store_.get();
		options.clock = clock_;
		options.ids = server::realEnvironment().ids;
		options.leaseMs = holds_.count();
		options.process = neighbours_ ? neighbours_->id() : "";
		options.connections = connectionsOf(infrastructure_, *program_);
		options.source =
		    infrastructure_.entry.url.empty() ? "http://" + infrastructure_.listen : infrastructure_.entry.url;
		if(infrastructure_.provided) {
			const infrastructure::Process& process = infrastructure_.provided->process;
			std::set<std::string> only(process.workers.begin(), process.workers.end());
			only.insert(process.workflows.begin(), process.workflows.end());
			only.insert(process.jobs.begin(), process.jobs.end());
			options.only = std::move(only);
		}
		options.bus = [this](const server::CloudEvent& event) {
			if(neighbours_) // every process hears it, this one's server too, after what was written before it
				return data::publish(*store_, {.name = event.topic(), .body = event.data}, clock_());
			tellWritten(); // a watcher hears of a change before the event it came with
			if(!serving_.post([topic = event.topic(), data = event.data, id = event.id](server::Server& server) {
				   server.tell(topic, data, id);
			   }))
				throw std::runtime_error("the server is busy"); // it is told later
		};
		options.telemetry = &telemetry_;
		options.program = served;
		works_ = std::make_unique<server::Works>(server, std::move(options));
	}
	/// Takes the program that resume() was given, if it is another. @param server The server. @throws std::exception If
	/// the records can't be read as it says: it is tried again.
	void follow(server::Server& server) {
		std::pair<std::shared_ptr<const server::Program>, std::shared_ptr<telemetry::Program>> next;
		{
			const std::scoped_lock lock(mutex_);
			next = next_;
		}
		if(!next.first) return;
		if(next.first != program_) {
			works_.reset();
			server.use(next.first);
			program_ = next.first;
			watched_->serve(*program_, next.second);
			workOn(server, next.second);
		}
		const std::scoped_lock lock(mutex_);
		if(next_.first == next.first) next_ = {};
	}
	/// Does what is due. @param server The server it is of.
	void turn(server::Server& server) {
		constexpr std::size_t most = 16;
		woken_ = false;
		if(paused_) return;
		try {
			follow(server);
			while(!stopping_ && !paused_ && works_->turn(most) == most) tellWritten();
			failing_ = false;
		} catch(const std::exception&) { // the store: its text may quote a value
			if(!std::exchange(failing_, true))
				telemetry_.say(telemetry::Level::error, "The server's work can't go on, and is tried each second.",
				               json::object(), program_->commit());
		}
		tellWritten();
	}
	/// Tells the serving server which models the work wrote, for its watches.
	void tellWritten() {
		const std::uint64_t now = store_->changes();
		if(now == seen_ || neighbours_) return; // or Neighbours tells it, with what others wrote
		std::set<std::string> models;
		if(const auto written = store_->writtenSince(seen_))
			for(const data::WrittenRecord& record : *written) models.insert(record.collection);
		else
			for(const auto& [name, model] : program_->models()) models.insert(name); // too many to tell
		std::vector<std::string> names(models.begin(), models.end());
		if(serving_.post([names = std::move(names)](server::Server& server) { server.wrote(names); })) seen_ = now;
	}

	const Infrastructure& infrastructure_;           ///< Where it runs.
	std::shared_ptr<const server::Program> program_; ///< What it runs.
	server::Home& serving_;                          ///< The server that answers people.
	telemetry::Telemetry& telemetry_;                ///< Where to say things.
	const std::function<std::int64_t()> clock_;      ///< The time.
	Neighbours* const neighbours_;                   ///< The other processes on the store, or nullptr.
	const std::chrono::milliseconds holds_;          ///< See Running::holds.
	std::unique_ptr<data::Store> store_;             ///< Its own connection to the records.
	std::shared_ptr<server::Watched> watched_;       ///< Its calls, watched.
	std::unique_ptr<server::Works> works_;           ///< The work.
	std::uint64_t seen_ = 0;                         ///< What the serving server was told of (Store::changes()).
	bool failing_ = false;                           ///< It said that it can't go on.
	std::atomic<bool> woken_{false};                 ///< A turn is on its way.
	std::atomic<bool> stopping_{false};              ///< See stop().
	std::atomic<bool> paused_{false};                ///< See pause().
	std::mutex mutex_;                               ///< Guards next_.
	std::pair<std::shared_ptr<const server::Program>, std::shared_ptr<telemetry::Program>> next_; ///< See resume().
	std::unique_ptr<server::Home> home_;                                                          ///< Its thread.
};

/// See work().
class WorkPart final : public Part {
public:
	void join(Running& running) override {
		begin_ = [this, there = running](const std::shared_ptr<const server::Program>& program) mutable {
			constexpr std::array<const char*, 4> kinds = {"defworker", "defworkflow", "defjob", "deftopic"};
			if(std::ranges::all_of(kinds, [&](const char* kind) { return program->all(kind).empty(); })) return;
			there.program = program;
			engine_ = std::make_shared<Engine>(there);
			engine_->begin(there.watched.served());
			const auto wake = [engine = std::weak_ptr(engine_)] {
				if(const auto still = engine.lock()) still->wake();
			};
			there.watched.whenQueued(wake);
			if(there.neighbours) there.neighbours->whenNews(wake);
		};
		served_ = [&watched = running.watched] { return watched.served(); };
		begin_(running.program);
	}
	bool pause(std::chrono::milliseconds most) override { return !engine_ || engine_->pause(most); }
	void resume(const std::shared_ptr<const server::Program>& program) override {
		if(engine_) engine_->resume(program, served_());
		else if(begin_) begin_(program); // it may have its first work now
	}
	void stopping() override {
		if(engine_) engine_->stop();
	}
	bool settle(std::chrono::milliseconds most) override { return !engine_ || engine_->settle(most); }

private:
	std::shared_ptr<Engine> engine_; ///< Once joined, if there is work.
	std::function<void(const std::shared_ptr<const server::Program>& program)> begin_; ///< Begins it, if there is.
	std::function<std::shared_ptr<telemetry::Program>()> served_; ///< The program as telemetry has it.
};

} // namespace

std::unique_ptr<Part> work() { return std::make_unique<WorkPart>(); }

} // namespace affresco::serving
