/// @file
/// Screen::preferLocale(): an app starts in the language of who opens it, until they choose one.

#include "ScreenImpl.hpp"
#include "ScreenFiles.hpp"
#include "Settings.hpp"
#include "affresco/core/Json.hpp"

#include <algorithm>
#include <exception>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace affresco {

namespace {

/// Whether a text is a language's tag: it may come from a browser.
/// @param text The text.
/// @return true if it is ASCII letters, digits and dashes, from 2 to 35 of them.
bool isTag(std::string_view text) {
	constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
	return text.size() >= 2 && text.size() <= 35 && text.find_first_not_of(allowed) == std::string_view::npos;
}

/// The place a text binds, when it is that and nothing else.
/// @param text "{{state.locale}}".
/// @return "state.locale"; std::nullopt for an expression, or a text around a binding.
std::optional<std::string> boundPlace(std::string_view text) {
	if(!text.starts_with("{{") || !text.ends_with("}}") || text.size() < 5) return std::nullopt;
	text = text.substr(2, text.size() - 4);
	while(text.starts_with(' ')) text.remove_prefix(1);
	while(text.ends_with(' ')) text.remove_suffix(1);
	constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.";
	const bool plain = (text.starts_with("state.") || text.starts_with("settings.")) && !text.ends_with('.') &&
	                   !text.contains("..") && text.find_first_not_of(allowed) == std::string_view::npos;
	return plain ? std::optional(std::string(text)) : std::nullopt;
}

/// The section's language for a tag: itself, or the nearest one it is a kind of.
/// @param strings The "strings" section.
/// @param tag "fr-CA".
/// @return "fr", or std::nullopt if it has none.
std::optional<std::string> offered(const json& strings, std::string tag) {
	while(!tag.empty()) {
		const auto found = strings.find(tag);
		if(found != strings.end() && found->is_object()) return tag;
		const std::size_t dash = tag.rfind('-');
		tag.resize(dash == std::string::npos ? 0 : dash);
	}
	return std::nullopt;
}

} // namespace

bool Screen::Impl::chosenBefore(const json::json_pointer& place) const {
	if(stateFile.empty()) return false;
	const std::string wanted = place.to_string();
	try {
		const std::ifstream in(stateFile);
		if(!in) return false;
		const json file = parseUntrusted(detail::readAll(*in.rdbuf()));
		if(!file.is_object()) return false;
		return std::ranges::any_of(file.items(), [&wanted](const auto& kept) {
			const std::string& key = kept.key();
			if(wanted == key) return true;
			return wanted.starts_with(key + "/") &&
			       kept.value().contains(json::json_pointer(wanted.substr(key.size())));
		});
	} catch(const std::exception&) { // json::parse_error, or DocumentError: not a state file this screen wrote
		return false;
	}
}

void Screen::Impl::startIn(const std::string& tag) {
	const json& document = repository.document();
	const auto strings = document.find("strings");
	if(strings == document.end() || !strings->is_object()) return;
	const auto chosen = strings->find("locale");
	if(chosen == strings->end() || !chosen->is_string()) return;
	const std::optional<std::string> path = boundPlace(chosen->get_ref<const std::string&>());
	const std::optional<std::string> language = offered(*strings, tag);
	if(!path || !language) return;

	json::json_pointer place;
	try {
		if(const std::optional<std::string> key = format::settingKey(*path)) {
			const json value = *language;
			format::checkSettingValue(document, *key, &value, "strings.locale");
			place = format::settingPointer(document, *path, "strings.locale").value_or(json::json_pointer());
		} else {
			std::string pointer = path->substr(std::string_view("state").size());
			std::ranges::replace(pointer, '.', '/');
			place = json::json_pointer(pointer);
			// Inside something that is kept whole, it couldn't be left out: what is kept would miss a part
			const std::string within = place.to_string();
			const auto holds = [&within](const json::json_pointer& kept) {
				return within.starts_with(kept.to_string() + "/");
			};
			if(!repository.state().contains(place) || persistedMismatch(place, *language) ||
			   std::ranges::any_of(persisted(), holds))
				return;
		}
	} catch(const DocumentError&) { // no such setting, or it doesn't take this language: the app starts in its own
		return;
	}
	if(place.empty() || chosenBefore(place)) return;
	repository.state()[place] = *language;
	languageStart = LanguageStart{.place = place, .value = *language};
	saved = persistedState();
}

void Screen::Impl::leaveOutStart(json& kept) {
	if(!languageStart) return;
	const json& state = repository.state();
	if(!state.contains(languageStart->place) || state[languageStart->place] != languageStart->value) {
		languageStart.reset(); // the person chose: whatever is there from now on is kept
		return;
	}
	const std::string start = languageStart->place.to_string();
	for(auto entry = kept.begin(); entry != kept.end();) {
		const std::string& key = entry.key();
		if(start == key) {
			entry = kept.erase(entry);
			continue;
		}
		if(start.starts_with(key + "/")) { // the settings: one that isn't there is its default
			const json::json_pointer inside(start.substr(key.size()));
			json& around = entry.value()[inside.parent_pointer()];
			if(around.is_object()) around.erase(inside.back());
		}
		++entry;
	}
}

void Screen::preferLocale(std::string_view tag) {
	if(!isTag(tag)) return;
	setLocale(std::string(tag));
	impl_->startIn(std::string(tag));
}

} // namespace affresco
