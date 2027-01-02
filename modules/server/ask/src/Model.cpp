/// @file
/// Models: written down, given again, and over HTTP (Model.hpp).

#include "affresco/ask/Model.hpp"

#include <affresco/server/Exchanges.hpp>

#include <algorithm>
#include <exception>
#include <ranges>
#include <string_view>
#include <utility>

namespace affresco::ask {

namespace {

/// What a prompt's asker said. @param prompt It. @return Their words, or "".
std::string wordsOf(const Prompt& prompt) {
	const auto asked = std::ranges::find(prompt.said, Said::By::Asker, &Said::by);
	return asked == prompt.said.end() ? "" : asked->text;
}

/// The role a part of a prompt has in a chat. Data is the user's side of it: a model gives it no authority.
/// @param by Who says it. @return The role.
std::string_view roleOf(Said::By by) {
	if(by == Said::By::Server) return "system";
	return by == Said::By::Model ? "assistant" : "user";
}

/// A count another system says. @param value It. @return It, or 0.
std::uint64_t countOf(const json& value) {
	constexpr std::uint64_t most = 100'000'000;
	return value.is_number_unsigned() ? std::min(value.get<std::uint64_t>(), most) : 0;
}

/// A model over HTTP.
class OverHttp final : public Model {
public:
	/// One. @param address Where. @param exchange What sends the call.
	OverHttp(ModelAddress address, server::Exchange exchange)
	    : address_(std::move(address)), exchange_(std::move(exchange)) {}
	Spoken answer(const Prompt& prompt) override {
		server::Reply reply;
		try {
			const std::scoped_lock one(mutex_);
			reply = exchange_(chatCall(address_, prompt));
		} catch(const std::exception&) { // its sentence may name the address
			throw ModelFailed("The model can't be reached.");
		}
		return readChat(reply);
	}

private:
	ModelAddress address_;      ///< Where.
	server::Exchange exchange_; ///< What sends the call.
	std::mutex mutex_;          ///< One call at a time is sent: an exchange is for one thread.
};

} // namespace

std::uint64_t Prompt::tokens() const noexcept {
	std::uint64_t bytes = 0;
	for(const Said& one : said) bytes += one.text.size();
	return bytes / 4;
}

Written::Written(const json& file) {
	const auto fail = [] {
		throw DocumentError(
		    R"(a model's answers are {"resource": name, "answers": [{"words": text, "answer": {...}}]})");
	};
	const json answers = file.is_object() ? file.value("answers", json()) : json();
	if(!answers.is_array()) fail();
	for(const json& one : answers) {
		if(!one.is_object() || !one.contains("words") || !one["words"].is_string() || !one.contains("answer")) fail();
		One written{.words = one["words"].get<std::string>(), .answers = {}};
		const json& given = one["answer"];
		for(const json& answer : given.is_array() ? given : json::array({given}))
			written.answers.push_back(answer.is_string() ? answer.get<std::string>() : answer.dump());
		if(written.answers.empty()) fail();
		written_.push_back(std::move(written));
	}
}

Spoken Written::answer(const Prompt& prompt) {
	const std::string words = wordsOf(prompt);
	const auto found = std::ranges::find(written_, words, &One::words);
	if(found == written_.end()) throw ModelFailed("No answer is written down for these words.");
	const auto turn = static_cast<std::size_t>(std::ranges::count(prompt.said, Said::By::Model, &Said::by));
	if(turn >= found->answers.size()) throw ModelFailed("No further answer is written down for these words.");
	const std::string& text = found->answers[turn];
	return {.text = text, .tokensIn = prompt.tokens(), .tokensOut = text.size() / 4};
}

std::shared_ptr<Model> writtenAnswers(const std::string& file) {
	return std::make_shared<Written>(server::readData(file));
}

Spoken Again::answer(const Prompt& /*prompt*/) {
	const std::scoped_lock lock(mutex_);
	if(next_ >= answers_.size()) throw ModelFailed("No further answer was kept.");
	return {.text = answers_[next_++]};
}

server::OutgoingCall chatCall(const ModelAddress& address, const Prompt& prompt) {
	json messages = json::array();
	for(const Said& one : prompt.said) messages.push_back({{"role", roleOf(one.by)}, {"content", one.text}});
	json body = {{"messages", std::move(messages)}, {"max_tokens", prompt.answerTokens}, {"stream", false}};
	if(!address.name.empty()) body["model"] = address.name;
	server::OutgoingCall call;
	call.connection = "model";
	call.operation = "answer";
	call.method = "POST";
	call.url = address.url;
	while(call.url.ends_with('/')) call.url.pop_back();
	call.url += "/v1/chat/completions";
	call.headers = {{"Content-Type", "application/json"}, {"Accept", "application/json"}};
	if(!address.key.empty()) call.headers.emplace_back("Authorization", "Bearer " + address.key);
	call.body = body.dump(-1, ' ', false, json::error_handler_t::replace);
	call.timeoutMs = address.timeoutMs;
	call.maxBytes = Model::mostBytes * 4; // its text, escaped
	call.privateAllowed = address.isPrivate;
	return call;
}

Spoken readChat(const server::Reply& reply) {
	if(reply.status < 200 || reply.status > 299)
		throw ModelFailed("The model answered with status " + std::to_string(reply.status) + ".");
	if(reply.body.size() > Model::mostBytes * 4) throw ModelFailed("The model's answer is too long.");
	json said;
	try {
		said = parseUntrusted(reply.body);
	} catch(const std::exception&) { // what is wrong may quote it
		throw ModelFailed("The model's answer can't be read.");
	}
	if(!said.is_object()) throw ModelFailed("The model's answer can't be read.");
	const json choices = said.value("choices", json());
	const json first = choices.is_array() && !choices.empty() ? choices.front() : json();
	const json message = first.is_object() ? first.value("message", json()) : json();
	const json text = message.is_object() ? message.value("content", json()) : json();
	if(!text.is_string()) throw ModelFailed("The model's answer can't be read.");
	Spoken spoken{.text = text.get<std::string>()};
	if(spoken.text.size() > Model::mostBytes) throw ModelFailed("The model's answer is too long.");
	if(const json usage = said.value("usage", json()); usage.is_object()) {
		spoken.tokensIn = countOf(usage.value("prompt_tokens", json()));
		spoken.tokensOut = countOf(usage.value("completion_tokens", json()));
	}
	return spoken;
}

std::shared_ptr<Model> modelOverHttp(ModelAddress address, server::Exchange exchange) {
	return std::make_shared<OverHttp>(std::move(address), std::move(exchange));
}

} // namespace affresco::ask
