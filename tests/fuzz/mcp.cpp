/// @file
/// Fuzzes a Model Context Protocol session (modules/shared/mcp) with raw lines from a client.
///
/// The input is lines, each one message. A session must take any line and go on; everything it sends must be one
/// JSON-RPC object that is an answer (with its id, and a result or an error) or a notification; and a line it says it
/// answers gets exactly one answer, as every handler here answers at once.

#include "Fuzz.hpp"

#include <affresco/mcp/Server.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

using affresco::json;

namespace {

/// The most lines read of one input.
constexpr int maxLines = 32;

/// Makes a server with one of everything a client can name, and small limits so inputs reach them.
/// @return The server.
const affresco::mcp::Server& server() {
	static affresco::mcp::Server offered(
	    {.name = "fuzz", .version = "1", .listsChange = true, .maxMessageBytes = 4096, .maxCalls = 4});
	static const bool filled = [] {
		const auto give = [](affresco::mcp::Request& request) { return affresco::mcp::toolValue(request.arguments()); };
		offered.add(affresco::mcp::Tool{.name = "t", .description = "", .run = affresco::mcp::immediately(give)});
		offered.add(affresco::mcp::Resource{.uri = "a://r", .name = "r", .read = affresco::mcp::immediately(give)});
		offered.add(affresco::mcp::ResourceTemplate{
		    .uriTemplate = "a://{x}/{y}.z", .name = "f", .read = affresco::mcp::immediately(give)});
		offered.add(affresco::mcp::Prompt{.name = "p", .description = "", .get = affresco::mcp::immediately(give)});
		return true;
	}();
	static_cast<void>(filled);
	return offered;
}

} // namespace

/// libFuzzer's entry point: feeds the input to a new session, one line at a time.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	int answers = 0;
	affresco::mcp::Session session(server(), [&answers](std::string_view message, const json&) {
		json sent;
		try {
			sent = json::parse(message);
		} catch(const json::exception&) {
			affresco::fuzz::broken("a session sends JSON");
		}
		if(sent.value("jsonrpc", "") != "2.0") affresco::fuzz::broken("a session sends JSON-RPC");
		const bool answer = sent.contains("id") && sent.contains("result") != sent.contains("error");
		if(!answer && !sent.contains("method")) affresco::fuzz::broken("a session sends answers and notifications");
		answers += answer ? 1 : 0;
	});
	std::string_view rest = affresco::fuzz::text(data, size);
	for(int lines = 0; !rest.empty() && lines < maxLines; ++lines) {
		const std::size_t end = rest.find('\n');
		const int before = answers;
		const bool answered = session.receive(rest.substr(0, end));
		if(answers - before != (answered ? 1 : 0)) affresco::fuzz::broken("a request gets one answer");
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
	}
	return 0;
}
