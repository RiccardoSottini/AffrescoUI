/// @file
/// @brief What both builds do with a response's body as it arrives (http/Worker.hpp): the curl worker's callbacks and
/// the browser's fetch hand their bytes to the same acceptor, so the two can't drift apart.

#include "http/Worker.hpp"

#include <algorithm>
#include <utility>

namespace affresco::net {

namespace {

/// @brief Posts a chunk of a byte stream's body, in parts of at most its maxBodyBytes.
/// @param job The job.
/// @param chunk The bytes.
/// @return false if too many events wait for the main thread.
bool postBytes(const Job& job, std::string_view chunk) {
	const std::size_t part = std::max<std::size_t>(job.request.maxBodyBytes, 1);
	for(std::size_t at = 0; at < chunk.size(); at += part) {
		if(job.delivery->undelivered > job.maxUndelivered) return false;
		postEvent(*job.executor, job.delivery, {"bytes", std::string(chunk.substr(at, part)), {}});
	}
	return true;
}

/// @brief Feeds a stream's parser.
/// @param job The job, whose parser exists.
/// @param chunk The bytes.
/// @return false if the parser went over its limit, or too many events wait for the main thread.
bool feedStream(Job& job, std::string_view chunk) {
	const bool fed = job.events ? job.events->feed(chunk) : job.lines->feed(chunk);
	return fed && job.delivery->undelivered <= job.maxUndelivered;
}

/// @brief Keeps bytes of a body that isn't a stream, within its maxBodyBytes.
/// @param job The job.
/// @param bytes The bytes.
/// @return false if the body would go over its limit (nothing is kept then).
bool keepBody(Job& job, std::string_view bytes) {
	if(bytes.size() > job.request.maxBodyBytes - std::min(job.body.size(), job.request.maxBodyBytes)) return false;
	job.body.append(bytes);
	return true;
}

} // namespace

void startStream(Job& job) {
	if(job.request.stream == network::Stream::Bytes) return; // the chunks go out as they are (acceptBody)
	EventSink sink = [&job](network::StreamEvent event) { postEvent(*job.executor, job.delivery, std::move(event)); };
	if(job.request.stream == network::Stream::Events)
		job.events = std::make_unique<EventStreamParser>(job.request.maxBodyBytes, std::move(sink));
	else
		job.lines = std::make_unique<LineStreamParser>(job.request.maxBodyBytes, std::move(sink));
}

bool acceptBody(Job& job, std::string_view bytes) {
	bool accepted = true;
	if(job.request.stream == network::Stream::Bytes && job.headersDone && job.status >= 200 && job.status < 300)
		accepted = postBytes(job, bytes);
	else if(job.streaming() && (job.events || job.lines))
		accepted = feedStream(job, bytes);
	else
		accepted = keepBody(job, bytes);
	if(!accepted) job.tooLarge = true;
	return accepted;
}

} // namespace affresco::net
