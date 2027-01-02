/// @file
/// The conformance files (tests/exchanges), read, compared, and each played against the example's server.

#include "ApiHarness.hpp"
#include "Served.hpp"

#include <affresco/change/Keys.hpp>
#include <affresco/conform/NetworkWay.hpp>
#include <affresco/conform/Player.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/net/Client.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// Reads a file. @param path It. @return Its text.
std::string textOf(const std::filesystem::path& path) {
	const std::ifstream in(path, std::ios::binary);
	REQUIRE(in.good());
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

/// Every conformance file. @return They, in order.
std::vector<std::filesystem::path> files() {
	std::vector<std::filesystem::path> found;
	for(const auto& entry : std::filesystem::recursive_directory_iterator(AFFRESCOUI_EXCHANGES))
		if(entry.path().extension() == ".jsonl") found.push_back(entry.path());
	std::ranges::sort(found);
	return found;
}

/// Whether a file is played on the live binding, or an agent's: over a socket. @param path It. @return true if so.
bool overLive(const std::filesystem::path& path) {
	const std::string folder = path.parent_path().filename().string();
	return folder == "live" || folder == "change" || folder == "mcp";
}

/// Gives the example's server the records the files need. @param room The server.
void giveRecords(Room& room) {
	const json records = json::parse(textOf(std::filesystem::path(AFFRESCOUI_EXCHANGES) / "records.json"));
	for(const json& dish : records["dishes"]) {
		const auto id = dish["id"].get<std::string>();
		if(room.store.get("dishes", id)) room.store.remove("dishes", id, "test");
		room.give("dishes", dish);
	}
}

/// Runs what other threads leave for this one.
class Tasks final : public Executor {
public:
	/// Leaves a task. @param task It.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
		come_.notify_one();
	}
	/// Runs the tasks there are, waiting for the first. @param most The longest wait.
	void turn(std::chrono::milliseconds most) {
		std::vector<std::function<void()>> now;
		{
			std::unique_lock lock(mutex_);
			come_.wait_for(lock, most, [this] { return !tasks_.empty(); });
			now.swap(tasks_);
		}
		runTasks(now);
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::condition_variable come_;             ///< A task has come.
	std::vector<std::function<void()>> tasks_; ///< Those that wait.
};

/// The example's server, asked without a socket.
class InMemory final : public conform::Way {
public:
	InMemory() { giveRecords(api_.room); }
	/// Whether it can speak for somebody. @param who Who. @return true if so.
	[[nodiscard]] bool speaksFor(const std::string& who) const override { return who == "guest" || who == "kitchen"; }
	/// Brings something about. @param need What. @return Whether it is so.
	bool arrange(const std::string& need) override {
		static const std::set<std::string> already = {"the records", "an hour when the kitchen takes orders",
		                                              "a server that was given the secret paymentsKey"};
		if(already.contains(need)) return true;
		if(need == "an hour when the kitchen takes no orders") {
			*api_.room.clock -= std::int64_t{12} * 3600 * 1000;
			return true;
		}
		if(need == "a server that wasn't given the secret paymentsKey") {
			api_.secret.reset();
			return true;
		}
		if(need != "another program, in which a guest may not hear lineReady") return false;
		json other = readServer(std::string(AFFRESCOUI_EXAMPLES) + "/osteria/server/index.server.lisp");
		json& topic = other["program"]["kitchen"]["work.lisp"]["lineReady"];
		std::string text = topic.get<std::string>();
		topic = text.replace(text.find("guest"), 5, "owner");
		api_.room.server.use(std::make_shared<const Program>(other, "c2"));
		return true;
	}
	/// Asks. @param asked What. @return The answer.
	conform::Said ask(const conform::Asked& asked) override {
		std::vector<http::Header> headers;
		headers.reserve(asked.headers.size() + 1);
		for(const auto& [name, value] : asked.headers) headers.push_back({.name = name, .value = value});
		if(asked.who != "nobody")
			headers.push_back(
			    {.name = "authorization", .value = asked.who == "guest" ? "Bearer table-7" : "Bearer kitchen"});
		const http::Answer answer =
		    api_.send(asked.method, asked.path, headers, asked.body ? asked.body->dump() : std::string());
		conform::Said said{.status = answer.status, .headers = {}, .hasHeaders = true, .body = nullptr};
		const auto known = asked.headers.find("if-none-match");
		if(known != asked.headers.end() && http::matchesTag(known->second, answer.tag)) { // as the listener does
			said.status = 304;
			return said;
		}
		said.headers = {{"content-type", answer.type}, {"etag", answer.tag}};
		for(const http::Header& header : answer.headers) {
			std::string name = header.name;
			std::ranges::transform(name, name.begin(),
			                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			said.headers[name] = header.value;
		}
		if(answer.body) said.body = json::parse(*answer.body);
		if(answer.stream) streams_[asked.stream] = ApiRoom::listen(answer);
		return said;
	}
	/// Takes the next event of a stream. @param stream Which. @return It, or std::nullopt.
	std::optional<conform::Told> next(const std::string& stream) override {
		std::vector<http::Event>& events = streams_[stream].stream->events;
		if(events.empty()) return std::nullopt;
		const http::Event first = events.front();
		events.erase(events.begin());
		return conform::Told{.event = first.name, .id = first.id, .data = json::parse(first.data)};
	}

private:
	ApiRoom api_;                              ///< The server.
	std::map<std::string, Listening> streams_; ///< The streams, by the exchange's name for them.
};

/// New values. @return What makes them.
conform::Names names() {
	return conform::Names([count = 0] mutable { return "value-" + std::to_string(++count); });
}

/// What is wrong with a file. @param text It. @return Why, or "".
std::string faultOf(const std::string& text) {
	try {
		(void)conform::readExchange("file", text);
	} catch(const DocumentError& error) {
		return error.what();
	}
	return "";
}

} // namespace

TEST_CASE("conform: every file is kept by the example's server") {
	std::set<std::string> kinds;
	for(const std::filesystem::path& path : files()) {
		if(overLive(path)) continue; // over a socket, below
		const conform::Exchange exchange = conform::readExchange(path.filename().string(), textOf(path));
		CHECK_FALSE(exchange.about.empty());
		InMemory way;
		const conform::Played played = conform::play(exchange, way, names());
		CHECK_MESSAGE(played.how == conform::Played::How::Kept,
		              exchange.name << ": line " << played.line << ": " << played.why);
		for(const conform::Line& line : exchange.lines) {
			const json& body = line.kind == conform::LineKind::Event ? line.message.value("data", json())
			                                                         : line.message.value("body", json());
			if(body.is_object() && body.contains("kind")) kinds.insert(body["kind"].get<std::string>());
		}
	}
	CHECK(kinds == std::set<std::string>{"behind", "failed", "limit", "missing", "rule", "shape", "signIn"});
}

TEST_CASE("conform: over the network, what is so there is kept, and the rest is skipped") {
	ApiRoom api;
	giveRecords(api.room);
	http::ServerOptions how;
	how.listen = "127.0.0.1:0";
	how.sessionCookie = "sid";
	const http::Server listener(std::make_shared<const http::Router>(std::move(api.router)), how);
	Tasks tasks;
	net::Client client(tasks);
	const std::string address = "http://127.0.0.1:" + std::to_string(listener.port());
	REQUIRE_FALSE(client.allow(address).has_value());
	std::set<std::string> skipped;
	for(const std::filesystem::path& path : files()) {
		if(overLive(path)) continue; // nothing answers there
		const conform::Exchange exchange = conform::readExchange(path.filename().string(), textOf(path));
		conform::NetworkWay way(client, [&](std::chrono::milliseconds most) { tasks.turn(most); },
		                        {.address = address,
		                         .tokens = {{"guest", exchange.name.contains("later") ? "table-8" : "table-7"}},
		                         .has = {"the records", "an hour when the kitchen takes orders",
		                                 "a server that was given the secret paymentsKey"},
		                         .patience = std::chrono::seconds(20),
		                         .quiet = std::chrono::milliseconds(300)});
		conform::Names values([&, count = 0] mutable { return exchange.name + std::to_string(++count); });
		const conform::Played played = conform::play(exchange, way, std::move(values));
		CHECK_MESSAGE(played.how != conform::Played::How::Broken,
		              exchange.name << ": line " << played.line << ": " << played.why);
		if(played.how == conform::Played::How::Skipped) skipped.insert(exchange.name);
	}
	CHECK(skipped == std::set<std::string>{"refused-behind.jsonl", "refused-failed.jsonl", "refused-rule-may.jsonl"});
}

TEST_CASE("conform: the example, served whole, keeps every file that its address can be asked for") {
	const json records = json::parse(textOf(std::filesystem::path(AFFRESCOUI_EXCHANGES) / "records.json"));
	serving::test::Evening osteria({}, records["dishes"], true);
	const change::SigningKey key(std::array<std::uint8_t, 32>{7});
	REQUIRE_FALSE(serving::giveKey(osteria.infrastructure, "leo", key.key()));
	const std::string assistant =
	    osteria.serving->signIn().give({.way = "token", .id = "leo", .to = "agent/assistant"});
	const auto sign = [&key](const std::string& who, const json& decision) -> std::optional<std::string> {
		if(who != "owner") return std::nullopt;
		return key.sign({.server = "osteria",
		                 .proposal = decision["proposal"],
		                 .decision = decision["decision"],
		                 .saw = decision["saw"],
		                 .words = decision["words"],
		                 .by = "leo"});
	};
	const std::string device = osteria.device();
	Tasks tasks;
	net::Client client(tasks);
	const std::string address = "127.0.0.1:" + std::to_string(osteria.serving->port());
	REQUIRE_FALSE(client.allow("http://" + address).has_value());
	REQUIRE_FALSE(client.allow("ws://" + address).has_value());
	std::map<std::string, std::string> skipped;
	for(const std::filesystem::path& path : files()) {
		const conform::Exchange exchange = conform::readExchange(path.filename().string(), textOf(path));
		if(exchange.name.contains("later")) osteria.clock += 60'000; // a whole minute's calls are its own
		conform::NetworkWay way(client, [&](std::chrono::milliseconds most) { tasks.turn(most); },
		                        {.address = "http://" + address,
		                         .tokens = {{"guest", device},
		                                    {"kitchen", osteria.token},
		                                    {"owner", osteria.owner},
		                                    {"assistant", assistant}},
		                         .has = {"the records", "an hour when the kitchen takes orders",
		                                 "a server that was given the secret paymentsKey"},
		                         .patience = std::chrono::seconds(20),
		                         .quiet = std::chrono::milliseconds(300),
		                         .sign = sign});
		conform::Names values([&, count = 0] mutable { return path.string() + std::to_string(++count); });
		const conform::Played played = conform::play(exchange, way, std::move(values));
		CHECK_MESSAGE(played.how != conform::Played::How::Broken,
		              path.string() << ": line " << played.line << ": " << played.why);
		if(played.how == conform::Played::How::Skipped) skipped[exchange.name] = played.why;
		if(exchange.name.contains("later")) osteria.clock += 60'000;
	}
	CHECK(skipped.size() == 3);
	CHECK(skipped.contains("refused-rule-may.jsonl")); // another hour: the command's test asks a server at one
	CHECK(skipped.contains("refused-failed.jsonl"));   // another secret: the same
	CHECK(skipped.contains("refused-behind.jsonl"));   // another program: played in memory, above
}

TEST_CASE("conform: a line that is no message is refused, with its place") {
	CHECK(faultOf("{\"note\":\"a\"}\n\n{\"from\":\"guest\",\"method\":\"GET\",\"path\":\"/\"}").empty());
	CHECK(faultOf("{\"note\":\"a\"}\nno").contains("line 2: this isn't JSON"));
	for(const char* line :
	    {"[]", "{}", R"({"from":"guest"})", R"({"from":"server"})", R"({"from":"server","status":"200"})",
	     R"({"from":"guest","method":"GET","path":"/","times":100000})"})
		CHECK_MESSAGE(faultOf(line).contains("line 1: this is no message"), line);
}

TEST_CASE("conform: a name is anything once, and the same from then on") {
	conform::Names values = names();
	CHECK_FALSE(
	    values.differs({{"id", "<it>"}, {"list", {1, "<two>"}}}, {{"id", 7}, {"list", {1, "b"}}, {"more", 1}}, "body"));
	CHECK(values.filled({{"a", "/x/<it>?y=<two>"}, {"b", "<it>"}}) == json{{"a", "/x/7?y=b"}, {"b", 7}});
	CHECK(values.differs({{"id", "<it>"}}, {{"id", 8}}, "body").value_or("") == "body.id: 7 must be said, and 8 was");
	CHECK(values.differs(json::array({1}), json::array({1, 2}), "body").has_value());
	CHECK(values.differs({{"id", 1}}, json::object(), "body").value_or("").contains("body.id: nothing was said"));
	CHECK(values.filled("<new key>") == values.filled("<new key>"));
	CHECK(values.filled("<new key>") != values.filled("<new other>"));
	CHECK_THROWS_AS((void)values.filled("<never>"), DocumentError);
}

TEST_CASE("conform: a server that does otherwise is told where") {
	InMemory way;
	const auto played = [&](const std::string& text) {
		return conform::play(conform::readExchange("f", text), way, names());
	};
	using How = conform::Played::How;
	const conform::Played wrong = played(R"({"from":"guest","method":"GET","path":"/api/menu"}
{"from":"server","status":404})");
	CHECK(wrong.how == How::Broken);
	CHECK(wrong.line == 2);
	CHECK(wrong.why.starts_with("the status must be 404, and was 200"));
	CHECK(played(R"({"needs":"the moon"})").how == How::Skipped);
	CHECK(played(R"({"from":"cook","method":"GET","path":"/api/menu"})").how == How::Skipped);
	CHECK(played(R"({"from":"guest","type":"hello","protocol":1})").why == "the live binding isn't played here");
	CHECK(played(R"({"from":"server","status":200})").how == How::Broken);
}
