/// @file
/// The listener's WebSockets and event streams on the loopback.

#include "http_client.hpp"

#include <affresco/core/Channel.hpp>
#include <affresco/core/Executor.hpp>
#include <affresco/http/Router.hpp>
#include <affresco/http/Server.hpp>
#include <affresco/http/SocketChannel.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): a frame that didn't come fails its test
namespace affresco::http {
namespace {

using namespace std::chrono_literals;
using test::HttpClient;
using Kind = net::FrameEvent::Kind; ///< Of a frame.

/// A list that several threads use.
template <class T> class Shared {
public:
	/// Adds something.
	/// @param item It.
	void add(T item) {
		const std::scoped_lock lock(mutex_);
		items_.push_back(std::move(item));
	}
	/// What there is.
	/// @return It.
	std::vector<T> all() const {
		const std::scoped_lock lock(mutex_);
		return items_;
	}

private:
	mutable std::mutex mutex_; ///< Guards items_.
	std::vector<T> items_;     ///< They.
};

/// What a socket's or a stream's end was told to.
struct Seen {
	Shared<std::string> messages;                 ///< In order.
	Shared<std::shared_ptr<Socket>> sockets;      ///< Those that opened.
	Shared<std::shared_ptr<EventStream>> streams; ///< The same for streams.
	std::atomic<int> closed{0};                   ///< How many closed.
};

/// A route whose socket answers each message with itself.
/// @param seen Sees all of it.
/// @return It.
Route echo(const std::shared_ptr<Seen>& seen) {
	return {.path = "/live", .socket = [seen](const Call& call) {
		        if(call.query == "no") return Admission{.status = 401};
		        const auto open = [seen](const std::shared_ptr<Socket>& socket) {
			        seen->sockets.add(socket);
			        return SocketEvents{.message =
					                        [seen, socket](const std::string& message) {
				                                if(message == "throw") throw std::runtime_error("no");
				                                seen->messages.add(message);
				                                socket->send("echo " + message);
			                                },
					                    .closed = [seen] { ++seen->closed; }};
		        };
		        return Admission{.cookies = {{.name = "seen", .value = "1"}},
				                 .protocol = call.query == "protocol" ? "affresco" : "",
				                 .open = open};
	        }};
}

/// A route that opens a stream.
/// @param seen Sees all of it.
/// @return It.
Route watch(const std::shared_ptr<Seen>& seen) {
	return {.path = "/watch", .handler = [seen](const Call& call) {
		        Answer answer;
		        answer.stream = [seen, last = call.lastEvent](std::shared_ptr<EventStream> stream) {
			        stream->send({.data = "after " + last, .id = "1"});
			        seen->streams.add(std::move(stream));
			        return StreamEvents{.closed = [seen] { ++seen->closed; }};
		        };
		        return answer;
	        }};
}

/// A server with both.
/// @param seen Sees what happens.
/// @param limits Its limits.
/// @return It.
std::unique_ptr<Server> serve(const std::shared_ptr<Seen>& seen, Limits limits = {}) {
	const auto router = std::make_shared<Router>();
	router->add(echo(seen));
	router->add(watch(seen));
	limits.requestBurst = limits.requestsPerSecond = 1e6;
	return std::make_unique<Server>(router, ServerOptions{.listen = "127.0.0.1:0", .limits = limits});
}

TEST_CASE("http sockets: messages both ways, and the end") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen);
	HttpClient client(server->port());
	const std::string head = client.upgrade("/live");
	CHECK(head.starts_with("HTTP/1.1 101 Switching Protocols\r\n"));
	CHECK(head.contains("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n")); // the RFC's own example
	CHECK(head.contains("Set-Cookie: seen=1;"));
	for(int i = 0; i < 100; ++i) client.frame(net::Opcode::Text, std::to_string(i));
	for(int i = 0; i < 100; ++i) CHECK(client.next().value().data == "echo " + std::to_string(i));
	client.frame(net::Opcode::Ping, "are you there");
	const std::string pong = net::encodeFrame(net::Opcode::Pong, "are you there");
	CHECK(client.bytes(pong.size()) == pong);
	client.frame(net::Opcode::Close, net::closePayload(1000, "bye"));
	const auto close = client.next();
	REQUIRE(close);
	CHECK((close->kind == Kind::Close && close->code == 1000));
	CHECK(client.closed());
	CHECK(test::until([&seen] { return seen->closed == 1; }));
	CHECK_FALSE(seen->sockets.all().at(0)->open());
	CHECK_FALSE(seen->sockets.all().at(0)->send("late"));
	CHECK(test::until([&server] { return server->connections() == 0; }));
}

TEST_CASE("http sockets: requests that don't become one") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen);
	const auto upgrade = [&server](const std::string& target, const std::string& lines = {}) {
		HttpClient client(server->port());
		return client.upgrade(target, lines);
	};
	CHECK(upgrade("/live?no").starts_with("HTTP/1.1 401"));
	CHECK(upgrade("/other").starts_with("HTTP/1.1 404"));
	CHECK(upgrade("/live", "Origin: https://evil.example\r\n").starts_with("HTTP/1.1 403"));
	CHECK(upgrade("/live?protocol").starts_with("HTTP/1.1 400")); // it didn't offer it
	CHECK(upgrade("/live?protocol", "Sec-WebSocket-Protocol: other, affresco\r\n")
	          .contains("Sec-WebSocket-Protocol: affresco\r\n"));
	HttpClient plain(server->port());
	const std::string asked = plain.ask("GET", "/live");
	CHECK(asked.starts_with("HTTP/1.1 426"));
	CHECK(asked.contains("Upgrade: websocket\r\n"));
}

TEST_CASE("http sockets: frames that come with the request, and frames against the rules") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen, {.messageBytes = 100});
	const auto ending = [&server](const std::string& bytes) {
		HttpClient client(server->port());
		client.send(client.request("GET", "/live",
		                           "Connection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
		                           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n") +
		            bytes);
		client.answer();
		const auto event = client.next();
		return event ? std::to_string(event->code) + event->data : std::string("nothing");
	};
	const std::array<std::uint8_t, 4> mask{9, 8, 7, 6};
	CHECK(ending(net::encodeFrame(net::Opcode::Text, "early", mask)) == "0echo early");
	CHECK(ending(net::encodeFrame(net::Opcode::Text, "unmasked")).starts_with("1002"));
	CHECK(ending(net::encodeFrame(net::Opcode::Text, std::string(101, 'x'), mask)).starts_with("1009"));
	CHECK(ending(net::encodeFrame(net::Opcode::Text, "\xFF", mask)).starts_with("1007"));
	CHECK(ending(net::encodeFrame(net::Opcode::Text, "throw", mask)).starts_with("1011"));
	CHECK(test::until([&seen] { return seen->closed == 5; }));
}

TEST_CASE("http sockets: a caller can't outrun its server, nor a reader make it hold without end") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen, {.messagesWaiting = 4, .queuedBytes = 1'000'000});
	HttpClient fast(server->port());
	fast.upgrade("/live");
	constexpr int count = 2000;
	std::thread sender([&fast] {
		for(int i = 0; i < count; ++i) fast.frame(net::Opcode::Text, std::to_string(i));
	});
	CHECK(test::until([&seen] { return seen->messages.all().size() == count; }));
	sender.join();
	CHECK(seen->messages.all().back() == std::to_string(count - 1));

	HttpClient slow(server->port());
	slow.upgrade("/live");
	CHECK(test::until([&seen] { return seen->sockets.all().size() == 2; }));
	const std::shared_ptr<Socket> socket = seen->sockets.all().at(1);
	const std::string much(100'000, 'x');
	CHECK(test::until([&] { return !socket->send(much); })); // nobody reads: the system's buffers fill, then ours
	CHECK_FALSE(socket->open());
	CHECK(test::until([&seen] { return seen->closed == 1; }));
	fast.close();
	CHECK(test::until([&server] { return server->connections() == 0; }));
}

TEST_CASE("http sockets: heartbeats") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen, {.heartbeat = 40ms});
	HttpClient answers(server->port());
	HttpClient silent(server->port());
	answers.upgrade("/live");
	silent.upgrade("/live");
	for(int i = 0; i < 5; ++i) {
		const auto ping = answers.next();
		REQUIRE(ping);
		CHECK(ping->kind == Kind::Ping);
		answers.frame(net::Opcode::Pong, ping->data);
	}
	CHECK(silent.closed()); // it never answered
	CHECK(test::until([&seen] { return seen->closed == 1; }));
	CHECK(server->connections() == 1);
}

TEST_CASE("http streams: events, where one was, and its end") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen, {.heartbeat = 40ms});
	HttpClient client(server->port());
	client.send(client.request("GET", "/watch", "Last-Event-ID: 41\r\n"));
	const std::string head = client.readTo("\r\n\r\n");
	CHECK(head.contains("Content-Type: text/event-stream\r\n"));
	CHECK(head.contains("Cache-Control: no-store\r\n"));
	CHECK_FALSE(head.contains("Content-Length"));
	CHECK(client.readTo("\n\n") == "id: 1\ndata: after 41\n\n");
	CHECK(client.readTo("\n\n") == ":\n\n"); // a heartbeat
	CHECK(test::until([&seen] { return seen->streams.all().size() == 1; }));
	const auto stream = seen->streams.all().at(0);
	CHECK(stream->send({.data = "x", .id = "2"}));
	CHECK(client.readTo("2\ndata: x\n\n").ends_with("id: 2\ndata: x\n\n"));
	stream->close();
	CHECK(client.closed());
	CHECK(test::until([&seen] { return seen->closed == 1; }));
	CHECK_FALSE(stream->send({.data = "late"}));

	HttpClient leaves(server->port());
	leaves.send(leaves.request("GET", "/watch"));
	CHECK(leaves.readTo("\n\n").ends_with("after \n\n"));
	leaves.close();
	CHECK(test::until([&seen] { return seen->closed == 2; }));
}

TEST_CASE("http streams and sockets: a polite end tells them") {
	const auto seen = std::make_shared<Seen>();
	const auto server = serve(seen);
	HttpClient socket(server->port());
	HttpClient stream(server->port());
	socket.upgrade("/live");
	stream.send(stream.request("GET", "/watch"));
	CHECK(stream.readTo("\n\n").contains("200 OK"));
	CHECK(test::until([&seen] { return seen->sockets.all().size() + seen->streams.all().size() == 2; }));
	std::thread reader([&] {
		const auto close = socket.next();
		CHECK((close && close->kind == Kind::Close && close->code == 1001));
		socket.close();
		CHECK(stream.closed());
		stream.close();
	});
	CHECK(server->drain(20s));
	reader.join();
	CHECK(test::until([&seen] { return seen->closed == 2; }));
}

TEST_CASE("http streams and sockets: the server goes while they are open") {
	const auto seen = std::make_shared<Seen>();
	auto server = serve(seen);
	HttpClient client(server->port());
	client.upgrade("/live");
	CHECK(test::until([&seen] { return seen->sockets.all().size() == 1; }));
	server.reset();
	CHECK(client.closed());
	const auto socket = seen->sockets.all().at(0);
	socket->send("to nobody"); // what is still held does nothing
	socket->close();
	CHECK_FALSE(socket->open());
}

/// An executor that a test turns by hand.
class Turns final : public Executor {
public:
	/// Queues a task.
	/// @param task It.
	void post(std::function<void()> task) override {
		const std::scoped_lock lock(mutex_);
		tasks_.push_back(std::move(task));
	}
	/// Runs what there is.
	/// @return true.
	bool turn() {
		std::vector<std::function<void()>> tasks;
		{
			const std::scoped_lock lock(mutex_);
			tasks.swap(tasks_);
		}
		runTasks(tasks);
		return true;
	}

private:
	std::mutex mutex_;                         ///< Guards tasks_.
	std::vector<std::function<void()>> tasks_; ///< In order.
};

TEST_CASE("http sockets: one as a channel") {
	Turns turns;
	std::unique_ptr<Channel> channel;
	std::vector<std::string> told;
	int closed = 0;
	const auto router = std::make_shared<Router>();
	const auto open = openChannel(
	    turns,
	    [&](std::unique_ptr<Channel> opened) {
		    channel = std::move(opened);
		    channel->onMessage.connect([&](const std::string& message) { told.push_back(message); });
		    channel->onClosed.connect([&] { ++closed; });
	    },
	    8);
	router->add({.path = "/live", .socket = [open](const Call&) { return Admission{.open = open}; }});
	const Server server(router, {.listen = "127.0.0.1:0"});
	HttpClient client(server.port());
	client.upgrade("/live");
	client.frame(net::Opcode::Text, "one");
	client.frame(net::Opcode::Text, "two");
	CHECK(test::until([&] { return turns.turn() && told.size() == 2; }));
	channel->send("back");
	CHECK(client.next().value().data == "back");
	for(int i = 0; i < 9; ++i) client.frame(net::Opcode::Text, "more"); // the executor doesn't turn
	CHECK(client.next().value().code == 1008);
	client.close();
	CHECK(test::until([&] { return turns.turn() && closed == 1; }));
	channel.reset();

	HttpClient second(server.port());
	second.upgrade("/live");
	CHECK(test::until([&] { return turns.turn() && channel != nullptr; }));
	channel.reset();
	CHECK(second.next().value().code == 1000);
	CHECK(second.closed());
}

} // namespace
} // namespace affresco::http
// NOLINTEND(bugprone-unchecked-optional-access)
