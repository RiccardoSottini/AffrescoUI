/// @file
/// A server's threads (Home.hpp).

#include "affresco/server/Home.hpp"

#include <affresco/server/DeepThread.hpp>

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

bool Home::post(Job job) {
	{
		const std::scoped_lock lock(mutex_);
		if(ending_ || jobs_.size() >= options_.jobs) return false;
		jobs_.push_back(std::move(job));
	}
	woken_.notify_one();
	return true;
}

Answer Home::ask(std::function<Answer(Server&)> question) {
	/// How far the question is.
	enum class Turn : std::uint8_t {
		Waiting, ///< Its turn hasn't come.
		Taken,   ///< It is being asked: whoever asked waits, as long as a run may take.
		GivenUp  ///< Nobody waits any more: it is never asked.
	};
	/// What the two threads share.
	struct Shared {
		std::atomic<Turn> turn{Turn::Waiting}; ///< How far it is.
		std::promise<Answer> answer;           ///< The answer.
	};
	const auto shared = std::make_shared<Shared>();
	std::future<Answer> answer = shared->answer.get_future();
	Refusal busy{.kind = RefusalKind::Limit, .message = "The server is busy: try again in a moment."};
	const bool left = post([shared, question = std::move(question)](Server& server) {
		Turn waiting = Turn::Waiting;
		if(!shared->turn.compare_exchange_strong(waiting, Turn::Taken)) return;
		try {
			shared->answer.set_value(question(server));
		} catch(...) {
			shared->answer.set_exception(std::current_exception());
		}
	});
	if(!left) return busy;
	if(answer.wait_for(options_.patience) != std::future_status::ready) {
		Turn waiting = Turn::Waiting;
		if(shared->turn.compare_exchange_strong(waiting, Turn::GivenUp)) return busy;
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
	return jobs_.size();
}

bool Home::settle(std::chrono::milliseconds most) {
	const auto done = std::make_shared<std::promise<void>>();
	const std::future<void> settled = done->get_future();
	if(!post([this, done](Server&) { say([done] { done->set_value(); }); })) return false;
	return settled.wait_for(most) == std::future_status::ready;
}

std::deque<Home::Job> Home::next() {
	std::unique_lock lock(mutex_);
	(void)woken_.wait_for(lock, options_.pulse, [this] { return ending_ || !jobs_.empty(); });
	return std::exchange(jobs_, {});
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
	auto pulsed = std::chrono::steady_clock::now() - options_.pulse;
	for(;;) {
		const std::deque<Job> jobs = next();
		if(const auto now = std::chrono::steady_clock::now(); now - pulsed >= options_.pulse) {
			pulsed = now;
			std::vector<Job> pulses;
			{
				const std::scoped_lock lock(mutex_);
				pulses = pulses_;
			}
			for(const Job& pulse : pulses) take(*server, pulse);
		}
		for(const Job& job : jobs) take(*server, job);
		const std::scoped_lock lock(mutex_);
		if(ending_ && jobs_.empty()) break;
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
