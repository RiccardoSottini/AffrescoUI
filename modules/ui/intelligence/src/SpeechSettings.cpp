/// @file
/// The natives of the voice part of the settings (SpeechSettings.hpp).

#include "SpeechSettings.hpp"

#include "affresco/intelligence/Providers.hpp"
#include "affresco/intelligence/Settings.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/speech/Server.hpp>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace affresco::intelligence {

using affresco::json;

namespace {

constexpr std::size_t maxModel = 200;            ///< The longest model name kept, in bytes.
constexpr const char* serverName = "The server"; ///< What a failure calls it.

/// A text argument, without the spaces around it.
/// @param arguments The arguments.
/// @param key Its name.
/// @return It, or "".
std::string argument(const json& arguments, const char* key) {
	if(!arguments.is_object() || !arguments.contains(key) || !arguments[key].is_string()) return {};
	const auto& given = arguments[key].get_ref<const std::string&>();
	const std::size_t first = given.find_first_not_of(" \t\r\n");
	if(first == std::string::npos) return {};
	return given.substr(first, given.find_last_not_of(" \t\r\n") - first + 1);
}

/// The server the form shows.
/// @param arguments `{ baseUrl, model? }`.
/// @return It, checked, or nullopt for an empty address.
/// @throws std::runtime_error If it can't be one: why, for people.
std::optional<speech::Server> serverOf(const json& arguments) {
	const std::string url = argument(arguments, "baseUrl");
	if(url.empty()) return std::nullopt;
	speech::Server server{speech::cleanServerUrl(url), argument(arguments, "model")};
	if(server.model.size() > maxModel) throw std::runtime_error("the model's name is too long");
	return server;
}

/// What intelligence.speech answers.
/// @param dataDir The data folder.
/// @return `{ baseUrl, model, system }`.
json speechJson(const std::filesystem::path& dataDir) {
	const speech::Server server = Settings::load(dataDir).speech.value_or(speech::Server{});
#if defined(__APPLE__) && !TARGET_OS_IPHONE
	constexpr bool system = true; // macOS recognises on the device
#else
	constexpr bool system = false;
#endif
	return {{"baseUrl", server.baseUrl}, {"model", server.model}, {"system", system}};
}

/// Why a test failed, for people.
/// @param failure The failure.
/// @return The sentence.
std::string reasonOf(const network::Failure& failure) {
	if(failure.code == "status" && failure.status == 404)
		return "The server answers, but not at /audio/transcriptions: start whisper.cpp's whisper-server with "
		       "--inference-path /v1/audio/transcriptions.";
	return describeFailure(failure, serverName, {});
}

/// intelligence.testSpeech, on a worker thread: half a second of silence to write down.
/// @param network Makes the HTTP client.
/// @param arguments `{ baseUrl, model? }`, as the form shows them.
/// @param call The call in progress.
/// @return `{ ok, message }`.
json testSpeech(const NetworkFactory& network, const json& arguments, affresco::CallProgress& call) {
	const auto failed = [](const std::string& why) { return json{{"ok", false}, {"message", why}}; };
	try {
		const std::optional<speech::Server> server = serverOf(arguments);
		if(!server) return failed("Type the server's address first.");
		HttpSession http(network, originOf(server->baseUrl).value_or(""));
		const std::vector<std::int16_t> silence(8000);
		const Outcome outcome =
		    http.fetch(speech::transcriptionRequest(*server, silence, "en"), [&call] { return call.cancelled(); });
		if(const auto* failure = std::get_if<network::Failure>(&outcome)) return failed(reasonOf(*failure));
		if(!speech::transcriptOf(std::get<network::Response>(outcome).body))
			return failed("The server answered with something else than a transcript.");
		return {{"ok", true}, {"message", "Connected: the server answered."}};
	} catch(const std::exception& error) {
		return failed(error.what());
	}
}

} // namespace

void registerSpeechCalls(affresco::Screen& screen, const std::filesystem::path& dataDir, NetworkFactory network,
                         std::function<void()> changed) {
	screen.onCall("intelligence.speech", [folder = dataDir](const std::string&) { return speechJson(folder).dump(); });
	screen.onCall("intelligence.saveSpeech",
	              [folder = dataDir, changed = std::move(changed)](const std::string& arguments) {
		              Settings settings = Settings::load(folder);
		              settings.speech = serverOf(json::parse(arguments, nullptr, false));
		              settings.save(folder);
		              if(changed) changed();
		              return speechJson(folder).dump();
	              });
	screen.onAsyncCall("intelligence.testSpeech",
	                   [network = std::move(network)](const std::string& arguments, affresco::CallProgress& call) {
		                   return testSpeech(network, json::parse(arguments, nullptr, false), call).dump();
	                   });
}

} // namespace affresco::intelligence
