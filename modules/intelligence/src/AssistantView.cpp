/// @file
/// The natives of how much of a change the assistant shows: `assistant.view` and `assistant.saveView`
/// (registerAssistantView(), Intelligence.hpp).

#include "affresco/intelligence/Intelligence.hpp"
#include "affresco/intelligence/Settings.hpp"

#include <affresco/core/Json.hpp>

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace affresco::intelligence {

using affresco::json;

namespace {

/// What both natives answer.
/// @param settings The settings.
/// @return `{ "view": "simple" or "advanced" }`, "simple" until the person chose.
std::string viewAnswer(const Settings& settings) {
	return json{{"view", viewName(settings.view.value_or(AssistantView::Simple))}}.dump();
}

} // namespace

void registerAssistantView(affresco::Screen& screen, const std::filesystem::path& dataDir) {
	screen.onCall("assistant.view",
	              [folder = dataDir](const std::string&) { return viewAnswer(Settings::load(folder)); });
	screen.onCall("assistant.saveView", [folder = dataDir, &screen](const std::string& argumentsJson) {
		// It says what the person sees when they judge an agent's change, so neither an agent's reply nor a command,
		// a timer or a message another peer sent may choose it
		if(!screen.personPressing())
			throw std::runtime_error("only the person's own click or key chooses the assistant's view");
		const json arguments = json::parse(argumentsJson, nullptr, false);
		const json given = arguments.is_object() ? arguments.value("view", json()) : json();
		const std::optional<AssistantView> view = given.is_string() ? viewOf(given.get<std::string>()) : std::nullopt;
		if(!view) throw std::runtime_error(R"(expected "view" to be "simple" or "advanced")");
		Settings settings = Settings::load(folder);
		settings.view = view;
		settings.save(folder);
		return viewAnswer(settings);
	});
}

} // namespace affresco::intelligence
