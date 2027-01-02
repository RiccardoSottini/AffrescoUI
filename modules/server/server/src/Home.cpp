/// @file
/// A server's threads (Home.hpp).

#include "affresco/server/Home.hpp"

#include <affresco/server/DeepThread.hpp>

#include <algorithm>
#include <atomic>
#include <future>
#include <iterator>
#include <optional>
#include <utility>

namespace affresco::server {

Home::Home(Make make, HomeOptions options) : options_(options) {
	const auto made = std::make_shared<std::promise<void>>();
	std::future<void> ready = made->get_future();
	speaker_ = std::thread([this] { speak(); });
	try {
		thread_ = std::make_unique<DeepThread>([this, made, make = std::move(make)] {
			live(make, [made](const std::exception_ptr& error) {
				if(error) made->set_exception(error);
				else made->set_value();
			});
		});
		ready.get();
	} catch(...) {
		if(thread_) thread_->join();
		else silence();
		speaker_.join();
		throw;
	}
}

Home::~Home() {
	{
		const std::scoped_lock lock(mutex_);
		ending_ = true;
	}
	woken_.notify_all();
	thread_->join();
	speaker_.join();
}

bool Home::ease(Line& line, std::chrono::steady_clock::time_point now) const {
	const auto back = std::chrono::duration_cast<std::chrono::microseconds>(now - line.at) / std::max(options_.part, 1);
	line.taken = std::max(line.taken - back, std::chrono::microseconds(0));
	line.at = now;
	return line.taken.count() == 0 && line.jobs.empty();
}

bool Home::post(Job job, const std::string& caller) {
	constexpr std::size_t remembered = 1000; // lines with no job: looked through when there are more
	{
		const std::scoped_lock lock(mutex_);
		if(ending_) return false;
		const auto now = std::chrono::steady_clock::now();
		if(lines_.size() > remembered + waiting_)
			std::erase_if(lines_, [&](auto& one) { return ease(one.second, now); });
		Line& line = lines_[caller];
		if(caller.empty()) {
			if(waiting_ >= options_.jobs) return false;
		} else {
			(void)ease(line, now);
			if(line.taken > options_.atOnce || line.jobs.size() >= options_.jobsEach) return false;
			// However long the others' lines are, whoever has none gets a turn
			if(waiting_ >= options_.jobs && !line.jobs.empty()) return false;
		}
		line.jobs.push_back(std::move(job));
		++waiting_;
	}
	woken_.notify_one();
	return true;
}

Answer Home::ask(std::function<Answer(Server&)> question) {
	/// How far the question is.
	enum class Stage : std::uint8_t {
		Waiting, ///< Its turn hasn't come.
		Taken,   ///< It is being asked: whoever asked waits, as long as a run may take.
		GivenUp  ///< Nobody waits any more: it is never asked.
	};
	/// What the two threads share.
	struct Shared {
		std::atomic<Stage> turn{Stage::Waiting}; ///< How far it is.
		std::promise<Answer> answer;             ///< The answer.
	};
	const auto shared = std::make_shared<Shared>();
	std::future<Answer> answer = shared->answer.get_future();
	Refusal busy{.kind = RefusalKind::Limit, .message = "The server is busy: try again in a moment."};
	const bool left = post([shared, question = std::move(question)](Server& server) {
		Stage waiting = Stage::Waiting;
		if(!shared->turn.compare_exchange_strong(waiting, Stage::Taken)) return;
		try {
			shared->answer.set_value(question(server));
		} catch(...) {
			shared->answer.set_exception(std::current_exception());
		}
	});
	if(!left) return busy;
	if(answer.wait_for(options_.patience) != std::future_status::ready) {
		Stage waiting = Stage::Waiting;
		if(shared->turn.compare_exchange_strong(waiting, Stage::GivenUp)) return busy;
	}
	try {
		return answer.get();
	} catch(const std::exception&) {
		return Refusal{.kind = RefusalKind::Failed, .message = "The server couldn't do this."};
	}
}

void Home::say(Word word) { after_.push_back(std::move(word)); }

void Home::answer(Word word) { first_.push_back(std::move(word)); }

void Home::everyMoment(Job job) {
	const std::scoped_lock lock(mutex_);
	pulses_.push_back(std::move(job));
}

std::size_t Home::waiting() const {
	const std::scoped_lock lock(mutex_);
	return waiting_;
}

bool Home::settle(std::chrono::milliseconds most) {
	const auto done = std::make_shared<std::promise<void>>();
	const std::future<void> settled = done->get_future();
	{
		const std::scoped_lock lock(mutex_);
		if(ending_) return false;
		(void)lines_[""];
		const auto left = std::make_shared<std::size_t>(lines_.size()); // the home's thread only
		const Job passed = [this, done, left](Server& server) {
			if(--*left > 0) return; // other lines aren't as far
			while(server.tellMore()) continue;
			say([done] { done->set_value(); });
		};
		for(auto& [caller, line] : lines_) line.jobs.push_back(passed);
		waiting_ += lines_.size();
	}
	woken_.notify_one();
	return settled.wait_for(most) == std::future_status::ready;
}

bool Home::awake(std::chrono::milliseconds most) const noexcept {
	return std::chrono::steady_clock::now() - beat_.load() < most;
}

std::vector<Home::Turn> Home::next(bool wait) {
	std::unique_lock lock(mutex_);
	if(wait) (void)woken_.wait_for(lock, options_.pulse, [this] { return ending_ || waiting_ > 0; });
	std::vector<Turn> turns;
	if(waiting_ == 0) return turns;
	for(auto& [caller, line] : lines_) {
		if(line.jobs.empty()) continue;
		turns.push_back({std::move(line.jobs.front()), caller});
		line.jobs.pop_front();
	}
	waiting_ -= turns.size();
	return turns;
}

void Home::take(Server& server, const Turn& turn) {
	const auto from = std::chrono::steady_clock::now();
	take(server, turn.job);
	const auto now = std::chrono::steady_clock::now();
	beat_ = now;
	if(turn.caller.empty()) return;
	const std::scoped_lock lock(mutex_);
	Line& line = lines_[turn.caller];
	(void)ease(line, now);
	line.taken += std::chrono::duration_cast<std::chrono::microseconds>(now - from);
}

void Home::take(Server& server, const Job& job) {
	try {
		job(server);
	} catch(...) { // a job answers for its own failures: one that doesn't must not end the server
		first_.clear();
	}
	if(first_.empty() && after_.empty()) return;
	{
		std::unique_lock lock(saying_);
		said_.wait(lock, [this] { return words_.size() < options_.words; });
		words_.insert(words_.end(), std::make_move_iterator(first_.begin()), std::make_move_iterator(first_.end()));
		words_.insert(words_.end(), std::make_move_iterator(after_.begin()), std::make_move_iterator(after_.end()));
	}
	first_.clear();
	after_.clear();
	said_.notify_all();
}

void Home::live(const Make& make, const std::function<void(std::exception_ptr)>& made) {
	std::unique_ptr<Server> server;
	try {
		server = make();
	} catch(...) {
		silence();
		made(std::current_exception());
		return;
	}
	made(nullptr);
	server->tellLater();
	bool left = false; // some who watch aren't told yet: they are between two jobs, and so is whoever calls
	auto pulsed = std::chrono::steady_clock::now() - options_.pulse;
	for(;;) {
		const std::vector<Turn> turns = next(!left);
		beat_ = std::chrono::steady_clock::now();
		if(const auto now = std::chrono::steady_clock::now(); now - pulsed >= options_.pulse) {
			pulsed = now;
			std::vector<Job> pulses;
			{
				const std::scoped_lock lock(mutex_);
				pulses = pulses_;
			}
			for(const Job& pulse : pulses) take(*server, pulse);
		}
		for(const Turn& turn : turns) take(*server, turn);
		take(*server, [&left](Server& its) { left = its.tellMore(); });
		const std::scoped_lock lock(mutex_);
		if(ending_ && waiting_ == 0 && !left) break;
	}
	server.reset();
	silence();
}

void Home::silence() {
	{
		const std::scoped_lock lock(saying_);
		silent_ = true;
	}
	said_.notify_all();
}

void Home::speak() {
	for(;;) {
		std::deque<Word> words;
		{
			std::unique_lock lock(saying_);
			said_.wait(lock, [this] { return silent_ || !words_.empty(); });
			if(words_.empty()) return;
			words.swap(words_);
		}
		said_.notify_all();
		for(const Word& word : words) {
			try {
				word();
			} catch(...) {
				continue; // whoever can't be told is gone
			}
		}
	}
}

} // namespace affresco::server
