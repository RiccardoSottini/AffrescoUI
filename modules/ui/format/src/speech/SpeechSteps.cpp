/// @file
/// The "listen" step: the microphone goes on from the person's own press, and what they say is written into the
/// state (Listening).

#include "Engine.hpp"
#include "Listening.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace affresco::format {

namespace {

constexpr std::size_t maxLanguage = 35; ///< The longest language tag (RFC 5646's advice for a buffer).

/// The language a step names.
/// @param s The step.
/// @return Its tag, or "" for the screen's own.
std::string languageOf(const Running& s) {
	if(!s.step.contains("language")) return {};
	const json given = s.deciding("language");
	if(given.is_null()) return {};
	std::string language = string(given, s.where + ".language");
	const bool tag = language.size() <= maxLanguage && std::ranges::all_of(language, [](char c) {
		                 return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
	                 });
	if(!tag) fail(s.where + ".language", R"(expected a language tag, as "en" or "fr-CA")");
	return language;
}

/// Starts listening, from the person's own press only.
/// @param s The step.
void startListening(const Running& s) {
	if(!s.step.contains("into")) fail(s.where, R"(a "listen" that starts needs "into")");
	const json::json_pointer into = s.decidingTarget("into");
	std::string language = languageOf(s);
	Engine& engine = s.steps.engine();
	if(!engine.window) return; // a check or a preview: nobody speaks
	// Only the person turns the microphone on: never a timer, a load, a reply or a peer's message
	Window* const window = engine.pressedWindow();
	if(!window) fail(s.where + ".listen", "listening starts from the person's own input");

	const SharedScope locals = s.kept();
	const auto outcome = std::make_shared<Scope>(Scope{locals.get(), locals, json::object(), {}, {}});
	const auto handler = [&](const char* key) -> std::function<void()> {
		if(!s.step.contains(key)) return nullptr;
		return s.steps.later(s.step[key], s.sender, s.event, outcome, s.where + "." + key);
	};
	engine.listening.start({into, s.step["into"].get<std::string>(), std::move(language), s.where, outcome,
	                        handler("onDone"), handler("onCancel"), handler("onError")},
	                       *window);
}

/// Runs a "listen" step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else true.
std::optional<bool> runListenStep(const Running& s) {
	if(!s.step.contains("listen")) return std::nullopt;
	const json given = s.deciding("listen");
	const std::string what = given.is_string() ? given.get<std::string>() : std::string();
	if(what != "start" && what != "stop" && what != "cancel" && what != "toggle")
		fail(s.where + ".listen", R"(expected "start", "stop", "cancel" or "toggle")");
	s.steps.checkControl(s.where); // a revision can't turn the person's microphone on
	Listening& listening = s.steps.engine().listening;
	if(what == "cancel") listening.cancel();
	else if(what == "stop" || (what == "toggle" && listening.active())) listening.stop();
	else if(listening.active()) fail(s.where + ".listen", "the microphone is on already");
	else startListening(s);
	return true;
}

} // namespace

void registerSpeechSteps(StepRegistry& registry) {
	registry.add({"speech", {{"listen", {"into", "language", "onDone", "onCancel", "onError"}, true}}, runListenStep});
}

} // namespace affresco::format
