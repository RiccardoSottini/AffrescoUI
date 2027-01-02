#pragma once

/// @file
/// Osteria served whole, on a free loopback port, with the kitchen open; and someone connected to it.

#include "Osteria.hpp"
#include "Serving.hpp"
#include "http_client.hpp"

#include <affresco/ask/Model.hpp>
#include <affresco/server/Exchanges.hpp>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace affresco::serving::test {

using affresco::test::HttpClient;

/// A folder that is gone with it.
struct Folder {
	Folder()
	    : path(std::filesystem::temp_directory_path() / ("affresco-live-" + std::to_string(std::random_device()()))) {
		std::filesystem::create_directories(path);
	}
	~Folder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	Folder(const Folder&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(Folder&&) = delete;
	std::filesystem::path path; ///< It.
};

/// Someone connected.
class Someone {
public:
	/// Connects and says hello. @param port The server's. @param hello What to add to the hello.
	Someone(std::uint16_t port, const json& hello) : client_(port) {
		REQUIRE(client_.upgrade("/live").contains(" 101 "));
		json said = {{"type", "hello"}, {"protocol", 1}, {"client", "guest"}};
		said.update(hello);
		say(said);
	}
	/// Sends a message. @param message It.
	void say(const json& message) { REQUIRE(client_.frame(net::Opcode::Text, message.dump())); }
	/// The next message. @return It, or null once the connection has ended.
	json hear() {
		while(const auto event = client_.next()) {
			if(event->kind == net::FrameEvent::Kind::Message) return json::parse(event->data);
			if(event->kind == net::FrameEvent::Kind::Close || event->kind == net::FrameEvent::Kind::Error)
				return nullptr;
		}
		return nullptr;
	}
	/// The next message, which must be of a type. @param type It. @return The message.
	json hear(const std::string& type) {
		json message = hear();
		REQUIRE_MESSAGE((message.is_object() && message["type"] == type), message.dump());
		return message;
	}
	/// Its socket.
	/// @return It.
	HttpClient& client() { return client_; }

private:
	HttpClient client_; ///< Its socket.
};

/// What stands in for the payment provider and the printer: it answers here, and keeps what it was asked.
class Elsewhere {
public:
	/// Answers a call. @param call It. @return The answer.
	server::Reply answer(const server::OutgoingCall& call) {
		const std::scoped_lock lock(mutex_);
		calls_.push_back(call);
		if(call.connection == "printer") return {.status = 204};
		return {.status = 200, .body = R"({"id":"charge_1","state":"paid"})"};
	}
	/// The calls of an operation so far. @param operation `charge`. @return They.
	std::vector<server::OutgoingCall> calls(const std::string& operation) const {
		const std::scoped_lock lock(mutex_);
		std::vector<server::OutgoingCall> found;
		for(const server::OutgoingCall& call : calls_)
			if(call.operation == operation) found.push_back(call);
		return found;
	}

private:
	mutable std::mutex mutex_;                ///< Guards calls_: the work's thread adds to them.
	std::vector<server::OutgoingCall> calls_; ///< In order.
};

/// What is on the menu, unless a test says otherwise. @return The dishes: the tiramisu is sold out.
inline json usualDishes() {
	return json::array(
	    {{{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"course", "main"}, {"price", 1400}},
		 {{"id", "dish_ossobuco"}, {"name", "Ossobuco"}, {"course", "main"}, {"price", 2200}},
		 {{"id", "dish_tiramisu"}, {"name", "Tiramisu"}, {"course", "dessert"}, {"price", 700}, {"left", 0}}});
}

/// Osteria, open for the evening on a free port.
struct Evening {
	/// Opens. @param limits What its listener takes. @param dishes What is on the menu. @param process What it runs, by
	/// its name, or nullptr for everything. @param beside Another, whose records it shares, or nullptr for its own.
	/// @param changed Changes the program and the options before it opens, or empty.
	explicit Evening(http::Limits limits = {}, json dishes = usualDishes(),
	                 const infrastructure::Process* process = nullptr, const Evening* beside = nullptr,
	                 const std::function<void(ServerApp&, Options&)>& changed = {})
	    : place(beside ? beside->place : std::make_shared<affresco::places::Place>()) {
		open(limits, std::move(dishes), process, changed);
		giveAll();
	}
	/// Opens. @param limits What its listener takes. @param dishes What is on the menu. @param changed Whether it is
	/// changed while it runs: its records are in a file then, whatever the tests' store is.
	/// @param answers Who answers what people ask in words, or nobody.
	Evening(http::Limits limits, json dishes, bool changed, std::shared_ptr<ask::Model> answers = nullptr)
	    : place(std::make_shared<affresco::places::Place>()), changes(changed), model(std::move(answers)) {
		open(limits, std::move(dishes));
		giveAll();
	}
	/// Gives the three their secrets.
	void giveAll() {
		code = serving->signIn().give({.way = "code", .id = "table-7", .roles = {"guest"}, .names = {{"table", 7}}});
		token = serving->signIn().give({.way = "token", .id = "ada"});
		owner = serving->signIn().give({.way = "token", .id = "leo"});
	}
	/// Starts it, or starts it again on what it kept. @param limits What its listener takes.
	/// @param dishes What is on the menu, the first time. @param process See the constructor.
	/// @param changed See the constructor.
	void open(http::Limits limits = {}, json dishes = usualDishes(), const infrastructure::Process* process = nullptr,
	          const std::function<void(ServerApp&, Options&)>& changed = {}) {
		serving.reset();
		ServerApp app = readApp(std::string(AFFRESCOUI_EXAMPLES) + "/osteria");
		Options options;
		options.infrastructure = laptop(folder.path, *app.program);
		options.infrastructure.listen = "127.0.0.1:0";
		if(isShared()) {
			options.infrastructure.store = place->where();
			options.infrastructure.signing = "the key every process of an evening signs with";
		}
		if(process) {
			auto provided = *options.infrastructure.provided;
			provided.process = *process;
			options.infrastructure.provided = std::make_shared<const infrastructure::Provided>(std::move(provided));
		}
		options.staying.lease = std::chrono::seconds(3);
		options.infrastructure.secret = [](const std::string&) { return std::optional<std::string>("a key"); };
		options.infrastructure.exchange = [this](const server::OutgoingCall& call) { return elsewhere.answer(call); };
		options.infrastructure.model = model;
		options.lines = false;
		options.limits = limits;
		options.clock = [this] { return clock.load(); };
		options.given = {
		    {"dishes", std::move(dishes)},
		    {"staff", json::array({{{"id", "staff_ada"}, {"person", "ada"}, {"name", "Ada"}, {"role", "kitchen"}},
			                       {{"id", "staff_leo"}, {"person", "leo"}, {"name", "Leo"}, {"role", "owner"}}})}};
		if(changed) changed(app, options);
		infrastructure = options.infrastructure;
		std::vector<std::unique_ptr<Part>> parts = usualParts();
		if(changes) parts.insert(parts.begin(), changing(app, options.infrastructure));
		serving = std::make_unique<Serving>(app, std::move(options), std::move(parts));
	}
	/// Whether its records are where other processes may keep theirs. @return true if so.
	bool isShared() const { return !changes && !affresco::places::postgresAddress().empty(); }
	/// Its records, as another process sees them. @return The store.
	data::Store records() const {
		if(isShared()) return place->open();
		return data::Store(folder.path / "osteria.sqlite");
	}
	/// Someone at table 7. @return Them, welcomed.
	std::unique_ptr<Someone> guest() const { return welcomed({{"code", code}}); }
	/// The kitchen. @return It, welcomed.
	std::unique_ptr<Someone> kitchen() const { return welcomed({{"token", token}, {"client", "kitchen"}}); }
	/// Signs table 7 in as a device that isn't a page. @return Its session.
	std::string device() const {
		HttpClient client(serving->port());
		const std::string answer = client.ask("POST", "/sign-in", "Content-Type: application/json\r\n",
		                                      json{{"code", code}, {"device", true}}.dump());
		return json::parse(answer.substr(answer.find("\r\n\r\n")))["session"];
	}
	/// Someone, welcomed. @param hello What to add to the hello. @return Them.
	std::unique_ptr<Someone> welcomed(const json& hello) const {
		auto made = std::make_unique<Someone>(serving->port(), hello);
		(void)made->hear("welcome");
		return made;
	}

	std::shared_ptr<affresco::places::Place> place;         ///< Its records, where they are in a PostgreSQL.
	bool changes = false;                                   ///< Whether it is changed while it runs.
	std::shared_ptr<ask::Model> model;                      ///< Who answers what people ask in words, or null.
	Folder folder;                                          ///< Where its file is.
	std::atomic<std::int64_t> clock{server::test::evening}; ///< The time.
	Elsewhere elsewhere;                                    ///< The other systems.
	Infrastructure infrastructure;                          ///< Where it runs.
	std::unique_ptr<Serving> serving;                       ///< The server.
	std::string code;                                       ///< Table 7's.
	std::string token;                                      ///< Ada's, in the kitchen.
	std::string owner;                                      ///< Leo's, whose restaurant it is.
};

/// A call. @param type Its verb. @param id Its number. @param more What else it says. @return It.
inline json call(const std::string& type, int id, const json& more) {
	json made = {{"type", type}, {"id", id}};
	made.update(more);
	return made;
}

} // namespace affresco::serving::test
