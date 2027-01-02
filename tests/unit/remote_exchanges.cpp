/// @file
/// A client's live connection against the recorded exchanges of the standard (tests/exchanges/live): it says what a
/// client says there, and takes what the server answers. A new client in any language is held to the same files.

#include "RemoteWire.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace affresco;
using remote::Outcome;
using testing::Hours;
using testing::Wire;
using testing::WireNetwork;

namespace {

/// What a file's `<name>` stands for when this test plays the server.
/// @param name It, with its brackets.
/// @return A value that fits where the files write it.
json standIn(const std::string& name) {
	if(name.starts_with("<the version")) return name == "<the version>" ? 2 : name == "<the version after>" ? 3 : 1;
	if(name == "<the patch>" || name == "<the patch back>")
		return json::array({{{"op", "replace"}, {"path", ""}, {"value", {{"is", name}}}}});
	if(name == "<the board before>") return json::array();
	if(name == "<the order before>") return nullptr;
	if(name == "<where it goes>") return "/0";
	if(name == "<where its state is>") return "/0/state";
	return name.substr(1, name.size() - 2);
}

/// Puts what they stand for in place of a line's names. @param value The line, or a part of it; changed.
void fill(json& value) {
	if(value.is_string() && value.get_ref<const std::string&>().starts_with('<'))
		value = standIn(value.get<std::string>());
	else if(value.is_structured())
		for(json& part : value) fill(part);
}

/// One role's client, and what it was told.
struct Person {
	WireNetwork network;                            ///< Its network.
	Hours hours;                                    ///< Its time.
	int keys = 0;                                   ///< Keys given.
	std::unique_ptr<remote::Connection> connection; ///< Its connection.
	std::map<int, std::uint64_t> watches;           ///< The connection's number of each watch of the file.
	std::map<int, std::uint64_t> calls;             ///< And of each command.
	std::map<int, Outcome> outcomes;                ///< What each command of the file was answered.
	std::vector<json> events;                       ///< What it heard on topics.
	std::set<int> passed;                           ///< Calls of the file this client never makes.

	/// A client, not connected yet. @param client Its name.
	explicit Person(const std::string& client) {
		remote::Options options;
		options.address = remote::liveAddress("https://osteria.example/");
		options.client = client;
		options.later = [this](int wait, std::function<void()> task) { hours.later(wait, std::move(task)); };
		options.chance = [] { return 1.0; };
		options.key = [this] { return "key-" + std::to_string(++keys); };
		connection = std::make_unique<remote::Connection>(network, options, remote::Told{});
	}

	/// The newest wire. @return It.
	Wire& wire() { return *network.wires.back(); }

	/// Does what a line of the file says a client does. @param line It.
	void act(const json& line) {
		const std::string type = line.at("type").get<std::string>();
		const int id = line.value("id", 0);
		if(type == "hello") hello(line);
		else if(type == "unwatch") connection->stop(watches.at(id));
		else if(type == "watch" && !watches.contains(id)) watch(id, line);
		else if(type == "run" || type == "undo") run(id, line);
		else if(type != "watch") passed.insert(id); // one read of a query is a server's business; a client here watches
		if(!passed.contains(id)) said(type, line);
	}

	/// Opens the connection, or loses the wire and comes back. @param line The file's hello.
	void hello(const json& line) {
		if(line.contains("code")) connection->signIn("code", line["code"].get<std::string>());
		if(network.wires.empty()) connection->open();
		else {
			wire().cut();
			hours.pass(500);
		}
		wire().handlers.opened();
	}
	/// Watches a query, or hears a topic. @param id The file's number. @param line What is watched.
	void watch(int id, const json& line) {
		if(line.contains("topic"))
			watches[id] = connection->hear(line["topic"].get<std::string>(),
			                               [this](const json& event) { events.push_back(event); });
		else
			watches[id] = connection->watch(
			    {line["query"].get<std::string>(), line.value("with", json()), line.value("pull", json())}, {});
	}
	/// Runs a command, or takes one back. @param id The file's number. @param line It.
	void run(int id, const json& line) {
		const auto told = [this, id](const Outcome& outcome) { outcomes.insert_or_assign(id, outcome); };
		calls[id] = line["type"] == "undo"
		                ? connection->undo(line["undo"].get<std::string>(), told)
		                : connection->run(line["command"].get<std::string>(), line.value("with", json()), told);
	}
	/// Checks that the client said what the file says it does, but for the numbers and keys it chooses itself.
	/// @param type The message's type. @param line The file's.
	void said(const std::string& type, const json& line) {
		REQUIRE(!wire().said.empty());
		const json& last = wire().said.back();
		CHECK(last["type"] == type);
		if(type == "run" || type == "undo") CHECK(!last.value("key", "").empty());
		for(const auto& [key, value] : line.items()) {
			if(key == "from" || key == "id" || key == "key") continue;
			CAPTURE(key);
			CHECK(last.value(key, json()) == value);
		}
	}

	/// The server says a line of the file, about what the client asked. @param line It.
	void hear(json line) {
		line.erase("from");
		line.erase("to");
		const int id = line.value("id", 0);
		if(passed.contains(id)) return;
		if(const auto watched = watches.find(id); watched != watches.end()) line["id"] = watched->second;
		else if(const auto called = calls.find(id); called != calls.end()) line["id"] = called->second;
		if(line["type"] == "welcome" && !line.contains("viewer")) line["viewer"] = {{"id", "someone"}};
		wire().say(line);
		check(id, line);
	}
	/// Checks that what a line says arrived. @param id The file's number. @param line It.
	void check(int id, const json& line) {
		const std::string type = line["type"].get<std::string>();
		if(type == "welcome") CHECK(connection->viewer() == line["viewer"]);
		else if(type == "result") CHECK(*connection->answer(watches.at(id)) == line["value"]);
		else if(type == "event") CHECK(events.back() == line["value"]);
		else if(type == "done") {
			const auto& result = std::get<remote::Result>(outcomes.at(id));
			if(line.contains("value")) CHECK(result.value == line["value"]);
			CHECK(result.undo == line.value("undo", ""));
		} else if(type == "refused" && id == 0)
			CHECK(line["kind"] == connection->refused().value_or(remote::Refusal{}).kind);
		else if(type == "refused") CHECK(line["kind"] == std::get<remote::Refusal>(outcomes.at(id)).kind);
	}
};

/// Plays a file, with this test for its server.
/// @param name Its name.
/// @return The clients in it, by role.
std::map<std::string, std::unique_ptr<Person>> play(const std::string& name) {
	std::ifstream file(std::filesystem::path(AFFRESCOUI_EXCHANGES) / "live" / name);
	REQUIRE(file.is_open());
	std::map<std::string, std::unique_ptr<Person>> people;
	std::string speaker;
	std::string text;
	while(std::getline(file, text)) {
		CAPTURE(text);
		json line = json::parse(text);
		if(!line.contains("from")) continue;
		fill(line);
		const std::string from = line["from"].get<std::string>();
		if(from != "server") speaker = from;
		const std::string who = line.value("to", speaker);
		if(!people.contains(who)) people[who] = std::make_unique<Person>(line.value("client", ""));
		if(from == "server") people[who]->hear(std::move(line));
		else people[who]->act(line);
	}
	return people;
}

} // namespace

TEST_CASE("remote exchanges: an order placed, followed and taken back") {
	const auto people = play("order.jsonl");
	CHECK(people.at("guest")->outcomes.size() == 3);
	CHECK(people.at("guest")->wire().count("unwatch") == 1);
}

TEST_CASE("remote exchanges: a watch comes back with the version it saw") {
	const auto people = play("back.jsonl");
	const Person& guest = *people.at("guest");
	CHECK(guest.network.wires.size() == 2);
	CHECK((*guest.connection->answer(guest.watches.at(1)))[0]["id"] == "dish_carbonara");
	CHECK(guest.connection->state() == remote::State::Live);
}

TEST_CASE("remote exchanges: each refusal reaches whoever asked, and the connection goes on") {
	const auto people = play("refused.jsonl");
	CHECK(people.at("nobody")->connection->signedOut());
	CHECK(people.at("guest")->outcomes.size() == 3);
	CHECK(people.at("guest")->connection->state() == remote::State::Live);
}

TEST_CASE("remote exchanges: the kitchen follows a line, and its table is called") {
	const auto people = play("topic.jsonl");
	const Person& kitchen = *people.at("kitchen");
	CHECK((*kitchen.connection->answer(kitchen.watches.at(1)))[0]["state"] == "cooking");
	REQUIRE(people.at("guest")->events.size() == 1);
	CHECK(people.at("guest")->events.front()["dish"] == "Carbonara");
}
