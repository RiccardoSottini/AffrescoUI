#pragma once

/// @file
/// A Model Context Protocol server, apart from any transport: what it offers (tools, resources, resource templates,
/// prompts) and the sessions that speak it, JSON-RPC in and JSON-RPC out. A transport hands each message it reads to a
/// Session and writes each message the session gives it; nothing here opens a file or a socket.

#include <affresco/core/Json.hpp>

#include <any>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::mcp {

/// The JSON-RPC error codes a session answers with.
enum class ErrorCode : int {
	ParseError = -32700,      ///< The message isn't JSON.
	InvalidRequest = -32600,  ///< It isn't one JSON-RPC object.
	MethodNotFound = -32601,  ///< The server has no such method.
	InvalidParams = -32602,   ///< No such tool or prompt, or arguments that can't be used.
	Internal = -32603,        ///< A handler failed.
	ResourceNotFound = -32002 ///< No resource has that address.
};

/// Thrown by a handler to answer with a JSON-RPC error instead of a result.
class ProtocolError : public std::runtime_error {
public:
	/// Makes the error.
	/// @param code Its JSON-RPC code.
	/// @param message What the client is told.
	ProtocolError(ErrorCode code, const std::string& message) : std::runtime_error(message), code_(code) {}

	/// Gives the error's code.
	/// @return It.
	[[nodiscard]] ErrorCode code() const noexcept { return code_; }

private:
	ErrorCode code_; ///< Its JSON-RPC code.
};

/// One call a client waits on: a tool's, a resource's reading or a prompt's. The handler answers it once, from any
/// thread, at once or later; one dropped without an answer is answered with an error. Safe to use after the session
/// closed or the client cancelled the call: what it says then goes nowhere.
class Request {
public:
	/// What a request answers through (kept by the session).
	struct Impl;

	/// Wraps a request a session received.
	/// @param impl What it answers through.
	explicit Request(std::shared_ptr<Impl> impl);
	~Request();
	Request(const Request&) = delete;
	Request& operator=(const Request&) = delete;

	/// Gives the name of what is asked for: the tool's, the prompt's, or the resource's address.
	/// @return It.
	[[nodiscard]] const std::string& name() const noexcept;
	/// Gives the call's arguments.
	/// @return An object, empty if the client gave none.
	[[nodiscard]] const json& arguments() const noexcept;
	/// Gives what the transport opened the session with: who is signed in, for example.
	/// @return It; empty if nothing.
	[[nodiscard]] const std::any& context() const noexcept;

	/// Tells whether the client cancelled the call, or its session closed.
	/// @return Whether nobody waits for the answer any more.
	[[nodiscard]] bool cancelled() const noexcept;
	/// Calls back when the call is cancelled or its session closes: at once if it already did, else on the thread that
	/// says so. Replaces the one given before.
	/// @param callback What to do; it must not throw.
	void onCancel(std::function<void()> callback) const;

	/// Says how far the call got, if the client asked to be told (it sent a progress token); else does nothing.
	/// @param done How much is done: it must grow from one call to the next.
	/// @param total How much there is, if known.
	/// @param message What is being done, if worth saying.
	void progress(double done, std::optional<double> total = {}, std::string_view message = {});

	/// Answers the call. Only the first answer counts.
	/// @param result The method's result object (toolText(), resourceText(), promptText() make the common ones).
	void answer(json result);
	/// Answers the call with a JSON-RPC error.
	/// @param code The error's code.
	/// @param message What the client is told.
	void fail(ErrorCode code, std::string_view message);

private:
	std::shared_ptr<Impl> impl_; ///< What it answers through.
};

/// Answers a request, at once or later.
using Handler = std::function<void(std::shared_ptr<Request>)>;

/// Makes a handler of a function that returns the result.
/// @param function Gives the result object, or throws: ProtocolError for a JSON-RPC error, anything else for a failure.
/// @return The handler.
[[nodiscard]] Handler immediately(std::function<json(Request&)> function);

/// Makes a tool's result of one text.
/// @param text The text.
/// @param failed Whether it says why the tool failed.
/// @return The result.
[[nodiscard]] json toolText(std::string_view text, bool failed = false);
/// Makes a tool's result of content blocks.
/// @param content The blocks, a list.
/// @param failed Whether they say why the tool failed.
/// @return The result.
[[nodiscard]] json toolBlocks(json content, bool failed = false);
/// Makes a tool's result of a value: as structured content, and as compact JSON text for a client that reads only text.
/// @param value The value, an object.
/// @return The result.
[[nodiscard]] json toolValue(const json& value);
/// Makes a resource's result of one text.
/// @param uri The resource's address.
/// @param mimeType The text's type, e.g. "application/json".
/// @param text The text.
/// @return The result.
[[nodiscard]] json resourceText(std::string_view uri, std::string_view mimeType, std::string_view text);
/// Makes a prompt's result of one message from the user.
/// @param description What the prompt is for.
/// @param text The message.
/// @return The result.
[[nodiscard]] json promptText(std::string_view description, std::string_view text);

/// Something a client can call.
struct Tool {
	std::string name;                        ///< Its name, unique in the server.
	std::string description;                 ///< What it does and when to use it, for a model.
	json inputSchema = {{"type", "object"}}; ///< The JSON Schema of its arguments, an object's.
	json annotations = {};                   ///< Hints, e.g. `{"readOnlyHint": true}`; null for none.
	json outputSchema = {};                  ///< The JSON Schema of its structured content; null for none.
	Handler run = {};                        ///< Answers a call.
};

/// Something a client can read, and follow when it changes.
struct Resource {
	std::string uri;              ///< Its address, unique in the server.
	std::string name;             ///< Its name.
	std::string description = {}; ///< What it holds.
	std::string mimeType = {};    ///< Its type, e.g. "application/json"; empty for unsaid.
	Handler read = {};            ///< Answers a reading.
};

/// A family of resources whose addresses have variables, e.g. `app://orders/{id}`.
struct ResourceTemplate {
	std::string uriTemplate;      ///< The addresses: each `{name}` stands for one path segment.
	std::string name;             ///< Its name.
	std::string description = {}; ///< What such a resource holds.
	std::string mimeType = {};    ///< Their type; empty for unsaid.
	Handler read = {};            ///< Answers a reading: the variables are the request's arguments().
};

/// A text a person can start a client with.
struct Prompt {
	std::string name;        ///< Its name, unique in the server.
	std::string description; ///< What it is for.
	json arguments = {};     ///< Its arguments as the protocol lists them; null for none.
	Handler get = {};        ///< Answers with its messages (promptText()).
};

/// Reads the variables of an address made from a template.
/// @param uriTemplate The template: each `{name}` stands for one non-empty path segment, or a part of one.
/// @param uri The address.
/// @return The variables, percent-decoded, or nothing if the address isn't one of the template's.
[[nodiscard]] std::optional<json> matchTemplate(std::string_view uriTemplate, std::string_view uri);

/// What a server says of itself, and its limits.
struct ServerOptions {
	std::string name;              ///< Its name, for the client.
	std::string version;           ///< Its version.
	std::string instructions = {}; ///< How to use it, for the client's model; empty for none.
	json experimental = {};        ///< Experimental capabilities, by name; null for none.
	bool listsChange = false;      ///< Whether tools, resources or prompts change while it runs (it then says so).
	std::size_t maxMessageBytes = std::size_t{96} << 20U; ///< The longest message read.
	std::size_t maxCalls = 64; ///< The most calls of one session answered at once; one more is refused.
	/// Runs a handler: at once if empty. One that uses a thread keeps a call that waits from holding up the next
	/// message. The order of answers is then the order they come in.
	std::function<void(std::function<void()>)> runner = {};
};

/// Tells whether a version of the protocol is spoken here: a client over HTTP names the one it settled on.
/// @param version The version, e.g. "2025-11-25".
/// @return Whether it is.
[[nodiscard]] bool speaks(std::string_view version) noexcept;

class Session;

/// What a server offers, shared by its sessions. Everything may be called from any thread.
class Server {
public:
	/// Makes a server that offers nothing yet.
	/// @param options What it says of itself, and its limits.
	explicit Server(ServerOptions options);
	~Server();
	Server(const Server&) = delete;
	Server& operator=(const Server&) = delete;

	/// Offers a tool, in place of the one with its name if there is one.
	/// @param tool The tool.
	void add(Tool tool);
	/// Offers a resource, in place of the one with its address if there is one.
	/// @param resource The resource.
	void add(Resource resource);
	/// Offers a family of resources, in place of the one with its template if there is one.
	/// @param resources The family.
	void add(ResourceTemplate resources);
	/// Offers a prompt, in place of the one with its name if there is one.
	/// @param prompt The prompt.
	void add(Prompt prompt);
	/// Takes back a tool.
	/// @param name Its name; nothing happens if there is none.
	void removeTool(std::string_view name);
	/// Takes back a resource or a family of them.
	/// @param address Its address or template; nothing happens if there is none.
	void removeResource(std::string_view address);

	/// Tells the sessions that follow a resource that it changed.
	/// @param uri Its address.
	void resourceUpdated(const std::string& uri);

	/// What the sessions share with the server.
	struct Impl;

private:
	friend class Session;
	std::shared_ptr<Impl> impl_; ///< What is offered, and the open sessions.
};

/// One client's conversation with a server. A transport opens one per connection (stdio), or per `Mcp-Session-Id`
/// (streamable HTTP).
class Session {
public:
	/// Sends a message to the client: one JSON-RPC object as text, without a line break. Called from any thread, one at
	/// a time. `about` is the id of the request the message belongs to (its answer or its progress), or null for a
	/// message of the server's own: a transport with a stream per request sends it there.
	using Send = std::function<void(std::string_view message, const json& about)>;

	/// What a session may be told.
	struct Events {
		std::function<void(const json& params)> initialize = {}; ///< The client introduced itself (its params).
		std::function<void()> ready = {};                        ///< The client is ready for notifications.
		/// The client begins to follow a resource (true) or stops (false), each once for an address. It may refuse a
		/// beginning by throwing. Not called when the session closes.
		std::function<void(const std::string& uri, bool follow)> follows = {};
	};

	/// Opens a session.
	/// @param server What it offers; may go before the session, whose calls are then refused.
	/// @param send Sends a message to the client.
	/// @param context What a handler may ask for, e.g. who is signed in.
	Session(const Server& server, Send send, std::any context = {});
	/// Opens a session that is told of the handshake.
	/// @param server What it offers; may go before the session, whose calls are then refused.
	/// @param send Sends a message to the client.
	/// @param context What a handler may ask for, e.g. who is signed in.
	/// @param events What to call.
	Session(const Server& server, Send send, std::any context, Events events);
	/// Closes the session.
	~Session();
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	/// Reads one message of the client's: answers it, now or later, unless it is a notification. Never throws for what
	/// the message says. One thread at a time.
	/// @param message The message's text: untrusted.
	/// @return Whether an answer comes (now or later): false for a notification or a response, which a transport over
	///         HTTP acknowledges by itself.
	bool receive(std::string_view message);

	/// Sends a notification, if the client is ready for them; else drops it.
	/// @param method Its method, e.g. "notifications/message".
	/// @param params Its parameters.
	/// @return Whether it was sent.
	bool notify(std::string_view method, json params);

	/// Tells whether the client said it is initialized.
	/// @return Whether it did.
	[[nodiscard]] bool ready() const;
	/// Tells how many calls wait for their answer.
	/// @return How many.
	[[nodiscard]] std::size_t pending() const;
	/// Closes the session: the calls still running are cancelled, and nothing is sent any more.
	void close();

	/// What a session shares with the calls it started.
	struct State;

private:
	std::shared_ptr<State> state_; ///< Shared with the calls it started, which may outlive it.
};

} // namespace affresco::mcp
