/// @file
/// Watches as event streams (Streams.hpp).

#include "affresco/api/Streams.hpp"

#include <affresco/core/Log.hpp>

#include <utility>

namespace affresco::api {

void Relay::tell(http::Event event, bool last) {
	std::shared_ptr<http::EventStream> stream;
	{
		const std::scoped_lock lock(mutex_);
		if(ended_) return;
		if(!stream_) {
			if(waiting_.size() >= maxWaiting) last = true; // it comes back, and is answered whole
			else waiting_.push_back(std::move(event));
		} else {
			(void)stream_->send(event); // it only queues; within the lock, so that events keep their order
		}
		ended_ = last;
		if(ended_) stream = stream_;
	}
	if(stream) stream->close();
}

void Relay::open(const std::shared_ptr<http::EventStream>& stream) {
	bool over = false;
	{
		const std::scoped_lock lock(mutex_);
		for(const http::Event& event : waiting_) (void)stream->send(event);
		waiting_.clear();
		stream_ = stream;
		over = ended_;
	}
	if(over) stream->close();
}

void Relay::end() {
	std::shared_ptr<http::EventStream> stream;
	{
		const std::scoped_lock lock(mutex_);
		ended_ = true;
		stream = stream_;
	}
	if(stream) stream->close();
}

Once::~Once() { now(); }

void Once::now() noexcept {
	try { // it is called as an answer goes, too: nothing above it could do anything about a failure
		std::function<void()> what;
		{
			const std::scoped_lock lock(mutex_);
			std::swap(what, what_);
		}
		if(what) what();
	} catch(...) {
		log(LogLevel::Error, "api: a stream has ended, and what follows its end failed");
	}
}

http::Answer streamAnswer(std::shared_ptr<Relay> relay, std::function<void()> ended) {
	http::Answer answer;
	answer.type = "text/event-stream";
	auto once = std::make_shared<Once>(std::move(ended));
	answer.stream = [relay = std::move(relay),
	                 once = std::move(once)](const std::shared_ptr<http::EventStream>& stream) {
		relay->open(stream);
		return http::StreamEvents{.closed = [once] { once->now(); }};
	};
	return answer;
}

} // namespace affresco::api
