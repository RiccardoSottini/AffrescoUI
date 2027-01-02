#pragma once

/// @file
/// Where a running server lives: one thread owns it, whatever wants something of it leaves a job in a queue, and what
/// it says leaves on a second thread, so that a thousand watchers told don't hold up the next run.
///
/// One thread serves everybody, so each caller's jobs wait in a line of their own and the lines take turns: whoever
/// asks without end waits behind themselves, and delays the others by one job at most. What a caller's jobs took is
/// counted, whatever they were; one who took more than their part is refused until some time has passed.

#include <affresco/server/Server.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace affresco::server {

class DeepThread;

/// What bounds a Home.
struct HomeOptions {
	std::size_t jobs = 4096;                    ///< The most jobs waiting; more are refused.
	std::size_t jobsEach = 512;                 ///< The most of one caller.
	std::chrono::milliseconds atOnce{2'000};    ///< The thread's time one caller may take at once...
	int part = 4;                               ///< ...and then one part of it in so many.
	std::size_t words = std::size_t{1} << 17U;  ///< The most things waiting to be said; with more, runs wait for them.
	std::chrono::milliseconds patience{10'000}; ///< The longest wait of ask() for its turn.
	std::chrono::milliseconds pulse{1'000};     ///< How often everyMoment() is called while nothing else happens.
};

/// A server on a thread of its own. Every function but the ones a job is given may be called from any thread.
class Home {
public:
	/// Makes the server, on its thread: what it is handed (a store) then belongs to that thread.
	using Make = std::function<std::unique_ptr<Server>()>;
	/// Does something with the server, on its thread. It throws nothing that anyone hears of.
	using Job = std::function<void(Server&)>;
	/// Says something: sends a text to someone. It never waits.
	using Word = std::function<void()>;

	/// Starts the thread, and waits until the server is made.
	/// @param make Makes it. @param options The bounds.
	/// @throws What `make` throws.
	explicit Home(Make make, HomeOptions options = {});
	/// Finishes the jobs that wait, says what is left to say, and ends the server on its thread.
	~Home();
	Home(const Home&) = delete;
	Home& operator=(const Home&) = delete;
	Home(Home&&) = delete;
	Home& operator=(Home&&) = delete;

	/// Leaves a job, done after those of the same caller that wait. @param job It. @param caller Who it is for; "": the
	/// server's own, which is never refused for the time it took.
	/// @return false if too many wait, the caller took too much, or it is ending: the job is never done then.
	[[nodiscard]] bool post(Job job, const std::string& caller = {});
	/// Asks the server something and waits for the answer. Not from a job.
	/// @param question What to do. @return Its answer; a refusal of the kind `limit` if its turn doesn't come in time
	/// (it is never done then).
	[[nodiscard]] Answer ask(std::function<Answer(Server&)> question);

	/// From a job: says something once the job is over, after everything said before. What a job causes (its watchers
	/// told) is said in the order it happened. @param word It.
	void say(Word word);
	/// From a job: says something before everything else this job says: the answer to a call comes before what the call
	/// changed. @param word It.
	void answer(Word word);

	/// Calls something on the server's thread at least every HomeOptions::pulse: what ends sessions, or looks at a
	/// queue. @param job It.
	void everyMoment(Job job);
	/// How many jobs wait. @return The number.
	[[nodiscard]] std::size_t waiting() const;
	/// Whether the thread did something, or found nothing to do, a moment ago. It doesn't wait.
	/// @param most How long a moment is; longer than HomeOptions::pulse. @return true if so.
	[[nodiscard]] bool awake(std::chrono::milliseconds most) const noexcept;
	/// Waits until every job left before this call is done, and what they said and whom they have to tell is handed on.
	/// @param most The longest wait. @return Whether it was in time.
	bool settle(std::chrono::milliseconds most);

private:
	/// One caller's jobs.
	struct Line {
		std::deque<Job> jobs;                       ///< Those that wait.
		std::chrono::microseconds taken{0};         ///< The time that counts against them still...
		std::chrono::steady_clock::time_point at{}; ///< ...as it was then.
	};
	/// A job on its turn.
	struct Turn {
		Job job;            ///< It.
		std::string caller; ///< Whose.
	};
	/// Gives a line back the time that has passed. @param line It. @param now When.
	/// @return Whether nothing is left to remember of it.
	bool ease(Line& line, std::chrono::steady_clock::time_point now) const;
	/// The server's thread. @param make Makes the server. @param made Told that it is there.
	void live(const Make& make, const std::function<void(std::exception_ptr)>& made);
	/// Waits for something to do. @param wait Whether to, or only to look. @return A job of each line;
	/// none when the pulse is due, or it is ending.
	std::vector<Turn> next(bool wait);
	/// Does a job and counts its time. @param server The server. @param turn It.
	void take(Server& server, const Turn& turn);
	/// Does a job, then hands on what it said. @param server The server. @param job It.
	void take(Server& server, const Job& job);
	/// Ends the thread that says things, once it has said what waits.
	void silence();
	/// The thread that says things.
	void speak();

	HomeOptions options_;           ///< The bounds.
	mutable std::mutex mutex_;      ///< Guards the members up to the next blank line.
	std::condition_variable woken_; ///< Something in them changed.
	std::map<std::string, Line> lines_; ///< The jobs that wait, by caller.
	std::size_t waiting_ = 0;           ///< How many they are.
	std::vector<Job> pulses_;       ///< See everyMoment().
	bool ending_ = false;           ///< Nothing more is taken.

	std::atomic<std::chrono::steady_clock::time_point> beat_{}; ///< See awake().

	std::mutex saying_;            ///< Guards the members up to the next blank line.
	std::condition_variable said_; ///< Something in them changed.
	std::deque<Word> words_;       ///< Those that wait to be said.
	bool silent_ = false;          ///< Nothing more will be said.

	std::vector<Word> first_;            ///< The job's answers: the server's thread only.
	std::vector<Word> after_;            ///< What else the job said: the server's thread only.
	std::thread speaker_;                ///< Says things.
	std::unique_ptr<DeepThread> thread_; ///< The server's.
};

} // namespace affresco::server
