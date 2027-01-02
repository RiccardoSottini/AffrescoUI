#pragma once

/// @file
/// Somebody's agent, connected to a served app by the Model Context Protocol.

#include "Served.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace affresco::serving::test {

/// Somebody's agent, connected.
class Agent {
public:
	/// Connects and begins. @param evening The restaurant. @param token What signs it in.
	Agent(const Evening& evening, const std::string& token) : Agent(evening.serving->port(), token) {}
	/// Connects and begins. @param port The server's. @param token What signs it in.
	Agent(std::uint16_t port, const std::string& token)
	    : port_(port), client_(std::make_unique<HttpClient>(port_)),
	      lines_("Content-Type: application/json\r\nAccept: application/json, "
		         "text/event-stream\r\nAuthorization: Bearer " +
		         token + "\r\n") {
		const std::string answer =
		    client_->ask("POST", "/mcp", lines_,
			             message("initialize", {{"protocolVersion", "2025-11-25"},
			                                    {"capabilities", json::object()},
			                                    {"clientInfo", {{"name", "test"}, {"version", "1"}}}}));
		REQUIRE_MESSAGE(answer.contains(" 200 "), answer);
		const std::string name = "Mcp-Session-Id: ";
		const std::size_t at = answer.find(name);
		REQUIRE(at != std::string::npos);
		lines_ += answer.substr(at, answer.find("\r\n", at) + 2 - at);
	}
	/// Calls a tool. @param name Its name. @param with Its arguments. @return Its result, or null for an error.
	json tool(const std::string& name, const json& with = json::object()) {
		const json params = {{"name", name}, {"arguments", with}};
		REQUIRE(client_->send(client_->request("POST", "/mcp", lines_, message("tools/call", params))));
		const std::string head = client_->readTo("\r\n\r\n");
		std::string body;
		if(head.contains("text/event-stream")) {
			body = client_->readTo("\n\n");
			while(!body.contains("data: ")) body = client_->readTo("\n\n"); // a heartbeat
			body = body.substr(body.find("data: ") + 6);
			body = body.substr(0, body.find('\n'));
			client_ = std::make_unique<HttpClient>(port_); // a stream ends with its connection
		} else {
			const std::string length = "Content-Length: ";
			const std::size_t at = head.find(length);
			REQUIRE_MESSAGE(at != std::string::npos, head);
			body = client_->bytes(std::stoul(head.substr(at + length.size())));
		}
		return json::parse(body).value("result", json());
	}
	/// Asks for the end of it. @return The answer.
	std::string leave() { return client_->ask("DELETE", "/mcp", lines_); }

private:
	/// A message. @param method Its method. @param params Its parameters. @return Its text.
	std::string message(const std::string& method, const json& params) {
		return json{{"jsonrpc", "2.0"}, {"id", ++id_}, {"method", method}, {"params", params}}.dump();
	}

	std::uint16_t port_;                 ///< The server's.
	std::unique_ptr<HttpClient> client_; ///< Its connection.
	std::string lines_;                  ///< The headers of its messages.
	int id_ = 0;                         ///< The last message's.
};

} // namespace affresco::serving::test
