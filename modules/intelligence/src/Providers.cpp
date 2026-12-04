/// @file
/// @brief The API providers' requests and answers (Providers.hpp).

#include "affresco/intelligence/Providers.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace affresco::intelligence {

using affresco::json;
namespace network = affresco::network;

namespace {

/// @brief The Messages API's version header.
constexpr const char* anthropicVersion = "2023-06-01";

/// @brief The headers of a provider's requests: its key and content type.
/// @param endpoint The provider.
/// @param json Whether the request has a JSON body.
/// @return The headers.
network::Headers headersOf(const Endpoint& endpoint, bool json) {
	network::Headers headers;
	if(json) headers.emplace_back("content-type", "application/json");
	headers.emplace_back("accept", "application/json");
	if(endpoint.provider->kind == Kind::Anthropic) {
		headers.emplace_back("anthropic-version", anthropicVersion);
		if(!endpoint.key.empty()) headers.emplace_back("x-api-key", endpoint.key);
	} else if(!endpoint.key.empty()) {
		headers.emplace_back("authorization", "Bearer " + endpoint.key);
	}
	return headers;
}

/// @brief The URL of a path under a provider's base: the Messages API's base has no "/v1", Chat Completions' has.
/// @param endpoint The provider.
/// @param path E.g. "/models".
/// @return The URL.
std::string urlOf(const Endpoint& endpoint, std::string_view path) {
	return endpoint.baseUrl + (endpoint.provider->kind == Kind::Anthropic ? "/v1" : "") + std::string(path);
}

/// @brief Whether an OpenAI model id names a chat model (not embeddings, speech, images or moderation).
/// @param id The id.
/// @return Whether it does.
bool isChatModel(const std::string& id) {
	constexpr std::array<std::string_view, 5> starts{"gpt-", "o1", "o3", "o4", "chatgpt-"};
	constexpr std::array<std::string_view, 10> never{"embedding", "whisper",    "tts",   "dall-e",     "audio",
	                                                 "realtime",  "transcribe", "image", "moderation", "search"};
	if(std::ranges::none_of(starts, [&](std::string_view start) { return id.starts_with(start); })) return false;
	return std::ranges::none_of(never, [&](std::string_view word) { return id.find(word) != std::string::npos; });
}

/// @brief Whether a compatible server's model id names an embedding model, which can't chat.
/// @param id The id, e.g. "text-embedding-nomic-embed-text-v1.5".
/// @return Whether it does.
bool isEmbeddingModel(std::string id) {
	for(char& c : id) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return id.contains("embed");
}

/// @brief Whether a models list's id is one to offer: not empty, not too long, a chat model (OpenAI's), not an
/// embedding model (a compatible server's: LM Studio lists them beside the chat ones).
/// @param kind The provider's kind.
/// @param id The id.
/// @return Whether it is.
bool chatModelOf(Kind kind, const std::string& id) {
	if(id.empty() || id.size() > 200) return false;
	if(kind == Kind::OpenAI) return isChatModel(id);
	return kind != Kind::OpenAICompatible || !isEmbeddingModel(id);
}

/// @brief The tools in the Messages API's shape.
/// @param tools The tools.
/// @return `[{name, description, input_schema}]`.
json anthropicTools(const std::vector<ToolSpec>& tools) {
	json list = json::array();
	for(const ToolSpec& tool : tools)
		list.push_back({{"name", tool.name}, {"description", tool.description}, {"input_schema", tool.parameters}});
	return list;
}

/// @brief The tools in Chat Completions' shape.
/// @param tools The tools.
/// @return `[{type: "function", function: {name, description, parameters}}]`.
json openaiTools(const std::vector<ToolSpec>& tools) {
	json list = json::array();
	for(const ToolSpec& tool : tools)
		list.push_back(
		    {{"type", "function"},
			 {"function", {{"name", tool.name}, {"description", tool.description}, {"parameters", tool.parameters}}}});
	return list;
}

/// @brief The most tokens an answer may report: no real answer writes more (2^40), and a count kept below it can't
/// overflow the request's sum (AgentRun's written_).
constexpr long long maxReportedTokens = 1LL << 40;

/// @brief A member of an answer's object, read without trusting the answer's shape.
/// @param object The object (any JSON).
/// @param key The member.
/// @return It, or null when @p object isn't an object or has no such member. Refers into @p object, or to a null
/// that lives as long as the program.
const json& memberOf(const json& object, const char* key) {
	static const json none;
	if(!object.is_object()) return none;
	const auto found = object.find(key);
	return found == object.end() ? none : *found;
}

/// @brief A text member of an answer's object.
/// @param object The object (any JSON).
/// @param key The member.
/// @return Its text, or "" when it is missing or isn't a string.
std::string textField(const json& object, const char* key) {
	const json& value = memberOf(object, key);
	return value.is_string() ? value.get<std::string>() : std::string();
}

/// @brief A count of tokens an answer reports, bounded: an integer (or a finite number, truncated as before) in
/// [0, maxReportedTokens]; a larger one is maxReportedTokens, and a negative one, or anything else, 0. A server may
/// send any value, and a raw one would be undefined behaviour (a float out of range) or lower the request's sum
/// (a negative), so the limit on what a request may spend (AgentOptions::maxOutputTokens) never trips.
/// @param object The object (any JSON).
/// @param key The member.
/// @return The count.
long long countField(const json& object, const char* key) {
	const json& value = memberOf(object, key);
	if(value.is_number_unsigned())
		return static_cast<long long>(
		    std::min(value.get<std::uint64_t>(), static_cast<std::uint64_t>(maxReportedTokens)));
	if(value.is_number_integer()) return std::clamp(value.get<long long>(), 0LL, maxReportedTokens);
	if(!value.is_number_float()) return 0;
	const double count = value.get<double>();
	if(!std::isfinite(count) || count <= 0) return 0;
	return count >= static_cast<double>(maxReportedTokens) ? maxReportedTokens : static_cast<long long>(count);
}

/// @brief An object member of an answer's object: a tool's input.
/// @param object The object (any JSON).
/// @param key The member.
/// @return It, or {} when it is missing or isn't an object.
json objectField(const json& object, const char* key) {
	const json& value = memberOf(object, key);
	return value.is_object() ? value : json::object();
}

/// @brief A Messages API stop reason in the agent's words (Turn::stop).
/// @param stop The provider's word, or "".
/// @return "end", "tools", "length", or @p stop itself.
std::string anthropicStop(const std::string& stop) {
	if(stop == "end_turn" || stop == "stop_sequence") return "end";
	if(stop == "tool_use") return "tools";
	return stop == "max_tokens" ? "length" : stop;
}

/// @brief A Chat Completions finish reason in the agent's words (Turn::stop).
/// @param stop The provider's word, or "".
/// @return "end", "tools", "length", or @p stop itself.
std::string openaiStop(const std::string& stop) {
	if(stop == "stop") return "end";
	return stop == "tool_calls" ? "tools" : stop; // "length" is the agent's word already
}

/// @brief Adds one content block of a Messages API answer to a turn: a text, or a tool call; any other block (a
/// thinking one, one that isn't an object) is skipped. A field of the wrong type reads as "" or {}.
/// @param turn The turn.
/// @param block The block (any JSON).
void addBlock(Turn& turn, const json& block) {
	const std::string type = textField(block, "type");
	if(type == "text") turn.text += (turn.text.empty() ? "" : "\n") + textField(block, "text");
	else if(type == "tool_use")
		turn.calls.push_back({textField(block, "id"), textField(block, "name"), objectField(block, "input")});
}

/// @brief Reads a Messages API answer.
/// @param answer Its body, parsed.
/// @return The turn.
/// @throws std::runtime_error If it has no content list.
Turn anthropicTurn(const json& answer) {
	const json& content = memberOf(answer, "content");
	if(!content.is_array()) throw std::runtime_error("the answer has no content");
	Turn turn;
	for(const json& block : content) addBlock(turn, block);
	turn.stop = anthropicStop(textField(answer, "stop_reason"));
	turn.message = {{"role", "assistant"}, {"content", content}}; // whole, thinking blocks included
	turn.outputTokens = countField(memberOf(answer, "usage"), "output_tokens");
	return turn;
}

/// @brief One tool call of a Chat Completions answer: its id, its function's name and its arguments, a JSON text
/// (or, from some compatible servers, the object itself). A name or id that isn't a text reads as "" (a call with no
/// name is then refused as an unknown tool), and arguments that aren't an object as {}.
/// @param call The call (any JSON).
/// @return It, or nullopt when @p call isn't an object (it is skipped).
std::optional<ToolCall> callOf(const json& call) {
	if(!call.is_object()) return std::nullopt;
	const json& function = memberOf(call, "function");
	const json& arguments = memberOf(function, "arguments");
	json input = arguments.is_string() ? parseAnswerJson(arguments.get_ref<const std::string&>()) : arguments;
	if(!input.is_object()) input = json::object();
	return ToolCall{textField(call, "id"), textField(function, "name"), std::move(input)};
}

/// @brief Reads a Chat Completions answer.
/// @param answer Its body, parsed.
/// @return The turn.
/// @throws std::runtime_error If it has no choice with a message.
Turn openaiTurn(const json& answer) {
	const json& choices = memberOf(answer, "choices");
	if(!choices.is_array() || choices.empty() || !choices[0].contains("message"))
		throw std::runtime_error("the answer has no choices");
	const json& choice = choices[0];
	const json& message = memberOf(choice, "message");
	Turn turn;
	turn.text = textField(message, "content");
	turn.message = {{"role", "assistant"}, {"content", turn.text}};
	if(const json& calls = memberOf(message, "tool_calls"); calls.is_array() && !calls.empty()) {
		turn.message["tool_calls"] = calls;
		for(const json& call : calls)
			if(std::optional<ToolCall> read = callOf(call)) turn.calls.push_back(*std::move(read));
	}
	turn.stop = turn.calls.empty() ? openaiStop(textField(choice, "finish_reason")) : "tools";
	turn.outputTokens = countField(memberOf(answer, "usage"), "completion_tokens");
	return turn;
}

/// @brief A provider's own error message in an error body, if it has one.
/// @param body The body.
/// @return E.g. "model not found", or "".
std::string errorMessageOf(const std::string& body) {
	const json parsed = parseAnswerJson(body);
	if(!parsed.is_object()) return "";
	const json error = parsed.value("error", json());
	if(error.is_object() && error.contains("message") && error["message"].is_string())
		return error["message"].get<std::string>();
	if(error.is_string()) return error.get<std::string>();
	return parsed.contains("message") && parsed["message"].is_string() ? parsed["message"].get<std::string>() : "";
}

/// @brief Whether a character may be part of a key.
/// @param c The character.
/// @return Whether it may.
bool keyCharacter(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_'; }

} // namespace

json parseAnswerJson(std::string_view text) {
	try {
		return affresco::parseUntrusted(text);
	} catch(...) { // not JSON, too deep, or a number no double holds
		return json(json::value_t::discarded);
	}
}

network::Request modelsRequest(const Endpoint& endpoint) {
	network::Request request;
	request.method = "GET";
	request.url = urlOf(endpoint, "/models") + (endpoint.provider->kind == Kind::Anthropic ? "?limit=100" : "");
	request.headers = headersOf(endpoint, false);
	request.timeout = std::chrono::milliseconds(15000);
	request.retries = 1;
	request.maxBodyBytes = std::size_t{2} << 20;
	return request;
}

std::vector<Model> parseModels(Kind kind, const std::string& body) {
	const json parsed = parseAnswerJson(body);
	std::vector<Model> models;
	if(!parsed.is_object() || !parsed.contains("data") || !parsed["data"].is_array()) return models;
	for(const json& entry : parsed["data"]) {
		if(!entry.is_object() || !entry.contains("id") || !entry["id"].is_string()) continue;
		const std::string id = entry["id"].get<std::string>();
		if(!chatModelOf(kind, id)) continue;
		const std::string name = entry.contains("display_name") && entry["display_name"].is_string()
		                             ? entry["display_name"].get<std::string>()
		                             : id;
		models.push_back({id, name, json()});
		if(models.size() >= 500) break;
	}
	std::ranges::sort(models, {}, &Model::id);
	return models;
}

void addUser(Kind kind, Conversation& conversation, const std::string& text) {
	(void)kind; // both shapes take a plain text message
	conversation.messages.push_back({{"role", "user"}, {"content", text}});
}

void addAssistant(Conversation& conversation, const Turn& turn) { conversation.messages.push_back(turn.message); }

void addResults(Kind kind, Conversation& conversation, const std::vector<ToolResult>& results) {
	if(kind == Kind::Anthropic) {
		json blocks = json::array();
		for(const ToolResult& result : results)
			blocks.push_back({{"type", "tool_result"},
			                  {"tool_use_id", result.id},
			                  {"content", result.content},
			                  {"is_error", result.error}});
		conversation.messages.push_back({{"role", "user"}, {"content", blocks}});
		return;
	}
	for(const ToolResult& result : results)
		conversation.messages.push_back({{"role", "tool"},
		                                 {"tool_call_id", result.id},
		                                 {"content", result.error ? "Error: " + result.content : result.content}});
}

network::Request chatRequest(const Endpoint& endpoint, const Conversation& conversation,
                             const std::vector<ToolSpec>& tools) {
	const Kind kind = endpoint.provider->kind;
	json body;
	if(kind == Kind::Anthropic) {
		body = {{"model", endpoint.model},
		        {"max_tokens", maxOutputTokens},
		        {"system", conversation.system},
		        {"messages", conversation.messages}};
		if(!tools.empty()) body["tools"] = anthropicTools(tools);
	} else {
		json messages = json::array({{{"role", "system"}, {"content", conversation.system}}});
		for(const json& message : conversation.messages) messages.push_back(message);
		body = {{"model", endpoint.model}, {"messages", messages}};
		// OpenAI's newer models take max_completion_tokens only; compatible servers (Ollama, LM Studio) max_tokens
		body[kind == Kind::OpenAI ? "max_completion_tokens" : "max_tokens"] = maxOutputTokens;
		if(!tools.empty()) body["tools"] = openaiTools(tools);
	}
	network::Request request;
	request.method = "POST";
	request.url = urlOf(endpoint, kind == Kind::Anthropic ? "/messages" : "/chat/completions");
	request.headers = headersOf(endpoint, true);
	request.body = body.dump(-1, ' ', false, json::error_handler_t::replace);
	request.timeout = endpoint.provider->timeout;
	request.maxBodyBytes = std::size_t{4} << 20;
	return request;
}

Turn parseTurn(Kind kind, const std::string& body) {
	const json parsed = parseAnswerJson(body);
	if(parsed.is_discarded()) throw std::runtime_error("the answer isn't JSON");
	return kind == Kind::Anthropic ? anthropicTurn(parsed) : openaiTurn(parsed);
}

std::string redact(std::string text, const std::string& key) {
	if(!key.empty())
		for(std::size_t at = text.find(key); at != std::string::npos; at = text.find(key, at))
			text.replace(at, key.size(), "[hidden]");
	// A part of the key echoed back (its first 8 characters, or all of a shorter one) hides the word it is in
	const std::string prefix = key.substr(0, std::min<std::size_t>(key.size(), 8));
	std::string out;
	for(std::size_t i = 0; i < text.size();) {
		std::size_t end = i;
		while(end < text.size() && keyCharacter(text[end])) ++end;
		const std::string_view word(text.data() + i, end - i);
		const bool looksLikeKey = word.starts_with("sk-") || word.starts_with("sk_") || word.size() >= 16 ||
		                          (!prefix.empty() && word.find(prefix) != std::string_view::npos);
		if(end > i) {
			out += looksLikeKey ? "[hidden]" : std::string(word);
			i = end;
		} else {
			out += text[i++];
		}
	}
	return out;
}

std::string describeFailure(const network::Failure& failure, const std::string& providerName, const std::string& key) {
	if(failure.code == "status") {
		if(failure.status == 401 || failure.status == 403)
			return std::format("{} refused the API key ({}). Check it in the AffrescoUI Launcher's Settings.",
			                   providerName, failure.status);
		if(failure.status == 429) return providerName + " is rate limiting the requests (429): try again in a moment.";
		std::string said = redact(errorMessageOf(failure.body), key);
		if(said.size() > 300) said = said.substr(0, 300) + "…";
		return std::format("{} answered {}{}", providerName, failure.status, said.empty() ? "." : ": " + said);
	}
	if(failure.code == "timeout") return providerName + " didn't answer in time.";
	if(failure.code == "refused") return "Can't reach " + providerName + ": " + redact(failure.message, key);
	if(failure.code == "tooLarge") return providerName + "'s answer was too large.";
	if(failure.code == "cancelled") return "Stopped.";
	return "Can't reach " + providerName + " (" + redact(failure.message, key) + ").";
}

} // namespace affresco::intelligence
