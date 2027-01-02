/// @file
/// The running app at the other end of its agent socket (HostLink.hpp).

#include "bridge/HostLink.hpp"

#include "TaskQueue.hpp"
#include "bridge/Text.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace affresco::mcp {

namespace {

/// Gives a number that is a whole one.
/// @param value The value.
/// @return It, or nothing.
std::optional<std::int64_t> wholeNumber(const json& value) {
	if(!value.is_number_integer()) return std::nullopt;
	return value.get<std::int64_t>();
}

/// Says a run's outcome nobody waited for: its number, command and outcome, and the error or how many changes it made.
/// @param message The host's message.
/// @return The news.
json runNews(const json& message) {
	const std::string outcome = textMember(message, "type");
	json detail = outcome == "rejected" ? member(message, "error") : member(message, "changes");
	if(outcome != "rejected" && member(message, "changed").is_array()) detail = member(message, "changed").size();
	return {{"run", member(message, "run")}, {"command", member(message, "command")}, {"outcome", outcome},
	        {"detail", std::move(detail)}};
}

} // namespace

void checkSocketFolder(const std::filesystem::path& folder) {
	const std::string where = folder.string();
	std::error_code error;
	const std::filesystem::file_status status = std::filesystem::symlink_status(folder, error);
	if(status.type() == std::filesystem::file_type::not_found) return;
	bool owned = status.type() == std::filesystem::file_type::directory;
	unsigned mode = 0;
#ifndef _WIN32
	struct stat info{};
	owned = owned && ::lstat(folder.c_str(), &info) == 0 && info.st_uid == ::getuid();
	mode = static_cast<unsigned>(info.st_mode) & 07777U;
#endif
	if(!owned)
		throw std::runtime_error(where + " is not a directory owned by this user: remove it or pass --socket DIR");
	// The host makes it 0700; a folder others may enter or write lets them swap the socket for their own
	if((mode & 077U) == 0) return;
	std::string octal;
	for(unsigned rest = mode; rest != 0; rest /= 8) octal.insert(octal.begin(), static_cast<char>('0' + rest % 8));
	throw std::runtime_error(where + " is open to other users (mode " + octal + "): chmod 700 it or pass --socket DIR");
}

/// One connection and the thread that takes its messages.
struct HostLink::Connection {
	TaskQueue queue;                  ///< What the channel delivers through.
	std::unique_ptr<Channel> channel; ///< The channel.
	std::thread thread;               ///< Serves the queue.

	Connection() = default;
	/// Finishes, then closes the channel.
	~Connection() { finish(); }
	/// Stops the thread and waits for it: no message is taken any more. Never on that thread.
	void finish() {
		queue.stop();
		if(thread.joinable()) thread.join();
	}
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;
};

HostLink::HostLink(HostOptions options) : options_(std::move(options)) {}

// NOLINTNEXTLINE(bugprone-exception-escape): only a lock or a join the system refuses throws, which ends the program
HostLink::~HostLink() {
	stop();
	std::vector<std::shared_ptr<Connection>> all;
	{
		const std::scoped_lock lock(mutex_);
		all.swap(ended_);
		if(connection_) all.push_back(std::exchange(connection_, nullptr));
	}
	// Before any is freed: a message being taken may hold its own connection, and must not be the one to free it
	for(const std::shared_ptr<Connection>& connection : all) connection->finish();
}

void HostLink::ensure() {
	const std::scoped_lock one(connecting_);
	std::vector<std::shared_ptr<Connection>> ended; // freed here, off their own threads and outside the lock
	{
		const std::scoped_lock lock(mutex_);
		ended.swap(ended_);
		if(stopped_) throw std::runtime_error("stopped");
		if(connection_) return;
	}
	// Before starting a host too: it must not be started into a folder others could control, and its socket waited for
	// there; checked again after, as the start may have made the folder
	checkSocketFolder(options_.socket.parent_path());
	std::error_code error;
	if(!std::filesystem::exists(options_.socket, error) && options_.launch) {
		launchHost();
		checkSocketFolder(options_.socket.parent_path());
	}
	const auto connection = std::make_shared<Connection>();
	try {
		connection->channel = options_.connect(connection->queue);
	} catch(const std::exception&) {
		throw std::runtime_error("no AffrescoUI host is listening at " + options_.socket.string() +
		                         ". Start one: ./build/affrescoui_launcher");
	}
	connection->channel->onMessage.connect([this](const std::string& line) { receive(line); });
	connection->channel->onClosed.connect([this, ended = connection.get()] { closed(ended); });
	{
		const std::scoped_lock lock(mutex_);
		connection_ = connection;
	}
	connection->thread = std::thread([&queue = connection->queue] { queue.serve(); });
	options_.log("connected to " + options_.socket.string());
}

void HostLink::launchHost() {
	options_.log("no host running: starting " + options_.launchName);
	options_.launch();
	std::error_code error;
	for(int tries = 0; tries < 50 && !std::filesystem::exists(options_.socket, error); ++tries) {
		std::unique_lock lock(mutex_);
		if(changed_.wait_for(lock, std::chrono::milliseconds(100), [this] { return stopped_; })) return;
	}
}

void HostLink::receive(const std::string& line) {
	json message;
	try {
		message = parseUntrusted(line);
	} catch(const std::exception&) {
		return; // a line that isn't a message costs that line
	}
	if(!message.is_object() || settle(message)) return;
	const std::string kind = textMember(message, "type");
	if(kind == "request" || kind == "cancel") {
		options_.request(message);
		return;
	}
	json news = newsOf(message);
	if(news.is_null()) return;
	const std::scoped_lock lock(mutex_);
	if(news_.size() == maxNews) {
		news_.pop_front();
		++dropped_;
	}
	news_.push_back(std::move(news));
}

void HostLink::closed(const Connection* connection) {
	{
		const std::scoped_lock lock(mutex_);
		if(connection_.get() != connection) return;
		ended_.push_back(std::exchange(connection_, nullptr)); // freed by the next ensure(), off this thread
		for(const auto& [id, waiter] : waiting_) waiter->lost = true;
		changed_.notify_all();
	}
	options_.log("the host closed the connection");
}

bool HostLink::settle(const json& message) {
	const std::string kind = textMember(message, "type");
	const std::string id = textMember(message, "id");
	const std::optional<std::int64_t> number = wholeNumber(member(message, "run"));
	const std::scoped_lock lock(mutex_);
	// A waiter takes one answer: an outcome that follows before request() lets it go is a run's, below
	if(const auto waiter = waiting_.find(id); !id.empty() && kind != "request" && waiter != waiting_.end() &&
	                                          !waiter->second->answered) {
		if(kind == "waiting" && number) { // before the waiter wakes, so an outcome that follows at once has a place
			runs_.remove_if([&number](const Run& run) { return run.number == *number; });
			runs_.push_back({.number = *number, .outcome = std::nullopt});
			if(runs_.size() > maxRuns) runs_.pop_front();
		}
		waiter->second->answer = message;
		waiter->second->answered = true;
		changed_.notify_all();
		return true;
	}
	if((kind != "ran" && kind != "rejected") || !number) return false;
	const auto run = std::ranges::find(runs_, *number, &Run::number);
	if(run == runs_.end() || run->outcome) return false;
	run->outcome = message;
	changed_.notify_all();
	return true;
}

json HostLink::newsOf(const json& message) {
	const std::string kind = textMember(message, "type");
	if(kind == "event") return {{"event", member(message, "name")}, {"data", member(message, "data")}};
	if((kind == "applied" || kind == "rejected") && message.contains("proposal")) // a reviewer decided
		return {{"proposal", message["proposal"]}, {"outcome", kind == "applied" ? "merged" : "rejected"},
		        {"revision", member(message, "revision")}, {"detail", member(message, "error")}};
	if((kind == "ran" || kind == "rejected") && wholeNumber(member(message, "run"))) return runNews(message);
	if(kind == "committed") {
		const std::scoped_lock lock(mutex_);
		committed_ = true;
		return {{"committed", member(message, "revision")}, {"commit", member(message, "short")},
		        {"author", member(message, "author")}, {"committer", member(message, "committer")},
		        {"message", member(message, "message")}};
	}
	if(kind == "review") return reviewNews(message);
	if(kind == "error") return {{"error", member(message, "message")}};
	return {};
}

json HostLink::reviewNews(const json& message) {
	json grants = json::array();
	const json& given = member(message, "grants");
	if(given.is_array())
		for(const json& grant : given)
			if(grant.is_object()) grants.push_back(member(grant, "rule"));
	const std::scoped_lock lock(mutex_);
	json rules = json::array({member(message, "mode"), std::move(grants)});
	if(rules == rules_) return {};
	rules_ = std::move(rules);
	return {{"mode", rules_[0]}, {"grants", rules_[1]}};
}

void HostLink::send(const json& message) {
	ensure();
	std::shared_ptr<Connection> connection;
	{
		const std::scoped_lock lock(mutex_);
		connection = connection_;
	}
	if(!connection) throw std::runtime_error("lost the connection to the host");
	connection->channel->send(message.dump(-1, ' ', false, json::error_handler_t::replace));
	const std::scoped_lock lock(mutex_);
	// It may be the last to hold a connection that ended meanwhile: freed later, off the connection's own thread
	if(connection != connection_) ended_.push_back(std::move(connection));
}

json HostLink::request(json message) {
	const auto waiter = std::make_shared<Waiter>();
	std::string id;
	{
		const std::scoped_lock lock(mutex_);
		id = "mcp-" + std::to_string(nextId_++);
		waiting_[id] = waiter;
	}
	// Takes the request off the list however the wait ends
	const auto forget = [this, &id] {
		const std::scoped_lock lock(mutex_);
		waiting_.erase(id);
	};
	try {
		message["id"] = id;
		send(message);
	} catch(...) {
		forget();
		throw;
	}
	{
		std::unique_lock lock(mutex_);
		changed_.wait_for(lock, options_.timeout,
		                  [&] { return waiter->answered || waiter->lost || stopped_; });
	}
	forget();
	if(waiter->answered) return std::move(waiter->answer);
	const std::scoped_lock lock(mutex_);
	throw std::runtime_error(stopped_       ? "stopped"
	                         : waiter->lost ? "lost the connection to the host"
	                                        : "the host did not answer");
}

std::optional<json> HostLink::awaitRun(const json& run, std::chrono::milliseconds wait) {
	const std::optional<std::int64_t> number = wholeNumber(run);
	if(!number) return std::nullopt;
	std::unique_lock lock(mutex_);
	const auto place = [&] { return std::ranges::find(runs_, *number, &Run::number); };
	changed_.wait_for(lock, wait, [&] {
		const auto found = place();
		return stopped_ || found == runs_.end() || found->outcome;
	});
	const auto found = place();
	if(found == runs_.end()) return std::nullopt;
	std::optional<json> outcome = std::move(found->outcome);
	runs_.erase(found); // an outcome that comes after finds no place, and is news
	return outcome;
}

json HostLink::takeNews() {
	json news = json::array();
	std::size_t dropped = 0;
	{
		const std::scoped_lock lock(mutex_);
		for(json& item : news_) news.push_back(std::move(item));
		news_.clear();
		dropped = std::exchange(dropped_, 0);
		// A commit can add, change or remove commands: list them again before relying on them
		if(std::exchange(committed_, false)) news.push_back({{"commands", "may have changed"}});
	}
	if(dropped > 0)
		options_.log(std::to_string(dropped) + " older events were dropped: get_events keeps the latest " +
		             std::to_string(maxNews));
	return news;
}

void HostLink::stop() {
	const std::scoped_lock lock(mutex_);
	stopped_ = true;
	changed_.notify_all();
}

} // namespace affresco::mcp
