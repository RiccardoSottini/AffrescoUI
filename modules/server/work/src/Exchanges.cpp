/// @file
/// The network, and answers written down beforehand (Exchanges.hpp).

#include "affresco/server/Exchanges.hpp"

#include <affresco/core/Executor.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/net/Url.hpp>
#include <affresco/notation/Notation.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace affresco::server {

namespace {

/// Runs what the network posts, on the thread that waits for it.
class Waiting final : public Executor {
public:
	void post(std::function<void()> task) override {
		{
			const std::scoped_lock lock(mutex_);
			tasks_.push_back(std::move(task));
		}
		posted_.notify_one();
	}
	/// Runs what is posted until something is so. @param done It. @param until When to stop waiting.
	/// @return Whether it is.
	bool run(const std::function<bool()>& done, std::chrono::steady_clock::time_point until) {
		std::vector<std::function<void()>> now;
		while(!done()) {
			{
				std::unique_lock lock(mutex_);
				if(!posted_.wait_until(lock, until, [this] { return !tasks_.empty(); })) return false;
				now.swap(tasks_);
			}
			runTasks(now);
		}
		return true;
	}

private:
	std::mutex mutex_;                         ///< Guards the tasks.
	std::condition_variable posted_;           ///< One was posted.
	std::vector<std::function<void()>> tasks_; ///< Them.
};

/// The network, one call at a time.
class NetworkCalls {
public:
	/// Opens it. @param options How.
	explicit NetworkCalls(const NetworkOptions& options) : client_(waiting_, clientOptions(options)) {}

	/// Sends a call. @param call It. @return The answer. @throws CallFailed If none came.
	Reply send(const OutgoingCall& call) {
		const std::string name = call.connection + "." + call.operation;
		const std::optional<net::Url> url = net::parseUrl(call.url);
		if(!url || client_.allow(url->scheme + "://" + url->authority())) // only what a connection declares
			throw CallFailed(name + " can't be called: its address isn't one a server may call.", false);
		network::Request request;
		request.method = call.method;
		request.url = call.url;
		request.headers = call.headers;
		request.body = call.body;
		request.timeout = std::chrono::milliseconds(call.timeoutMs);
		request.maxBodyBytes = call.maxBytes;
		std::optional<Reply> reply;
		std::optional<network::Failure> failure;
		network::Handlers handlers;
		handlers.done = [&](network::Response response) {
			reply = Reply{.status = response.status, .body = std::move(response.body)};
		};
		handlers.failed = [&](network::Failure failed) { failure = std::move(failed); };
		const std::unique_ptr<network::Transfer> transfer = client_.start(std::move(request), std::move(handlers));
		const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(call.timeoutMs + 5000);
		(void)waiting_.run([&] { return reply || failure; }, until);
		if(reply) return std::move(*reply);
		if(!failure) throw CallFailed(name + " never answered.", true);
		if(failure->code == "status") return {.status = failure->status}; // what it said may quote what was sent
		throw CallFailed(name + " gave no answer: " + failure->message,
		                 failure->code == "network" || failure->code == "timeout");
	}

private:
	/// The client's options. @param options What was asked. @return They.
	static net::ClientOptions clientOptions(const NetworkOptions& options) {
		net::ClientOptions made;
		made.proxy = options.proxy.value_or("");
		made.caFile = options.caFile;
		if(!options.proxy) // through a proxy, the address connected to is the proxy's
			made.privateHosts = std::vector<std::string>(options.privateHosts.begin(), options.privateHosts.end());
		return made;
	}

	Waiting waiting_;    ///< Where answers arrive; outlives the client.
	net::Client client_; ///< The network.
};

/// Whether what a program gave holds at least some values. @param given It. @param some They. @return true if so.
bool holds(const json& given, const json& some) {
	if(!some.is_object()) return given == some;
	if(!given.is_object()) return false;
	return std::ranges::all_of(some.items(), [&](const auto& member) {
		return given.contains(member.key()) && holds(given[member.key()], member.value());
	});
}

/// What makes two calls the same to whoever is called. @param call A call. @return Its `Idempotency-Key`, or "".
std::string keyOf(const OutgoingCall& call) {
	constexpr std::string_view wanted = "idempotency-key";
	for(const auto& [name, value] : call.headers)
		if(std::ranges::equal(name, wanted, [](char one, char other) {
			   return (one >= 'A' && one <= 'Z' ? static_cast<char>(one - 'A' + 'a') : one) == other;
		   }))
			return value;
	return "";
}

/// Whether a file's value is an answer. @param one It. @return true if it has an operation and an answer's status.
bool isAnswer(const json& one) {
	if(!one.is_object() || !one.contains("operation") || !one["operation"].is_string()) return false;
	const json answer = one.value("answer", json());
	return answer.is_object() && answer.contains("status") && answer["status"].is_number_integer();
}

} // namespace

Exchange networkExchange(const NetworkOptions& options) {
	return [calls = std::make_shared<NetworkCalls>(options)](const OutgoingCall& call) { return calls->send(call); };
}

json readData(const std::string& file) {
	constexpr std::uintmax_t largest = std::uintmax_t{1} << 20U;
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(file, error);
	if(error || size > largest)
		throw ProgramError({{true, "it can't be read, or holds more than 1 MiB", file, 0, 0, ""}});
	const std::ifstream in(file, std::ios::binary);
	std::ostringstream text;
	text << in.rdbuf();
	try {
		return notation::read(text.str(), notation::Notation::Lisp);
	} catch(const std::exception& wrong) {
		throw ProgramError({{true, wrong.what(), file, 0, 0, ""}});
	}
}

void Answers::read(const std::string& file) {
	const json data = readData(file);
	const auto fail = [&](const std::string& message) { throw ProgramError({{true, message, file, 0, 0, ""}}); };
	if(!data.is_object() || !data.contains("connection") || !data["connection"].is_string() ||
	   !data.contains("answers") || !data["answers"].is_array())
		fail("a file of answers is {:connection name :answers [...]}");
	for(const json& one : data["answers"]) {
		if(!isAnswer(one)) fail("an answer is {:operation name :answer {:status 200 :body {...}}}");
		Written written;
		written.when = one.value("when", json::object());
		written.nth = one.contains("nth") && one["nth"].is_number_unsigned() ? one["nth"].get<std::size_t>() : 0;
		written.reply.status = one["answer"]["status"].get<int>();
		if(one["answer"].contains("body")) written.reply.body = one["answer"]["body"].dump();
		written_[data["connection"].get<std::string>() + "." + one["operation"].get<std::string>()].push_back(
		    std::move(written));
	}
}

Reply Answers::answer(const OutgoingCall& call) {
	const std::string name = call.connection + "." + call.operation;
	const std::size_t nth = ++counts_[name];
	calls_.push_back(call);
	for(const Written& one : written_[name])
		if((one.nth == 0 || one.nth == nth) && holds(call.with, one.when)) {
			if(call.method != "GET" && one.reply.status < 400) did_[name].push_back(keyOf(call));
			return one.reply;
		}
	throw CallFailed("No answer is written down for this call to " + name + ".", false);
}

std::map<std::string, std::size_t> Answers::effects() const {
	std::map<std::string, std::size_t> times;
	for(const auto& [name, keys] : did_) {
		const std::set<std::string> apart(keys.begin(), keys.end());
		const auto without = static_cast<std::size_t>(std::ranges::count(keys, ""));
		times[name] = apart.size() - (without > 0 ? 1 : 0) + without;
	}
	return times;
}

} // namespace affresco::server
