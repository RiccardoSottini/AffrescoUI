/// @file
/// Unit tests of the device link (modules/shared/net): pairing by a code's secret, the encrypted channel, tickets, the
/// few files given out, and what keeps strangers out. Everything runs on the loopback.

#include "AddressRate.hpp"
#include "devices/DeviceAddress.hpp"
#include "devices/DeviceConnection.hpp"
#include "devices/DeviceKeys.hpp"
#include "devices/DeviceProtocol.hpp"
#include "devices/DeviceSite.hpp"
#include "Helpers.hpp"
#include "HistoryFiles.hpp"
#include "NetServer.hpp"
#include "Tcp.hpp"
#include "websocket/WebSocketFrames.hpp"

#include <affresco/net/DeviceLink.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-unchecked-optional-access): REQUIRE checks each optional first, and a missed one
// throws, failing the test

using namespace affresco;
using namespace affresco::net;
using namespace affresco::net::device;
using namespace std::chrono_literals;

namespace {

/// Writes a file.
/// @param path The file.
/// @param text What it holds.
void write(const std::filesystem::path& path, std::string_view text) {
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}

/// The page of a browser build made for a test, which names its files as tools/web/site.py writes them.
constexpr std::string_view sitePage =
    "<!doctype html><link rel=\"stylesheet\" href=\"page.css\"><script src=\"in.js\" defer></script>"
    "<a href=\"https://example.com/away.js\"></a><a href=\"../secret.js\"></a><img src=\"out.js\">"
    "<img src=\"inner/deep.js\"><img src=\".hidden.js\"><img src=\"notes.txt\"><img src=\"index.html\">"
    "<body data-files=\"{&quot;app.js&quot;:[&quot;app.js&quot;,6],&quot;app.wasm&quot;:[&quot;app.wasm&quot;,7],"
    "&quot;app.data&quot;:[&quot;app.data&quot;,300000],&quot;view.js&quot;:[&quot;view.0123456789ab.js&quot;,4]}\">"
	"page";

/// A browser build made for a test: the page, a program and its data, and what must not be given out.
struct SiteFolder {
	test::TemporaryFolder folder; ///< Where it is.

	/// Writes the files.
	SiteFolder() {
		write(root() / "device.html", sitePage);
		write(root() / "page.css", "style");
		write(root() / "view.js", "view");
		write(root() / "view.0123456789ab.js", "view");
		write(root() / "other.js", "of another page");
		write(root() / "app.js", "script");
		write(root() / "app.js.gz", "packed");
		write(root() / "app.wasm", "program");
		write(root() / "app.data", std::string(300'000, 'd'));
		write(root() / "index.html", "another page");
		write(root() / "notes.txt", "notes");
		write(root() / ".hidden.js", "hidden");
		write(root() / "inner" / "deep.js", "deep");
		write(folder.path() / "secret.js", "outside");
	}
	/// The folder served.
	[[nodiscard]] std::filesystem::path root() const { return folder.path() / "site"; }
};

/// Options that differ in one.
/// @tparam Value Its type.
/// @tparam Given What it is set to, converted.
/// @param option Which.
/// @param value Its value.
template <typename Value, typename Given> DeviceServerOptions with(Value DeviceServerOptions::* option, Given value) {
	DeviceServerOptions options;
	options.*option = static_cast<Value>(value);
	return options;
}

/// A device the server handed over: its channel, and what came through it.
struct Seen {
	DeviceInfo device;                 ///< Who.
	std::unique_ptr<Channel> channel;  ///< Its channel.
	std::vector<std::string> messages; ///< What it sent.
	bool closed = false;               ///< Its channel closed.
};

/// A server on the loopback and its main thread.
struct Server {
	SiteFolder site;                         ///< What it gives out.
	test::ThreadExecutor executor;           ///< Its main thread: the test's.
	std::vector<std::unique_ptr<Seen>> seen; ///< The devices, in the order they came.
	std::unique_ptr<DeviceServer> server;    ///< It; destroyed before the channels it handed over.

	/// Starts it.
	/// @param options What it accepts; the site and the loopback are set here.
	explicit Server(DeviceServerOptions options = {}) {
		options.site = site.root();
		options.loopbackOnly = true;
		server = std::make_unique<DeviceServer>(
		    executor,
		    [this](std::unique_ptr<Channel> channel, DeviceInfo device) {
			    auto entry = std::make_unique<Seen>();
			    entry->device = std::move(device);
			    entry->channel = std::move(channel);
			    entry->channel->onMessage.connect(
			        [at = entry.get()](const std::string& message) { at->messages.push_back(message); });
			    entry->channel->onClosed.connect([at = entry.get()] { at->closed = true; });
			    seen.push_back(std::move(entry));
		    },
		    options);
	}
	/// The server's name in a Host header.
	[[nodiscard]] std::string host() const { return "127.0.0.1:" + std::to_string(server->port()); }
	/// The page's address without a secret.
	[[nodiscard]] std::string page() const { return "http://" + host() + "/device.html"; }
};

/// A device's end made by openDeviceLink(), and what it was told.
struct Device {
	std::vector<std::string> tickets;  ///< What onTicket received.
	std::vector<std::string> messages; ///< What the server sent.
	bool closed = false;               ///< The channel closed.
	std::unique_ptr<Channel> channel;  ///< The channel.

	/// Connects.
	/// @param server The server.
	/// @param url The page's address.
	/// @param ticket The ticket, or empty.
	Device(Server& server, std::string_view url, std::string_view ticket = {})
	    : channel(openDeviceLink(server.executor, url, ticket,
		                         [this](const std::string& given) { tickets.push_back(given); })) {
		if(!channel) return;
		channel->onMessage.connect([this](const std::string& message) { messages.push_back(message); });
		channel->onClosed.connect([this] { closed = true; });
	}
};

/// Sends bytes and reads everything the server answers.
/// @param port The server's port.
/// @param bytes The bytes.
/// @return The answer.
std::string exchange(std::uint16_t port, const std::string& bytes) {
	const auto connection = tcp::Connection::open("127.0.0.1", port);
	REQUIRE(connection);
	REQUIRE(connection->send(bytes, 5s));
	std::string answer;
	while(connection->receive(answer, 5s) == tcp::Received::Data) {
	}
	return answer;
}

/// Asks for a path as a browser does.
/// @param server The server.
/// @param path The path.
/// @param headers Extra header lines, each ending in "\r\n".
/// @param method The method.
/// @return The answer.
std::string get(const Server& server, const std::string& path, const std::string& headers = {},
                const std::string& method = "GET") {
	return exchange(server.server->port(),
	                method + " " + path + " HTTP/1.1\r\nHost: " + server.host() + "\r\n" + headers + "\r\n");
}

/// A device written by hand, for what a real one never sends.
struct RawDevice {
	std::unique_ptr<tcp::Connection> connection;               ///< The socket.
	FrameReader frames{false, maxSealedBytes, Opcode::Binary}; ///< Reads the server's frames.

	/// Upgrades a connection.
	/// @param server The server.
	/// @param origin The Origin header, or empty for the server's own.
	explicit RawDevice(const Server& server, const std::string& origin = {})
	    : connection(tcp::Connection::open("127.0.0.1", server.server->port())) {
		REQUIRE(connection);
		REQUIRE(
		    connection->send("GET /link HTTP/1.1\r\nHost: " + server.host() +
			                     "\r\nOrigin: " + (origin.empty() ? "http://" + server.host() : origin) +
			                     "\r\nUser-Agent: Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X)\r\nUpgrade: "
			                     "websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: "
			                     "dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n",
			                 5s));
		while(!answer.contains("\r\n\r\n") && connection->receive(answer, 5s) == tcp::Received::Data) {
		}
		const auto end = answer.find("\r\n\r\n");
		if(end == std::string::npos) return;
		frames.feed(std::string_view(answer).substr(end + 4));
		answer.resize(end);
	}

	/// Sends a binary message.
	/// @param bytes The message.
	void send(std::string_view bytes) const {
		REQUIRE(connection->send(encodeFrame(Opcode::Binary, bytes, std::array<std::uint8_t, 4>{1, 2, 3, 4}), 5s));
	}
	/// The next frame.
	/// @return It; an Error with code 0 if the connection ended without one.
	FrameEvent next() {
		for(;;) {
			if(auto event = frames.next()) return std::move(*event);
			std::string bytes;
			if(connection->receive(bytes, 5s) != tcp::Received::Data) return {FrameEvent::Kind::Error, {}, 0};
			frames.feed(bytes);
		}
	}

	std::string answer; ///< The head of the server's answer.
};

/// The secret of a code's address.
/// @param url The address.
/// @return It.
Secret secretOf(const std::string& url) {
	const auto secret = Secret::parse(std::string_view(url).substr(url.find('#') + 1));
	REQUIRE(secret);
	return *secret;
}

/// An open link written by hand.
struct RawLink {
	RawDevice device;             ///< The device.
	std::optional<Sealer> sealer; ///< Seals what it sends.
	std::optional<Opener> opener; ///< Opens what it receives.

	/// Runs the opening with a code.
	/// @param server The server.
	explicit RawLink(Server& server) : device(server) {
		DeviceOpening opening(credentialOf(SecretKind::Code, secretOf(server.server->newCode())), Fresh::random());
		device.send(opening.hello());
		LinkKeys keys;
		const auto proof = opening.answer(device.next().data, keys);
		REQUIRE(proof);
		device.send(*proof);
		sealer.emplace(keys.toServer);
		opener.emplace(keys.toDevice);
		REQUIRE(server.executor.runUntil([&] { return !server.seen.empty(); }));
	}
};

/// Both ends' keys after an opening without a network.
/// @param secret The secret.
/// @return The device's keys and the server's.
std::pair<LinkKeys, LinkKeys> openedKeys(const Secret& secret) {
	const Credential credential = credentialOf(SecretKind::Code, secret);
	DeviceOpening device(credential, Fresh::random());
	ServerOpening server(credential, device.hello(), Fresh::random());
	LinkKeys keys;
	const auto proof = device.answer(server.challenge(), keys);
	REQUIRE(proof);
	auto theirs = server.finish(*proof);
	REQUIRE(theirs);
	return {std::move(keys), std::move(*theirs)};
}

} // namespace

/* The protocol, without a network */

TEST_CASE("device link: a secret's text is canonical base64url") {
	const Secret secret = Secret::random();
	const std::string text = secret.text();
	CHECK(text.size() == secretTextLength);
	const auto read = Secret::parse(text);
	REQUIRE(read);
	CHECK(read->same(secret));
	CHECK(Secret{}.text() == std::string(secretTextLength, 'A'));
	CHECK_FALSE(Secret::parse(std::string(secretTextLength - 1, 'A')));
	CHECK_FALSE(Secret::parse(std::string(secretTextLength + 1, 'A')));
	CHECK_FALSE(Secret::parse(std::string(secretTextLength - 1, 'A') + "B")); // bits no secret writes
	CHECK_FALSE(Secret::parse(std::string(secretTextLength - 1, 'A') + "+"));
}

TEST_CASE("device link: both ends derive the same keys, one per direction, new each time") {
	const Secret secret = Secret::random();
	const auto [device, server] = openedKeys(secret);
	CHECK(device.toDevice.same(server.toDevice));
	CHECK(device.toServer.same(server.toServer));
	CHECK_FALSE(device.toDevice.same(device.toServer));
	const auto [again, unused] = openedKeys(secret);
	static_cast<void>(unused);
	CHECK_FALSE(again.toDevice.same(device.toDevice));
}

TEST_CASE("device link: an opening fails if either end has another secret, or a byte changed on the way") {
	const Credential right = credentialOf(SecretKind::Code, Secret::random());
	Credential wrong = credentialOf(SecretKind::Code, Secret::random());
	wrong.id = right.id;
	{
		DeviceOpening device(right, Fresh::random());
		const ServerOpening server(wrong, device.hello(), Fresh::random());
		LinkKeys keys;
		CHECK_FALSE(device.answer(server.challenge(), keys));
	}
	const DeviceOpening first(right, Fresh::random());
	const std::string& hello = first.hello();
	const auto fails = [&](std::size_t at, bool inHello) {
		DeviceOpening device(right, Fresh::random());
		std::string sent = device.hello();
		if(inHello) sent[at] = static_cast<char>(sent[at] ^ 1);
		const ServerOpening server(right, sent, Fresh::random());
		std::string challenge = server.challenge();
		if(!inHello) challenge[at] = static_cast<char>(challenge[at] ^ 1);
		LinkKeys keys;
		return !device.answer(challenge, keys);
	};
	for(std::size_t at = 0; at < hello.size(); ++at) CHECK_MESSAGE(fails(at, true), at);
	for(std::size_t at = 0; at < maxOpeningBytes; ++at) CHECK_MESSAGE(fails(at, false), at);
}

TEST_CASE("device link: a proof is taken once, and only the right one") {
	const Credential credential = credentialOf(SecretKind::Code, Secret::random());
	DeviceOpening device(credential, Fresh::random());
	ServerOpening server(credential, device.hello(), Fresh::random());
	LinkKeys keys;
	const auto proof = device.answer(server.challenge(), keys);
	REQUIRE(proof);
	std::string altered = *proof;
	altered.back() = static_cast<char>(altered.back() ^ 1);
	CHECK_FALSE(server.finish(altered));
	CHECK_FALSE(server.finish(*proof)); // the one try is spent
}

TEST_CASE("device link: a public key that gives a shared secret of zeros is refused") {
	const Credential credential = credentialOf(SecretKind::Code, Secret::random());
	const DeviceOpening device(credential, Fresh::random());
	std::string hello = device.hello();
	std::fill(hello.end() - 32, hello.end(), '\0');
	REQUIRE(parseHello(hello));
	CHECK(ServerOpening(credential, hello, Fresh::random()).challenge().empty());
}

TEST_CASE("device link: a record that was altered, repeated, skipped, cut or from the other direction never opens") {
	const auto [device, server] = openedKeys(Secret::random());
	const auto opens = [&](const std::vector<std::string>& received) {
		Opener opener(server.toServer);
		return std::ranges::all_of(received, [&](const std::string& bytes) { return opener.open(bytes).has_value(); });
	};
	Sealer sealer(device.toServer);
	const std::string first = sealer.seal(RecordKind::Last, "one");
	const std::string second = sealer.seal(RecordKind::Last, "two");
	CHECK(opens({first, second}));
	CHECK_FALSE(opens({first, first}));
	CHECK_FALSE(opens({second}));
	CHECK_FALSE(opens({second, first}));
	CHECK_FALSE(opens({first.substr(0, first.size() - 1)}));
	CHECK_FALSE(opens({""}));
	CHECK_FALSE(opens({Sealer(device.toDevice).seal(RecordKind::Last, "one")}));
	for(std::size_t at = 0; at < first.size(); ++at) {
		std::string altered = first;
		altered[at] = static_cast<char>(altered[at] ^ 0x80);
		CHECK_FALSE(opens({altered}));
	}
	Opener opener(server.toServer);
	CHECK_FALSE(opener.open(second));
	CHECK_FALSE(opener.open(first)); // nothing opens after a failure
}

TEST_CASE("device link: message parts keep to the limit and to UTF-8") {
	MessageParts parts(4);
	CHECK(parts.add({RecordKind::Part, "ab"}) == MessageParts::Added::More);
	CHECK(parts.add({RecordKind::Last, "cd"}) == MessageParts::Added::Whole);
	CHECK(parts.take() == "abcd");
	CHECK(parts.add({RecordKind::Part, "abc"}) == MessageParts::Added::More);
	CHECK(parts.add({RecordKind::Last, "de"}) == MessageParts::Added::Refused);
	MessageParts text(4);
	CHECK(text.add({RecordKind::Last, "\xff"}) == MessageParts::Added::Refused);
}

/* Addresses and names */

TEST_CASE("device link: the address given out is the one a phone reaches") {
	CHECK(servedAddresses({}).empty());
	const std::vector<LocalAddress> addresses{
	    {.interface = "utun4", .address = "10.8.0.2", .virtualInterface = true},
	    {.interface = "docker0", .address = "172.17.0.1"},
	    {.interface = "en7", .address = "169.254.3.4"},
	    {.interface = "en5", .address = "192.168.1.9"},
	    {.interface = "en0", .address = "192.168.1.4"},
	    {.interface = "en9", .address = "93.184.216.34"},
	};
	CHECK(servedAddresses(addresses) == std::vector<std::string>{"192.168.1.4", "192.168.1.9", "169.254.3.4"});
	CHECK(servedAddresses({{.interface = "utun4", .address = "10.8.0.2"}}) == std::vector<std::string>{"10.8.0.2"});
	CHECK(servedAddresses({{.interface = "Ethernet", .address = "10.0.0.2"},
	                       {.interface = "Wi-Fi", .address = "10.0.0.3", .wireless = true}}) ==
	      std::vector<std::string>{"10.0.0.3", "10.0.0.2"});
}

TEST_CASE("device link: only private addresses are local") {
	for(const char* address : {"10.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.0.1", "169.254.1.1"})
		CHECK_MESSAGE(isPrivateAddress(address), address);
	for(const char* address : {"172.15.0.1", "172.32.0.1", "192.169.0.1", "8.8.8.8", "127.0.0.1", "0.0.0.0", "10.0.0",
	                           "10.0.0.256", "10.0.0.01", "10.0.0.1.2", "10.0.0.1 ", "::1", "10..0.1", ""})
		CHECK_FALSE_MESSAGE(isPrivateAddress(address), address);
}

TEST_CASE("device link: an address is counted by its /64") {
	CHECK(countedAddress("192.168.1.4") == "192.168.1.4");
	CHECK(countedAddress("::ffff:192.168.1.4") == "192.168.1.4");
	CHECK(countedAddress("fd00:1:2:3:4:5:6:7") == countedAddress("fd00:1:2:3::9"));
	CHECK(countedAddress("fd00:1:2:3::9") != countedAddress("fd00:1:2:4::9"));
}

TEST_CASE("device link: only a device page's address is opened") {
	const std::string secret = Secret::random().text();
	const auto read = parseDeviceUrl("http://192.168.1.4:49200/device.html#" + secret);
	REQUIRE(read);
	CHECK(read->address == "192.168.1.4");
	CHECK(read->port == 49200);
	REQUIRE(read->secret);
	CHECK(read->secret->text() == secret);
	const auto bare = parseDeviceUrl("http://127.0.0.1:49200/device.html");
	REQUIRE(bare);
	CHECK_FALSE(bare->secret);
	for(const std::string& url :
	    {"https://192.168.1.4:49200/device.html#" + secret, "http://example.com/device.html#" + secret,
	     "http://8.8.8.8/device.html#" + secret, "http://192.168.1.4/other.html#" + secret,
	     "http://192.168.1.4/device.html?x#" + secret, "http://192.168.1.4/device.html#" + secret + "A",
	     std::string("http://192.168.1.4/device.html#short"), std::string("nonsense"), std::string()})
		CHECK_FALSE_MESSAGE(parseDeviceUrl(url), url);
}

TEST_CASE("device link: a link is read as a person pastes it, or refused for a reason") {
	const std::string address = "http://192.168.1.4:49200/device.html#" + Secret::random().text();
	const std::string rest = address.substr(4);
	for(const std::string& text :
	    {address, "  " + address + " \r\n", "affrescoui" + rest, "\taffrescoui" + rest + "\n"}) {
		const DeviceLinkText read = readDeviceLink(text);
		CHECK_MESSAGE(read.problem == LinkProblem::None, text);
		CHECK_MESSAGE(read.url == address, text);
	}
	const auto refused = [](const std::string& text, LinkProblem why) {
		const DeviceLinkText read = readDeviceLink(text);
		CHECK_MESSAGE(read.problem == why, text);
		CHECK_MESSAGE(read.url.empty(), text);
	};
	refused("", LinkProblem::Empty);
	refused(" \n\t ", LinkProblem::Empty);
	refused("http://192.168.1.4:49200/device.html", LinkProblem::NoCode);
	refused(address.substr(0, address.size() - 1), LinkProblem::NoCode);
	refused(address + " and more", LinkProblem::NoCode);
	refused("http://8.8.8.8:49200" + address.substr(address.find("/device")), LinkProblem::NotPrivate);
	for(const std::string& text :
	    {std::string("hello"), "https" + rest, "file" + rest, "javascript" + rest,
	     "http://192.168.1.4:49200/other.html" + address.substr(address.find('#')), std::string(100'000, 'a')})
		refused(text, LinkProblem::NotALink);
}

TEST_CASE("device link: a device's name is one of a few, never its browser's own text") {
	CHECK(deviceName("Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X) Mobile/15E148") == "iPhone");
	CHECK(deviceName("Mozilla/5.0 (iPad; CPU OS 26_0 like Mac OS X)") == "iPad");
	CHECK(deviceName("Mozilla/5.0 (Linux; Android 16; K) Chrome/140 Mobile Safari/537.36") == "Android phone");
	CHECK(deviceName("Mozilla/5.0 (Linux; Android 16; K) Chrome/140 Safari/537.36") == "Android tablet");
	CHECK(deviceName("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)") == "Mac");
	CHECK(deviceName("Mozilla/5.0 (Windows NT 10.0; Win64; x64)") == "Windows computer");
	CHECK(deviceName("Mozilla/5.0 (X11; Linux x86_64) Chrome/140 Safari/537.36") == "Linux computer");
	// What a program of this library says it is (DeviceSocketTcp.cpp)
	CHECK(deviceName("AffrescoUI (Macintosh)") == "Mac");
	CHECK(deviceName("AffrescoUI (Windows)") == "Windows computer");
	CHECK(deviceName("AffrescoUI (Linux)") == "Linux computer");
	CHECK(deviceName("AffrescoUI (iPhone)") == "iPhone");
	CHECK(deviceName("AffrescoUI (iPad)") == "iPad");
	CHECK(deviceName("AffrescoUI (Android; Mobile)") == "Android phone");
	CHECK(deviceName("AffrescoUI (Android)") == "Android tablet");
	CHECK(deviceName("<script>alert(1)</script>") == "Device");
	CHECK(deviceName("") == "Device");
}

/* Codes and tickets */

TEST_CASE("device link: only wrong proofs for the code itself end it") {
	DeviceKeys keys(1min, 4);
	const auto hello = [](SecretKind kind, const Secret& secret) {
		return Hello{.kind = kind, .id = credentialOf(kind, secret).id};
	};
	const Secret old = keys.newCode();
	const Secret code = keys.newCode();
	CHECK_FALSE(keys.find(hello(SecretKind::Code, old)));
	CHECK(keys.wasCode(hello(SecretKind::Code, old)));
	CHECK_FALSE(keys.wasCode(hello(SecretKind::Code, Secret::random())));
	for(int i = 0; i < 20; ++i) keys.failed(hello(SecretKind::Ticket, Secret::random()));
	CHECK(keys.codeLive());
	for(int i = 0; i < 20; ++i) keys.failed(hello(SecretKind::Code, Secret::random()));
	for(int i = 0; i < 20; ++i) keys.failed(hello(SecretKind::Code, old));
	CHECK(keys.codeLive()); // none of them named it
	for(int i = 0; i < 4; ++i) keys.failed(hello(SecretKind::Code, code));
	CHECK(keys.codeLive());
	keys.failed(hello(SecretKind::Code, code));
	CHECK_FALSE(keys.codeLive());
	CHECK(keys.take(hello(SecretKind::Code, code), "Mac").taken == DeviceKeys::Taken::Gone);
}

TEST_CASE("device link: a ticket works until its device has the next one") {
	DeviceKeys keys(1min, 4);
	const auto ticketHello = [](const Secret& ticket) {
		return Hello{.kind = SecretKind::Ticket, .id = credentialOf(SecretKind::Ticket, ticket).id};
	};
	const Secret code = keys.newCode();
	const auto first = keys.take({.kind = SecretKind::Code, .id = credentialOf(SecretKind::Code, code).id}, "Mac");
	REQUIRE(first.taken == DeviceKeys::Taken::Yes);
	CHECK_FALSE(keys.codeLive());
	keys.release(first.device.id);

	const auto lost = keys.take(ticketHello(first.ticket), "Mac"); // the device never gets this one's ticket
	REQUIRE(lost.taken == DeviceKeys::Taken::Yes);
	CHECK(lost.device.id == first.device.id);
	const auto again = keys.take(ticketHello(first.ticket), "Mac");
	REQUIRE(again.taken == DeviceKeys::Taken::Yes);
	CHECK_FALSE(keys.find(ticketHello(lost.ticket))); // replaced, unused
	keys.ticketKept(again.device.id);
	CHECK_FALSE(keys.find(ticketHello(first.ticket)));
	CHECK(keys.find(ticketHello(again.ticket)));

	const auto used = keys.take(ticketHello(again.ticket), "Mac");
	const auto next = keys.take(ticketHello(used.ticket), "Mac"); // using it says the device has it
	REQUIRE(next.taken == DeviceKeys::Taken::Yes);
	CHECK_FALSE(keys.find(ticketHello(again.ticket)));

	keys.forget(first.device.id);
	CHECK_FALSE(keys.find(ticketHello(used.ticket)));
	CHECK_FALSE(keys.find(ticketHello(next.ticket)));
}

/* The whole link */

TEST_CASE("device link: a code connects a device once, and messages go both ways") {
	Server server;
	const std::string url = server.server->newCode();
	CHECK(url.starts_with(server.page() + "#"));
	CHECK(server.server->codeLive());
	Device device(server, url);
	REQUIRE(device.channel);
	device.channel->send(R"({"early": true})"); // before the opening: it waits
	REQUIRE(server.executor.runUntil([&] { return !server.seen.empty() && !server.seen[0]->messages.empty(); }));
	CHECK(server.seen[0]->messages == std::vector<std::string>{R"({"early": true})"});
	CHECK_FALSE(server.seen[0]->device.name.contains("AffrescoUI")); // one of the names given out, not what it said
	CHECK(server.seen[0]->device.name != "Device");             // a program of this library says which computer it is
	CHECK_FALSE(server.server->codeLive());

	server.seen[0]->channel->send(R"({"n": 1})");
	server.seen[0]->channel->send(R"({"n": 2})");
	REQUIRE(server.executor.runUntil([&] { return device.messages.size() == 2; }));
	CHECK(device.messages == std::vector<std::string>{R"({"n": 1})", R"({"n": 2})"});
	REQUIRE(device.tickets.size() == 1);

	Device second(server, url); // the same code again
	REQUIRE(server.executor.runUntil([&] { return second.closed; }));
	CHECK(second.tickets.empty());
	CHECK(server.seen.size() == 1);

	device.channel.reset();
	REQUIRE(server.executor.runUntil([&] { return server.seen[0]->closed; }));
}

TEST_CASE("device link: a home that is away is told from one that answers") {
	Server server;
	const std::string page = server.page();
	const auto ask = [&](const std::string& url) {
		std::optional<bool> reached;
		const auto question = probeDeviceHome(server.executor, url, [&reached](bool there) { reached = there; });
		REQUIRE(server.executor.runUntil([&] { return reached.has_value(); }));
		return *reached;
	};
	const std::string code = server.server->newCode();
	CHECK(ask(page));
	CHECK(ask(code));
	CHECK(server.server->codeLive()); // asking spends no code
	CHECK_FALSE(ask("http://example.com/device.html"));
	CHECK_FALSE(ask("nonsense"));
	bool told = false;
	static_cast<void>(probeDeviceHome(server.executor, page, [&told](bool) { told = true; })); // nobody waits for it
	server.server.reset();
	CHECK_FALSE(ask(page));
	CHECK_FALSE(told);
}

TEST_CASE("device link: messages of many megabytes arrive whole, both ways") {
	Server server;
	Device device(server, server.server->newCode());
	REQUIRE(server.executor.runUntil([&] { return !server.seen.empty(); }));
	const std::string large = "\"" + std::string(std::size_t{20} << 20, 'x') + "\"";
	server.seen[0]->channel->send(large);
	device.channel->send(large);
	REQUIRE(
	    server.executor.runUntil([&] { return !device.messages.empty() && !server.seen[0]->messages.empty(); }, 30s));
	CHECK((device.messages[0] == large)); // not printed when it fails
	CHECK((server.seen[0]->messages[0] == large));
}

TEST_CASE("device link: a message over the limit closes the link") {
	Server server(with(&DeviceServerOptions::maxMessageBytes, 100'000));
	Device device(server, server.server->newCode());
	device.channel->send(std::string(100'001, 'x'));
	REQUIRE(server.executor.runUntil([&] { return device.closed; }));
	CHECK(server.seen[0]->messages.empty());
}

TEST_CASE("device link: a code that ran out, was ended or was replaced connects nothing") {
	Server server(with(&DeviceServerOptions::codeLifetime, 300ms));
	const auto refused = [&](const std::string& url) {
		Device device(server, url);
		REQUIRE(device.channel);
		REQUIRE(server.executor.runUntil([&] { return device.closed; }));
		return server.seen.empty();
	};
	const std::string old = server.server->newCode();
	const std::string ended = server.server->newCode();
	CHECK(refused(old));
	server.server->endCode();
	CHECK_FALSE(server.server->codeLive());
	CHECK(refused(ended));
	const std::string late = server.server->newCode();
	server.executor.runFor(400ms);
	CHECK_FALSE(server.server->codeLive());
	CHECK(refused(late));
	CHECK(refused(server.page() + "#" + Secret::random().text()));
}

TEST_CASE("device link: a ticket connects the same device again, until it is forgotten") {
	Server server;
	std::string ticket;
	{
		Device device(server, server.server->newCode());
		REQUIRE(server.executor.runUntil([&] { return !device.tickets.empty() && !server.seen.empty(); }));
		ticket = device.tickets[0];
	}
	Device again(server, server.page(), ticket);
	REQUIRE(server.executor.runUntil([&] { return !again.tickets.empty() && server.seen.size() == 2; }));
	CHECK(server.seen[1]->device.id == server.seen[0]->device.id);
	CHECK(again.tickets[0] != ticket);

	// While that one is open: a phone that woke up before its old connection was missed
	Device third(server, server.page(), again.tickets[0]);
	REQUIRE(server.executor.runUntil([&] { return server.seen.size() == 3 && !third.tickets.empty(); }));
	CHECK(server.seen[1]->closed);
	CHECK_FALSE(server.seen[2]->closed);
	server.seen[2]->channel->send("{}");
	REQUIRE(server.executor.runUntil([&] { return !third.messages.empty(); }));

	server.server->forget(server.seen[0]->device.id);
	REQUIRE(server.executor.runUntil([&] { return third.closed && server.seen[2]->closed; }));
	Device fourth(server, server.page(), third.tickets[0]);
	REQUIRE(server.executor.runUntil([&] { return fourth.closed; }));
	CHECK(fourth.tickets == std::vector<std::string>{""}); // the page forgets it
	CHECK(server.seen.size() == 3);
}

TEST_CASE("device link: only so many devices are connected at once, and a refused one may come later") {
	Server server(with(&DeviceServerOptions::maxDevices, 1));
	auto first = std::make_unique<Device>(server, server.server->newCode());
	REQUIRE(server.executor.runUntil([&] { return !server.seen.empty(); }));
	const std::string url = server.server->newCode();
	Device second(server, url);
	REQUIRE(server.executor.runUntil([&] { return second.closed; }));
	CHECK(server.seen.size() == 1);
	CHECK(server.server->codeLive()); // it wasn't used up
	first.reset();
	REQUIRE(server.executor.runUntil([&] { return server.seen[0]->closed; }));
	const Device third(server, url);
	CHECK(server.executor.runUntil([&] { return server.seen.size() == 2; }));
}

TEST_CASE("device link: a device that goes silent is closed, one that answers stays") {
	Server server(with(&DeviceServerOptions::heartbeat, 500ms)); // silent after 1.25 s: more than a busy machine stalls
	const RawLink silent(server);
	const Device live(server, server.server->newCode());
	REQUIRE(server.executor.runUntil([&] { return server.seen.size() == 2 && server.seen[0]->closed; }));
	server.executor.runFor(2000ms);
	CHECK_FALSE(server.seen[1]->closed);
	CHECK_FALSE(live.closed);
}

TEST_CASE("device link: an altered or a repeated record ends the link and is never delivered") {
	const auto endsWith = [](const auto& tamper) {
		Server server;
		RawLink link(server);
		link.device.send(link.sealer->seal(RecordKind::Last, "good"));
		tamper(link);
		REQUIRE(server.executor.runUntil([&] { return server.seen[0]->closed; }));
		CHECK(server.seen[0]->messages == std::vector<std::string>{"good"});
	};
	endsWith([](RawLink& link) {
		std::string altered = link.sealer->seal(RecordKind::Last, "bad");
		altered[0] = static_cast<char>(altered[0] ^ 1);
		link.device.send(altered);
	});
	endsWith([](RawLink& link) {
		static_cast<void>(link.sealer->seal(RecordKind::Last, "dropped on the way"));
		link.device.send(link.sealer->seal(RecordKind::Last, "bad"));
	});
	endsWith([](RawLink& link) { link.device.send("not a record at all"); });
	endsWith([](RawLink& link) { link.device.send(link.sealer->seal(RecordKind::Ticket, "bad")); });
	endsWith([](RawLink& link) {
		link.device.send(link.sealer->seal(RecordKind::Part, "cut")); // and the connection goes away
		link.device.connection->close();
	});
}

TEST_CASE("device link: the first record is a ticket, sealed") {
	Server server;
	RawLink link(server);
	const FrameEvent frame = link.device.next();
	REQUIRE(frame.kind == FrameEvent::Kind::Message);
	const auto record = link.opener->open(frame.data);
	REQUIRE(record);
	CHECK(record->kind == RecordKind::Ticket);
	CHECK(Secret::parse(record->data));
	CHECK(server.seen[0]->device.name == "iPhone");
}

TEST_CASE("device link: a wrong proof is refused, and one address can't go on trying") {
	Server server;
	const Secret secret = secretOf(server.server->newCode());
	Credential wrong = credentialOf(SecretKind::Code, Secret::random());
	wrong.id = credentialOf(SecretKind::Code, secret).id; // seen on the network
	const auto attempt = [&](bool withProof) {
		RawDevice device(server);
		const DeviceOpening opening(wrong, Fresh::random());
		device.send(opening.hello());
		if(withProof) {
			CHECK(device.next().data.size() == maxOpeningBytes);
			device.send("\x03" + std::string(32, 'x'));
		}
		const FrameEvent end = device.next();
		CHECK(end.kind == FrameEvent::Kind::Close);
		return end.code;
	};
	for(int i = 0; i < 5; ++i) CHECK(attempt(true) == static_cast<int>(CloseCode::Refused));
	CHECK_FALSE(server.server->codeLive());
	static_cast<void>(server.server->newCode());
	CHECK(attempt(false) == static_cast<int>(CloseCode::Busy));
	CHECK(server.server->codeLive());
	CHECK(server.seen.empty());
}

TEST_CASE("device link: an address that names unknown codes is refused for a while, and the code goes on") {
	Server server;
	static_cast<void>(server.server->newCode());
	const auto attempt = [&] {
		RawDevice device(server);
		device.send(DeviceOpening(credentialOf(SecretKind::Code, Secret::random()), Fresh::random()).hello());
		const FrameEvent end = device.next();
		CHECK(end.kind == FrameEvent::Kind::Close);
		return end.code;
	};
	for(int i = 0; i < 5; ++i) CHECK(attempt() == static_cast<int>(CloseCode::Refused));
	CHECK(attempt() == static_cast<int>(CloseCode::Busy));
	CHECK(server.server->codeLive());
	CHECK(server.seen.empty());
}

TEST_CASE("device link: an opening that says nothing, or something else, is closed in time") {
	Server server(with(&DeviceServerOptions::handshakeTimeout, 300ms));
	RawDevice quiet(server);
	CHECK(quiet.next().code == static_cast<int>(CloseCode::Protocol));
	RawDevice wrong(server);
	wrong.send("hello");
	CHECK(wrong.next().code == static_cast<int>(CloseCode::Protocol));
	RawDevice large(server);
	large.send(std::string(maxOpeningBytes + 1, 'x'));
	CHECK(large.next().code == static_cast<int>(CloseCode::Protocol));
	const std::string slow = exchange(server.server->port(), "GET /device.html HTTP/1.1\r\nHost:");
	CHECK(slow.starts_with("HTTP/1.1 408 "));
}

/* The files */

TEST_CASE("device link: the page's files are given out with their types and its policy") {
	const Server server;
	const std::string page = get(server, "/device.html");
	CHECK(page.starts_with("HTTP/1.1 200 OK\r\n"));
	CHECK(page.ends_with("\r\n\r\n" + std::string(sitePage)));
	CHECK(page.contains("\r\nCache-Control: no-store\r\n")); // it names the others
	CHECK_FALSE(page.contains("ETag"));
	CHECK(get(server, "/view.0123456789ab.js").contains("\r\nCache-Control: private, max-age=31536000, immutable\r\n"));
	for(const char* path : {"/view.js", "/page.css", "/app.wasm"}) // the same name after another build
		CHECK_MESSAGE(get(server, path).contains("\r\nCache-Control: private, no-cache\r\n"), path);
	CHECK(page.contains("\r\nContent-Type: text/html; charset=utf-8\r\n"));
	CHECK(page.contains("\r\nX-Content-Type-Options: nosniff\r\n"));
	CHECK(page.contains("\r\nReferrer-Policy: no-referrer\r\n"));
	CHECK(page.contains("default-src 'none'; script-src 'self' 'wasm-unsafe-eval';"));
	CHECK(page.contains("connect-src 'self' ws://" + server.host() + ";"));
	CHECK_FALSE(page.contains("unsafe-inline"));
	CHECK(get(server, "/app.wasm").contains("\r\nContent-Type: application/wasm\r\n"));
	CHECK(get(server, "/device.html?v=1").starts_with("HTTP/1.1 200 "));
	CHECK(get(server, "/app.data").ends_with("\r\n\r\n" + std::string(300'000, 'd')));
	const std::string head = get(server, "/device.html", {}, "HEAD");
	CHECK(head.contains("\r\nContent-Length: " + std::to_string(sitePage.size()) + "\r\n"));
	CHECK(head.ends_with("\r\n\r\n"));
}

TEST_CASE("device link: a compressed copy goes to a browser that takes it, and a known file isn't sent again") {
	const Server server;
	CHECK(get(server, "/app.js").ends_with("\r\n\r\nscript"));
	const std::string packed = get(server, "/app.js", "Accept-Encoding: br, gzip\r\n");
	CHECK(packed.contains("\r\nContent-Encoding: gzip\r\n"));
	CHECK(packed.contains("\r\nContent-Type: text/javascript; charset=utf-8\r\n"));
	CHECK(packed.ends_with("\r\n\r\npacked"));
	const auto start = packed.find("ETag: ") + 6;
	const std::string tag = packed.substr(start, packed.find("\r\n", start) - start);
	const std::string known = get(server, "/app.js", "Accept-Encoding: gzip\r\nIf-None-Match: " + tag + "\r\n");
	CHECK(known.starts_with("HTTP/1.1 304 "));
	CHECK(known.ends_with("\r\n\r\n"));
}

TEST_CASE("device link: nothing but the page's files is given out") {
	const SiteFolder site;
	std::error_code linked;
	std::filesystem::create_symlink(site.folder.path() / "secret.js", site.root() / "out.js", linked);
	std::error_code within;
	std::filesystem::create_symlink(site.root() / "app.js", site.root() / "in.js", within);
	const DeviceSite files(site.root());
	CHECK(files.has("/device.html"));
	CHECK(files.has("/app.js"));
	if(!within) CHECK(files.has("/in.js"));
	if(!linked) CHECK_FALSE(files.has("/out.js"));

	const Server server;
	for(const char* path : {"/",
	                        "/index.html",
	                        "/other.js",
	                        "/notes.txt",
	                        "/.hidden.js",
	                        "/inner/deep.js",
	                        "/app.js.gz",
	                        "/../secret.js",
	                        "/%2e%2e/secret.js",
	                        "/..%2fsecret.js",
	                        "/%2e%2e%2fsecret.js",
	                        "//app.js",
	                        "/./app.js",
	                        "/app.js/",
	                        "/APP.JS",
	                        "/app%2ejs",
	                        "/inner/../app.js",
	                        "/etc/passwd",
	                        "/C:/secret.js",
	                        "/..\\secret.js"})
		CHECK_MESSAGE(get(server, path).starts_with("HTTP/1.1 404 "), path);
	CHECK(get(server, "http://127.0.0.1/app.js").starts_with("HTTP/1.1 400 "));
	CHECK(get(server, (server.site.root() / "app.js").generic_string().substr(1)).starts_with("HTTP/1.1 400 "));
}

TEST_CASE("device link: a site without its page starts no server") {
	const test::TemporaryFolder folder;
	std::filesystem::create_directories(folder.path());
	test::ThreadExecutor executor;
	DeviceServerOptions options;
	options.site = folder.path();
	options.loopbackOnly = true;
	CHECK_THROWS_AS(DeviceServer(executor, {}, options), std::runtime_error);
}

TEST_CASE("device link: a build whose page names no program, or one that isn't there, starts no server") {
	const SiteFolder site;
	const auto refused = [&](const std::string& page) {
		write(site.root() / "device.html", page);
		CHECK_THROWS_AS(DeviceSite(site.root()), std::runtime_error);
	};
	refused("<!doctype html><script src=\"app.js\"></script>");
	refused("<body data-files=\"@FILES@\">");
	refused("<body data-files=\"{&quot;app.js&quot;:[&quot;app.cafecafecafe.js&quot;,6]}\">");
	refused("<body data-files=\"{&quot;app.js&quot;:[&quot;../secret.js&quot;,6]}\">");
	refused("<body data-files=\"{&quot;app.js&quot;:[&quot;notes.txt&quot;,6]}\">");
	refused(std::string(sitePage) + std::string(std::size_t{300} << 10, ' '));
	std::string many;
	for(int i = 0; i < 100; ++i) many += "<img src=\"" + std::to_string(i) + ".png\">";
	refused(many + std::string(sitePage));
}

TEST_CASE("device link: a request must name this server, and be one") {
	const Server server;
	const auto ask = [&](const std::string& bytes) { return exchange(server.server->port(), bytes).substr(0, 12); };
	const std::string host = "Host: " + server.host() + "\r\n";
	CHECK(ask("GET /device.html HTTP/1.1\r\nHost: evil.example:80\r\n\r\n") == "HTTP/1.1 403");
	CHECK(ask("GET /device.html HTTP/1.1\r\nHost: localhost\r\n\r\n") == "HTTP/1.1 403");
	CHECK(ask("GET /device.html HTTP/1.1\r\n\r\n") == "HTTP/1.1 400");
	const std::string twice = "GET /device.html HTTP/1.1\r\n" + host;
	CHECK(ask(twice + host + "\r\n") == "HTTP/1.1 400");
	CHECK(ask("GET /device.html HTTP/1.0\r\n" + host + "\r\n") == "HTTP/1.1 400");
	CHECK(ask("POST /device.html HTTP/1.1\r\n" + host + "\r\n") == "HTTP/1.1 405");
	CHECK(ask("nonsense\r\n\r\n") == "HTTP/1.1 400");
	CHECK(ask("GET /device\r.html HTTP/1.1\r\n" + host + "\r\n") == "HTTP/1.1 400"); // Found by fuzzing
	CHECK(ask("GET /device.html HTTP/1.1\r\n" + host + "X: " + std::string(maxRequestBytes, 'x')) == "HTTP/1.1 431");
}

TEST_CASE("device link: only the server's own page may open the link") {
	const Server server;
	CHECK(RawDevice(server).answer.starts_with("HTTP/1.1 101 "));
	CHECK(RawDevice(server, "http://evil.example").answer.starts_with("HTTP/1.1 403 "));
	CHECK(RawDevice(server, "null").answer.starts_with("HTTP/1.1 403 "));
	CHECK(RawDevice(server, "https://" + server.host()).answer.starts_with("HTTP/1.1 403 "));
	const std::string upgrade = "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: "
	                            "13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n";
	CHECK(get(server, "/link", upgrade).starts_with("HTTP/1.1 403 ")); // no Origin
	CHECK(get(server, "/link").starts_with("HTTP/1.1 426 "));
}

TEST_CASE("device link: one address can't take every connection") {
	const Server server;
	std::vector<std::unique_ptr<tcp::Connection>> idle;
	for(int i = 0; i < 12; ++i) {
		idle.push_back(tcp::Connection::open("127.0.0.1", server.server->port()));
		REQUIRE(idle.back());
	}
	const auto extra = tcp::Connection::open("127.0.0.1", server.server->port());
	REQUIRE(extra);
	std::string bytes;
	CHECK(extra->receive(bytes, 5s) != tcp::Received::TimedOut); // closed at once
	CHECK(bytes.empty());
}

TEST_CASE("device link: files being sent leave places for links, in all and for one address") {
	OpenConnections connections;
	const auto address = [](int i) { return "192.168.1." + std::to_string(i / 8); };
	for(int i = 0; i < 20; ++i) {
		REQUIRE(connections.enter(address(i)));
		CHECK(connections.enterFile(address(i)));
	}
	REQUIRE(connections.enter("192.168.1.9"));
	CHECK_FALSE(connections.enterFile("192.168.1.9"));
	connections.leaveFile(address(0));
	CHECK(connections.enterFile("192.168.1.9"));
	CHECK_FALSE(connections.enterFile(address(0)));
	for(int i = 0; i < 11; ++i) CHECK(connections.enter("192.168.1.10"));
	CHECK_FALSE(connections.enter("192.168.1.11")); // 32 are open

	OpenConnections one;
	for(int i = 0; i < 8; ++i) REQUIRE((one.enter("192.168.1.4") && one.enterFile("192.168.1.4")));
	REQUIRE(one.enter("192.168.1.4"));
	CHECK_FALSE(one.enterFile("192.168.1.4"));
}

TEST_CASE("device link: a device connects while others keep files waiting") {
	Server server;
	write(server.site.root() / "app.data", std::string(std::size_t{16} << 20, 'd')); // more than the system keeps
	std::vector<std::unique_ptr<tcp::Connection>> waiting;
	for(int i = 0; i < 8; ++i) {
		waiting.push_back(tcp::Connection::open("127.0.0.1", server.server->port()));
		REQUIRE(waiting.back());
		REQUIRE(waiting.back()->send("GET /app.data HTTP/1.1\r\nHost: " + server.host() + "\r\n\r\n", 5s));
		std::string first;
		REQUIRE(waiting.back()->receive(first, 5s) == tcp::Received::Data);
	}
	CHECK(get(server, "/app.js").starts_with("HTTP/1.1 503 "));
	const Device device(server, server.server->newCode());
	CHECK(server.executor.runUntil([&] { return server.seen.size() == 1; }));
	waiting.clear();
	CHECK(server.executor.runUntil([&] { return get(server, "/app.js").starts_with("HTTP/1.1 200 "); }));
}

TEST_CASE("device link: a file must be taken at a slow Wi-Fi's pace at least") {
	const FilePace pace;
	CHECK(pace.allowed(0) == 10s);
	CHECK(pace.allowed(std::uintmax_t{32} << 10) == 11s);
	CHECK(pace.allowed(7'400'000) > 230s);
	CHECK(pace.allowed(7'400'000) < 240s);
	CHECK(pace.allowed(std::uintmax_t{1} << 40) == 5min);
	CHECK(pace.allowed(~std::uintmax_t{0}) == 5min);

	const SiteFolder site;
	constexpr std::size_t size = std::size_t{16} << 20;
	write(site.root() / "app.data", std::string(size, 'd'));
	const DeviceSite files(site.root());
	// How much arrives when so much is taken every 20 ms, of what must be taken at 1 MiB a second
	const auto taken = [&](std::size_t atOnce) {
		std::string error;
		const auto listener = tcp::Listener::open("127.0.0.1", 0, error);
		REQUIRE(listener);
		const auto device = tcp::Connection::open("127.0.0.1", listener->port());
		const auto connection = listener->accept();
		REQUIRE((device && connection));
		std::atomic<bool> over = false;
		std::thread server([&] {
			DeviceRequest request;
			request.path = "/app.data";
			request.method = "GET";
			files.serve(*connection, request, {.bytesPerSecond = std::uintmax_t{1} << 20, .grace = 1s});
			connection->close();
			over = true;
		});
		std::string bytes;
		for(std::size_t due = 0; !over && bytes.size() < size;) {
			due += atOnce;
			while(bytes.size() < due && device->receive(bytes, 20ms) == tcp::Received::Data) {
			}
			std::this_thread::sleep_for(20ms);
		}
		server.join();
		while(device->receive(bytes, 1s) == tcp::Received::Data) {
		}
		return bytes.size();
	};
	CHECK(taken(std::size_t{1} << 20) > size); // with the head
	CHECK(taken(std::size_t{4} << 10) < size);
}

TEST_CASE("device link: an idle server costs no processor time") {
	Server server;
	Device device(server, server.server->newCode());
	REQUIRE(server.executor.runUntil([&] { return !device.tickets.empty() && !server.seen.empty(); }));
	server.executor.runFor(100ms);
	const std::clock_t before = std::clock();
	std::this_thread::sleep_for(1s);
	const double used = static_cast<double>(std::clock() - before) / CLOCKS_PER_SEC;
#ifndef _WIN32 // where clock() is the time of day
	CHECK(used < 0.05);
#else
	static_cast<void>(used);
#endif
}

// NOLINTEND(bugprone-unchecked-optional-access)
