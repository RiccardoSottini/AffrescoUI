/// @file
/// @brief Fuzzes what a model's provider answers, as the in-process agent reads it (modules/intelligence): the input's
/// first line is the key that was sent, the rest the body, read by parseTurn() for both kinds of API, parseModels()
/// for every kind, describeFailure() and refusesTools() as a failed request's body and message, and firstObject() as
/// the text of a model given no tools.
///
/// Besides not crashing: parseTurn() throws std::runtime_error only, each call's input is an object and the tokens
/// stay within [0, 2^40]; a failure's text never holds the key; the answer found in a text is an object or nothing.

#include "Answers.hpp"
#include "Fuzz.hpp"
#include "affresco/intelligence/Providers.hpp"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>

namespace intelligence = affresco::intelligence;

namespace {

/// @brief The most tokens a provider's count is read as.
constexpr long long mostTokens = 1LL << 40;

/// @brief Reads a body as an answer of one kind, checking what it reads to.
/// @param kind The provider's kind.
/// @param body The body.
void readTurn(intelligence::Kind kind, const std::string& body) {
	try {
		const intelligence::Turn turn = intelligence::parseTurn(kind, body);
		if(turn.outputTokens < 0 || turn.outputTokens > mostTokens)
			affresco::fuzz::broken("the tokens stay within [0, 2^40]");
		for(const intelligence::ToolCall& call : turn.calls)
			if(!call.input.is_object()) affresco::fuzz::broken("a call's input is an object");
	} catch(const std::runtime_error&) {
		return; // refused, said for people, as it should be
	} catch(const std::exception&) {
		affresco::fuzz::broken("parseTurn throws std::runtime_error only");
	}
}

/// @brief Whether a text holds a key: only checked for keys of 8 key characters or more, which the failure's own
/// words (its provider's name, "Settings") never hold.
/// @param text The text.
/// @param key The key.
/// @param plain The failure's text with no body or message of its own.
/// @return Whether it shows the key.
bool shows(const std::string& text, const std::string& key, const std::string& plain) {
	if(key.size() < 8 || plain.contains(key)) return false;
	for(const char c : key)
		if(!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
	return text.contains(key);
}

/// @brief Describes a failed request whose body or message is the input, checking the key never shows.
/// @param code The failure's code.
/// @param status Its status.
/// @param body The body or message.
/// @param key The key.
void describe(const char* code, int status, const std::string& body, const std::string& key) {
	const bool isStatus = std::string_view(code) == "status";
	const affresco::network::Failure failure{code, isStatus ? "" : body, status, isStatus ? body : ""};
	const std::string plain = intelligence::describeFailure({code, "", status, ""}, "Model host", key);
	if(shows(intelligence::describeFailure(failure, "Model host", key), key, plain))
		affresco::fuzz::broken("a failure's text never holds the key");
	static_cast<void>(intelligence::refusesTools(failure));
}

} // namespace

/// @brief Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// @brief libFuzzer's entry point: reads the input's body as each kind of provider's answer, and as a failure's.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view input = affresco::fuzz::text(data, size);
	const std::size_t line = input.find('\n');
	const std::string key(input.substr(0, line == std::string_view::npos ? 0 : line));
	const std::string body(line == std::string_view::npos ? input : input.substr(line + 1));

	readTurn(intelligence::Kind::Anthropic, body);
	readTurn(intelligence::Kind::OpenAI, body);
	for(const intelligence::Kind kind :
	    {intelligence::Kind::Anthropic, intelligence::Kind::OpenAI, intelligence::Kind::OpenAICompatible})
		static_cast<void>(intelligence::parseModels(kind, body));

	for(const int status : {400, 404, 500}) describe("status", status, body, key);
	describe("refused", 0, body, key);
	describe("network", 0, body, key);

	const affresco::json said = intelligence::firstObject(body);
	if(!said.is_discarded() && !said.is_object()) affresco::fuzz::broken("the answer found is an object or nothing");
	return 0;
}
