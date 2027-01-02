/// @file
/// An agent's connection to a running app: the server, its session and the app's link put together (Bridge.hpp).

#include "affresco/mcp/Bridge.hpp"

#include "affresco/mcp/Stdio.hpp"
#include "bridge/Text.hpp"
#include "bridge/Tools.hpp"

#include <affresco/channel/Sockets.hpp>

#include <exception>
#include <thread>
#include <utility>

namespace affresco::mcp {

/// Gives tools.json, built in (Embed.cmake).
/// @return Its text.
std::string_view embeddedTools();

namespace {

/// The extension of the protocol through which a client takes requests as events.
constexpr std::string_view channelMethod = "notifications/claude/channel";

/// Makes what the server says of itself.
/// @param version Its version.
/// @param runner Runs its calls.
/// @return The options.
ServerOptions serverOptions(const std::string& version, std::function<void(std::function<void()>)> runner) {
	return {.name = "affrescoui",
	        .version = version,
	        .instructions = bridgeDefinitions()["instructions"].get<std::string>(),
	        .experimental = {{"claude/channel", json::object()}},
	        .listsChange = false,
	        .maxMessageBytes = affresco::maxMessageBytes,
	        .maxCalls = 64,
	        .runner = std::move(runner)};
}

} // namespace

const json& bridgeDefinitions() {
	static const json definitions = json::parse(embeddedTools());
	return definitions;
}

/// The link, the requests waiting, and the server.
struct Bridge::Impl {
	// In this order: the calls' threads end first, then the link's, which use the session
	Server server;                    ///< What the agent is offered.
	std::unique_ptr<Session> session; ///< The agent's.
	Workbench bench;                  ///< What the tools share.
	CallThreads threads;              ///< The calls'.

	/// Puts them together.
	/// @param options How to reach the app.
	/// @param send Sends a message to the client.
	Impl(const BridgeOptions& options, Session::Send send);
	~Impl();
	Impl(const Impl&) = delete;
	Impl& operator=(const Impl&) = delete;

	/// Makes the options of the link to the app.
	/// @param options How to reach it.
	/// @return They.
	HostOptions hostOptions(const BridgeOptions& options);
	/// Offers the tools and the prompts.
	void offer();
	/// Takes a person's request, or their cancelling one: kept for wait_for_request until it is answered, and pushed to
	/// an agent that listens to channel events.
	/// @param message The host's message.
	void take(const json& message);
	/// Takes the person's cancelling a request: it is no longer given out, the app drops a reply to it, and an agent
	/// that listens is told to stop working on it.
	/// @param message The host's message.
	void takeCancel(const json& message);
	/// Takes the name the client gives itself, the revisions' author after "agent/".
	/// @param params The handshake's parameters.
	void introduce(const json& params);
	/// Connects early, so requests sent before the first call arrive too.
	void connectEarly();
};

Bridge::Impl::Impl(const BridgeOptions& options, Session::Send send)
    : server(serverOptions(options.version, [this](std::function<void()> work) { threads.run(std::move(work)); })),
      bench(options, hostOptions(options)) {
	offer();
	session = std::make_unique<Session>(server, std::move(send), std::any(),
	                                    Session::Events{.initialize = [this](const json& params) { introduce(params); },
	                                                    .ready = [this] { connectEarly(); }});
	bench.listening = [this] { return session->ready(); };
}

Bridge::Impl::~Impl() {
	session->close(); // cancels the calls, which then end
	bench.link.stop();
	bench.requests.wake();
}

HostOptions Bridge::Impl::hostOptions(const BridgeOptions& options) {
	const std::filesystem::path socket = options.socketFolder / "agent.sock";
	return {.socket = socket,
	        .launchName = options.launchName,
	        .launch = options.launch,
	        .timeout = options.timeout,
	        .request = [this](const json& message) { take(message); },
	        .log = options.log,
	        .connect =
	            options.connect ? options.connect : [path = options.socketFolder / "agent.sock"](Executor& executor)
	            -> std::unique_ptr<Channel> { return channel::SocketChannel::connect(executor, path); }};
}

void Bridge::Impl::offer() {
	const json& definitions = bridgeDefinitions();
	for(const json& tool : definitions["tools"]) {
		const std::string name = tool["name"].get<std::string>();
		const Work work = bridgeTools().at(name);
		server.add(Tool{.name = name,
		                .description = tool["description"].get<std::string>(),
		                .inputSchema = tool["inputSchema"],
		                .annotations = member(tool, "annotations"),
		                .run = immediately([this, work](Request& call) {
			                Answer answer = work(bench, call);
			                return answer.content.is_string()
			                           ? toolText(answer.content.get_ref<const std::string&>(), answer.failed)
									   : toolBlocks(std::move(answer.content), answer.failed);
		                })});
	}
	for(const json& prompt : definitions["prompts"])
		server.add(Prompt{.name = prompt["name"].get<std::string>(),
		                  .description = prompt["description"].get<std::string>(),
		                  .get = immediately([&prompt](Request&) {
			                  return promptText(prompt["description"].get_ref<const std::string&>(),
							                    prompt["text"].get_ref<const std::string&>());
		                  })});
}

void Bridge::Impl::take(const json& message) {
	if(member(message, "type") == "cancel") {
		takeCancel(message);
		return;
	}
	const json request = bench.requests.add(message);
	bench.options.log("request " + textMember(request, "request_id") + " from " + textMember(request, "from") + " (" +
	                  textMember(request, "origin") + "): " + textMember(request, "text"));
	if(session->notify(channelMethod, channelEvent(request))) bench.working(request);
}

void Bridge::Impl::takeCancel(const json& message) {
	const std::string id = textMember(message, "request");
	if(id.empty()) return;
	bench.requests.forget(id);
	bench.options.log("request " + id + " cancelled by the person");
	session->notify(channelMethod,
	                {{"content", "The person cancelled request " + id + ": stop working on it and don't reply to it."},
	                 {"meta", {{"request_id", id}, {"sender", "user"}, {"origin", "app"}, {"cancelled", "true"}}}});
}

void Bridge::Impl::introduce(const json& params) {
	std::string name = textMember(member(params, "clientInfo"), "name");
	const std::scoped_lock lock(bench.mutex);
	bench.client = name.empty() ? "agent" : std::move(name);
}

void Bridge::Impl::connectEarly() {
	try {
		bench.link.ensure();
	} catch(const std::exception& failure) {
		bench.options.log(failure.what());
	}
}

namespace {

/// Gives the options with a log whose lines are kept whole, and roots the tools can use.
/// @param options The options.
/// @return They.
BridgeOptions prepared(BridgeOptions options) {
	options.log = [write = std::move(options.log)](std::string_view line) {
		if(write) write(printable(line)); // its text can come from people: a request
	};
	if(!options.tool)
		options.tool = [](const std::vector<std::string>&, std::chrono::seconds,
		                  const std::function<bool()>&) -> ToolRun {
			throw std::runtime_error("the affrescoui tool isn't found: set AFFRESCOUI_CLI");
		};
	return options;
}

} // namespace

Bridge::Bridge(BridgeOptions options, Session::Send send)
    : impl_(std::make_unique<Impl>(prepared(std::move(options)), std::move(send))) {}

Bridge::~Bridge() = default;

void Bridge::receive(std::string_view message) { impl_->session->receive(message); }

bool Bridge::settle(std::chrono::milliseconds longest) {
	const auto deadline = std::chrono::steady_clock::now() + longest;
	while(impl_->session->pending() > 0) {
		if(std::chrono::steady_clock::now() >= deadline) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	return true;
}

} // namespace affresco::mcp
