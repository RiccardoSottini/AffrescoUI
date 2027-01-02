#pragma once

/// @file
/// The other processes on the server's store (data/Processes.hpp, RFC 0009 sections 10.6 and 12.3): coming beside them,
/// staying, hearing what they write and publish, and going.

#include "Infrastructure.hpp"

#include <affresco/data/Processes.hpp>
#include <affresco/server/Home.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace affresco::serving {

/// How a process stays beside others.
struct Staying {
	std::chrono::milliseconds lease{15'000};    ///< How long it is taken to be there after its last sign of life.
	std::chrono::milliseconds patience{60'000}; ///< The longest wait, at the start, for those its program would break.
};

/// A process among those that share a store. It has a connection and a thread of its own.
class Neighbours {
public:
	/// Comes, and waits until it may begin.
	/// @param infrastructure Where it runs: its store is shared. @param program What it runs.
	/// @param telemetry Where to say things; outlives it. @param staying How it stays.
	/// @throws std::runtime_error If it may not begin, and why.
	Neighbours(const Infrastructure& infrastructure, const server::Program& program, telemetry::Telemetry& telemetry,
	           Staying staying = {});
	/// Goes: the others know at once. After the server it tells.
	~Neighbours();
	Neighbours(const Neighbours&) = delete;
	Neighbours& operator=(const Neighbours&) = delete;
	Neighbours(Neighbours&&) = delete;
	Neighbours& operator=(Neighbours&&) = delete;

	/// Its id, which what it takes to do begins with (data::holderOf()). @return It.
	[[nodiscard]] const std::string& id() const noexcept { return self_.id; }
	/// Whether the records have newer models than this process's program (data::readThrough()). @return true if so.
	[[nodiscard]] bool readsThrough() const noexcept { return readsThrough_; }
	/// Begins to tell a server what the others do: what units wrote, then what was published.
	/// @param home The server's thread. @param store Its records, used from its jobs only.
	void tell(server::Home& home, data::Store& store);
	/// Says what to do when something happened, on any thread: there may be work to take. Before tell().
	/// @param called It.
	void whenNews(std::function<void()> called) { called_ = std::move(called); }
	/// Tells the server nothing more: before it ends.
	void quiet();
	/// Whether the store answers and this process is still one of those that share it. @return true if so.
	[[nodiscard]] bool isThere() const noexcept { return answers_ && !ended_; }

private:
	/// Comes again after others took it for dead.
	void comeBack();
	/// Listens, until it goes.
	void listen();
	/// Hears what happened and passes it on.
	void hear();

	const server::Program& program_;                  ///< What it runs.
	telemetry::Telemetry& telemetry_;                 ///< Where to say things.
	Staying staying_;                                 ///< How it stays.
	std::shared_ptr<data::sql::Engine> engine_;       ///< Its connection.
	data::Store store_;                               ///< The store on it.
	data::SharedProcess self_;                        ///< Its row.
	bool readsThrough_ = false;                       ///< See readsThrough().
	data::HeardTo heard_;                             ///< How far it has heard: the thread's.
	server::Home* home_ = nullptr;                    ///< See tell().
	data::Store* told_ = nullptr;                     ///< See tell().
	std::function<void()> called_;                    ///< See whenNews().
	std::chrono::steady_clock::time_point renewed_{}; ///< Its last sign of life: the thread's.
	std::atomic<bool> answers_{true};                 ///< The store does.
	std::atomic<bool> ended_{false};                  ///< The records changed without it: it has to start again.
	std::atomic<bool> ending_{false};                 ///< It goes.
	std::thread thread_;                              ///< See listen().
};

} // namespace affresco::serving
