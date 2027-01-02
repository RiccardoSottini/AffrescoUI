/// @file
/// The other processes on the server's store (Neighbours.hpp).

#include "Neighbours.hpp"

#include <affresco/server/Environment.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace affresco::serving {

namespace {

constexpr std::chrono::milliseconds pulse{1'000}; ///< The longest it listens without looking for itself.

/// The time, which its lease is told in: the machine's, as the other processes'. @return ms since 1970.
std::int64_t now() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

} // namespace

Neighbours::Neighbours(const Infrastructure& infrastructure, const server::Program& program,
                       telemetry::Telemetry& telemetry, Staying staying)
    : program_(program), telemetry_(telemetry), staying_(staying), engine_(infrastructure.store.connects()),
      store_(data::Store::over(engine_)) {
	self_.id = server::realEnvironment().ids();
	self_.name = infrastructure.provided ? infrastructure.provided->process.name : "";
	self_.commit = program.commit();
	self_.models = program.storeModels();
	self_.since = now();
	const auto start = std::chrono::steady_clock::now();
	for(bool said = false;;) {
		self_.until = now() + staying_.lease.count();
		const data::Arrived arrived = data::arrive(store_, self_, now());
		readsThrough_ = arrived.how == data::Arrival::ReadsThrough;
		if(arrived.how == data::Arrival::Follows || readsThrough_) break;
		const bool isOver = std::chrono::steady_clock::now() - start >= staying_.patience;
		if(arrived.how == data::Arrival::Refused || isOver) {
			data::leave(store_, self_.id);
			throw std::runtime_error(arrived.why);
		}
		if(!std::exchange(said, true)) telemetry_.say(telemetry::Level::warn, arrived.why, {}, self_.commit);
		engine_->wait(pulse.count());
	}
	heard_ = data::heardNow(store_);
	renewed_ = std::chrono::steady_clock::now();
}

Neighbours::~Neighbours() {
	quiet();
	try {
		data::leave(store_, self_.id);
	} catch(const std::exception&) { // it is forgotten when its lease ends
		answers_ = false;
	}
}

void Neighbours::quiet() {
	ending_ = true;
	if(thread_.joinable()) thread_.join();
}

void Neighbours::tell(server::Home& home, data::Store& store) {
	home_ = &home;
	told_ = &store;
	thread_ = std::thread([this] { listen(); });
}

void Neighbours::comeBack() {
	const data::Arrived arrived = data::arrive(store_, self_, now());
	const bool same = arrived.how == data::Arrival::Follows && !store_.differs(self_.models);
	ended_ = !same && arrived.how != data::Arrival::ReadsThrough;
	if(!ended_) return;
	data::leave(store_, self_.id);
	telemetry_.say(telemetry::Level::error,
	               "This process was silent for too long, and the records have changed since: it has to start again.",
	               {{"why", arrived.why}}, self_.commit);
}

void Neighbours::listen() {
	bool failing = false;
	while(!ending_) {
		try {
			engine_->wait(pulse.count());
			if(ending_) break;
			const auto time = std::chrono::steady_clock::now();
			if(time - renewed_ >= staying_.lease / 3) {
				self_.until = now() + staying_.lease.count();
				if(!ended_ && !data::renew(store_, self_.id, now(), self_.until)) comeBack();
				renewed_ = time;
			}
			hear();
			failing = false;
			answers_ = true;
		} catch(const std::exception&) { // the store: its text may quote a value
			if(!std::exchange(failing, true))
				telemetry_.say(telemetry::Level::error, "The store doesn't answer, and is tried each second.", {},
				               self_.commit);
			answers_ = false;
			std::this_thread::sleep_for(pulse / 4);
		}
	}
}

void Neighbours::hear() {
	data::News news = data::newsSince(store_, heard_);
	if(called_) called_(); // a message may have been left, or have become due
	if(news.written.empty() && news.events.empty() && !news.tooMany) return;
	const auto shared = std::make_shared<const data::News>(std::move(news));
	const auto job = [this, shared](server::Server& server) {
		std::vector<server::WrittenElsewhere> written;
		for(const data::WrittenUnit& one : shared->written)
			if(!data::wroteItself(*told_, one.version))
				written.push_back({.model = one.collection, .id = one.id, .was = one.before, .it = one.after});
		if(!written.empty()) server.wroteRecords(written);
		if(shared->tooMany) {
			std::vector<std::string> all;
			for(const auto& [name, model] : program_.models()) all.push_back(name);
			server.wrote(all);
		}
		for(const data::Published& event : shared->events) server.tell(event.name, event.body);
	};
	while(!ending_ && !home_->post(job)) std::this_thread::sleep_for(std::chrono::milliseconds(20));
}

} // namespace affresco::serving
