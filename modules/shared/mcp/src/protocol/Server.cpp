/// @file
/// What a Model Context Protocol server offers, the results handlers give and the calls they answer (Server.hpp).

#include "affresco/mcp/Server.hpp"

#include "protocol/State.hpp"

#include <algorithm>
#include <cctype>
#include <exception>

namespace affresco::mcp {

namespace {

/// Puts an entry in a list, in place of the one with the same key.
/// @param list The list.
/// @param entry The entry.
/// @param key The member that tells entries apart.
template <typename Entry> void put(std::vector<Entry>& list, Entry entry, std::string Entry::* key) {
	const auto same = std::ranges::find(list, entry.*key, key);
	if(same == list.end()) list.push_back(std::move(entry));
	else *same = std::move(entry);
}

/// Reads a percent-encoded text.
/// @param text The text; a '%' without two hex digits after it stays.
/// @return What it says.
std::string percentDecoded(std::string_view text) {
	const auto digit = [](char c) -> int {
		if(c >= '0' && c <= '9') return c - '0';
		const char low = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		return low >= 'a' && low <= 'f' ? low - 'a' + 10 : -1;
	};
	std::string out;
	for(std::size_t i = 0; i < text.size(); ++i) {
		const int high = text[i] == '%' && i + 2 < text.size() ? digit(text[i + 1]) : -1;
		const int low = high >= 0 ? digit(text[i + 2]) : -1;
		if(low < 0) {
			out += text[i];
			continue;
		}
		out += static_cast<char>(high * 16 + low);
		i += 2;
	}
	return out;
}

} // namespace

/* Server */

Server::Server(ServerOptions options) : impl_(std::make_shared<Impl>(std::move(options))) {}

Server::~Server() = default;

std::vector<std::shared_ptr<Session::State>> Server::Impl::open() {
	const std::scoped_lock lock(mutex);
	std::vector<std::shared_ptr<Session::State>> found;
	std::erase_if(sessions, [&found](const std::weak_ptr<Session::State>& session) {
		std::shared_ptr<Session::State> state = session.lock();
		const bool gone = !state;
		if(state) found.push_back(std::move(state));
		return gone;
	});
	return found;
}

void Server::Impl::changed(std::string_view list) {
	if(!options.listsChange) return;
	for(const std::shared_ptr<Session::State>& session : open())
		session->notify("notifications/" + std::string(list) + "/list_changed", json());
}

void Server::add(Tool tool) {
	{
		const std::scoped_lock lock(impl_->mutex);
		put(impl_->tools, std::move(tool), &Tool::name);
	}
	impl_->changed("tools");
}

void Server::add(Resource resource) {
	{
		const std::scoped_lock lock(impl_->mutex);
		put(impl_->resources, std::move(resource), &Resource::uri);
	}
	impl_->changed("resources");
}

void Server::add(ResourceTemplate resources) {
	{
		const std::scoped_lock lock(impl_->mutex);
		put(impl_->templates, std::move(resources), &ResourceTemplate::uriTemplate);
	}
	impl_->changed("resources");
}

void Server::add(Prompt prompt) {
	{
		const std::scoped_lock lock(impl_->mutex);
		put(impl_->prompts, std::move(prompt), &Prompt::name);
	}
	impl_->changed("prompts");
}

void Server::removeTool(std::string_view name) {
	{
		const std::scoped_lock lock(impl_->mutex);
		if(std::erase_if(impl_->tools, [name](const Tool& tool) { return tool.name == name; }) == 0) return;
	}
	impl_->changed("tools");
}

void Server::removeResource(std::string_view address) {
	{
		const std::scoped_lock lock(impl_->mutex);
		const std::size_t gone =
		    std::erase_if(impl_->resources, [address](const Resource& item) { return item.uri == address; }) +
		    std::erase_if(impl_->templates,
			              [address](const ResourceTemplate& item) { return item.uriTemplate == address; });
		if(gone == 0) return;
	}
	impl_->changed("resources");
}

void Server::resourceUpdated(const std::string& uri) {
	for(const std::shared_ptr<Session::State>& session : impl_->open()) {
		bool follows = false;
		{
			const std::scoped_lock lock(session->mutex);
			follows = session->subscriptions.contains(uri);
		}
		if(follows) session->notify("notifications/resources/updated", {{"uri", uri}});
	}
}

/* Results */

json toolText(std::string_view text, bool failed) {
	return toolBlocks(json::array({json{{"type", "text"}, {"text", text}}}), failed);
}

json toolBlocks(json content, bool failed) { return {{"content", std::move(content)}, {"isError", failed}}; }

json toolValue(const json& value) {
	json result = toolText(value.dump(-1, ' ', false, json::error_handler_t::replace));
	result["structuredContent"] = value;
	return result;
}

json resourceText(std::string_view uri, std::string_view mimeType, std::string_view text) {
	json item = {{"uri", uri}};
	if(!mimeType.empty()) item["mimeType"] = mimeType;
	item["text"] = text;
	return {{"contents", json::array({std::move(item)})}};
}

json promptText(std::string_view description, std::string_view text) {
	json message = {{"role", "user"}, {"content", {{"type", "text"}, {"text", text}}}};
	return {{"description", description}, {"messages", json::array({std::move(message)})}};
}

std::optional<json> matchTemplate(std::string_view uriTemplate, std::string_view uri) {
	json variables = json::object();
	std::size_t at = 0;
	while(!uriTemplate.empty()) {
		const std::size_t open = uriTemplate.find('{');
		const std::string_view literal = uriTemplate.substr(0, open);
		if(uri.substr(at, literal.size()) != literal) return std::nullopt;
		at += literal.size();
		if(open == std::string_view::npos) break;
		const std::size_t close = uriTemplate.find('}', open);
		if(close == std::string_view::npos) return std::nullopt;
		const std::string_view name = uriTemplate.substr(open + 1, close - open - 1);
		uriTemplate.remove_prefix(close + 1);
		// Up to what follows the variable in the template, and never across a '/'
		std::size_t end = std::min(uri.find('/', at), uri.size());
		if(!uriTemplate.empty() && uriTemplate.front() != '{') end = std::min(uri.find(uriTemplate.front(), at), end);
		if(end == at) return std::nullopt;
		variables[std::string(name)] = percentDecoded(uri.substr(at, end - at));
		at = end;
	}
	if(at != uri.size()) return std::nullopt;
	return variables;
}

/* Request */

void Request::Impl::cancel() {
	std::function<void()> callback;
	{
		const std::scoped_lock lock(mutex);
		if(cancelled.exchange(true)) return;
		callback = std::exchange(onCancel, nullptr);
	}
	if(callback) callback();
}

std::shared_ptr<Session::State> Request::Impl::settle() {
	if(answered.exchange(true) || cancelled) return nullptr;
	std::shared_ptr<Session::State> state = session.lock();
	if(!state) return nullptr;
	const std::scoped_lock lock(state->mutex);
	state->running.erase(id.dump());
	return state;
}

Request::Request(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

Request::~Request() {
	if(impl_->answered) return;
	try {
		fail(ErrorCode::Internal, "the call ended without an answer");
	} catch(...) { // nothing more can be done for a client that can't even be told
		impl_->answered = true;
	}
}

const std::string& Request::name() const noexcept { return impl_->name; }

const json& Request::arguments() const noexcept { return impl_->arguments; }

const std::any& Request::context() const noexcept { return impl_->context; }

bool Request::cancelled() const noexcept { return impl_->cancelled; }

void Request::onCancel(std::function<void()> callback) const {
	{
		const std::scoped_lock lock(impl_->mutex);
		if(!impl_->cancelled) {
			impl_->onCancel = std::move(callback);
			return;
		}
	}
	if(callback) callback();
}

void Request::progress(double done, std::optional<double> total, std::string_view message) {
	if(impl_->progressToken.is_null() || impl_->answered || impl_->cancelled) return;
	const std::shared_ptr<Session::State> session = impl_->session.lock();
	if(!session) return;
	json params = {{"progressToken", impl_->progressToken}, {"progress", done}};
	if(total) params["total"] = *total;
	if(!message.empty()) params["message"] = message;
	session->write({{"jsonrpc", "2.0"}, {"method", "notifications/progress"}, {"params", std::move(params)}},
	               impl_->id);
}

void Request::answer(json result) {
	if(const std::shared_ptr<Session::State> session = impl_->settle()) session->result(impl_->id, std::move(result));
}

void Request::fail(ErrorCode code, std::string_view message) {
	if(const std::shared_ptr<Session::State> session = impl_->settle()) session->error(impl_->id, code, message);
}

Handler immediately(std::function<json(Request&)> function) {
	return [function = std::move(function)](const std::shared_ptr<Request>& request) {
		request->answer(function(*request));
	};
}

} // namespace affresco::mcp
