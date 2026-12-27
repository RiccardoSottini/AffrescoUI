/// @file
/// Unit tests of the language an app starts in for who opens it (Screen::preferLocale(), ScreenLanguage.cpp): theirs,
/// until they choose one, which then always wins; and never kept as a choice of theirs.

#include "Headless.hpp"
#include "HistoryFiles.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using affresco::json;
using affresco::Screen;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::test::TemporaryFolder;

namespace {

/// An app with a greeting, a language in its state and one in its settings, both kept, in English, French and
/// Portuguese.
/// @param locale What "strings" says the language is.
/// @return Its screen.
json greeting(const std::string& locale) {
	json screen = json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"settings": {"look.language": {"type": "string", "enum": ["en", "fr"], "default": "en"}},
		"strings": {"default": "en",
			"en": {"hi": "Hello"}, "fr": {"hi": "Bonjour"}, "pt-BR": {"hi": "Oi"}},
		"stateTypes": {"locale": {"enum": ["en", "fr", "pt-BR"]}},
		"state": {"locale": "en", "own": {"language": "en", "size": 3}},
		"persist": ["state.locale", "state.own", "state.settings"],
		"actions": {"english": [{"set": "state.locale", "to": "en"}], "brazilian": [{"set": "state.locale", "to": "pt-BR"}],
			"french": [{"set": "state.locale", "to": "fr"}], "plain": [{"set": "settings.look.language", "to": "en"}],
			"bigger": [{"set": "state.own.size", "to": 4}]},
		"root": {"type": "panel", "children": [{"id": "hi", "type": "label", "text": "{{t('hi')}}"}]}
	})");
	if(locale.empty()) screen["strings"].erase("locale");
	else screen["strings"]["locale"] = locale;
	return screen;
}

/// An app opened once by somebody, in a window that isn't there.
class Opened {
public:
	/// Opens it.
	/// @param folder Where the screen is, and its data.
	/// @param screen The screen, as JSON or as a program.
	/// @param language The language of who opens it; empty: the host doesn't say.
	/// @param name The screen's file.
	Opened(const std::filesystem::path& folder, const std::string& screen, const std::string& language,
	       const std::string& name = "index.screen.json")
	    : window_(createHeadlessWindow(300, 100, clock_)), app_(write(folder, screen, name)) {
		if(!language.empty()) app_.preferLocale(language);
		app_.build(*window_);
		window_->render();
	}
	/// Runs one of its actions, as a press does.
	/// @param action Its name.
	void run(const std::string& action) {
		app_.runAction(action, window_->root());
		window_->render();
	}
	/// What the label says.
	/// @return It.
	[[nodiscard]] std::string says() {
		const auto* label = dynamic_cast<const affresco::Label*>(app_.find("hi"));
		REQUIRE(label);
		return label->text();
	}
	/// The app's state.
	/// @return It.
	[[nodiscard]] json state() const { return json::parse(app_.stateJson()); }

private:
	/// Writes the screen and opens it.
	/// @param folder Where.
	/// @param screen It.
	/// @param name Its file.
	/// @return The app.
	static Screen write(const std::filesystem::path& folder, const std::string& screen, const std::string& name) {
		std::filesystem::create_directories(folder);
		std::ofstream(folder / name) << screen;
		return Screen::fromFile(folder / name, folder / "data");
	}

	ManualClock clock_;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window_; ///< Its window; before the app, which lets go of its panels first.
	Screen app_;                               ///< The app.
};

} // namespace

TEST_CASE("language: an app starts in the language of who opens it, or the nearest it has") {
	const TemporaryFolder folder;
	const std::string screen = greeting("{{state.locale}}").dump();
	CHECK(Opened(folder.path() / "a", screen, "").says() == "Hello");
	CHECK(Opened(folder.path() / "a", screen, "fr").says() == "Bonjour");
	Opened opened(folder.path() / "a", screen, "fr-CA");
	CHECK(opened.says() == "Bonjour");
	CHECK(opened.state()["locale"] == "fr"); // what the app's own menu of languages reads
	CHECK(Opened(folder.path() / "a", screen, "pt-BR").says() == "Oi");
	CHECK(Opened(folder.path() / "a", screen, "de").says() == "Hello");
	CHECK(Opened(folder.path() / "a", screen, "pt").says() == "Hello"); // another one's Portuguese isn't theirs
}

TEST_CASE("language: the start isn't kept as a choice, and a choice always wins") {
	const TemporaryFolder folder;
	const std::string screen = greeting("{{state.locale}}").dump();
	{
		Opened first(folder.path(), screen, "fr");
		first.run("bigger"); // something else that is kept, so the state is written
		CHECK(first.says() == "Bonjour");
	}
	CHECK(Opened(folder.path(), screen, "pt-BR").says() == "Oi"); // their browser speaks another now
	CHECK(Opened(folder.path(), screen, "").state()["own"]["size"] == 4);
	{
		Opened chooses(folder.path(), screen, "fr");
		chooses.run("english");
		CHECK(chooses.says() == "Hello");
	}
	CHECK(Opened(folder.path(), screen, "fr").says() == "Hello"); // though it is what the app starts with
	{
		Opened again(folder.path(), screen, "fr");
		again.run("brazilian");
		again.run("french"); // chosen, though it is the browser's own
	}
	CHECK(Opened(folder.path(), screen, "pt-BR").says() == "Bonjour");
}

TEST_CASE("language: a setting starts the same way, and a place inside what is kept whole is left alone") {
	const TemporaryFolder folder;
	const std::string setting = greeting("{{settings.look.language}}").dump();
	{
		Opened opened(folder.path() / "a", setting, "fr");
		CHECK(opened.says() == "Bonjour");
		opened.run("bigger");
	}
	CHECK(Opened(folder.path() / "a", setting, "").says() == "Hello");
	CHECK(Opened(folder.path() / "a", setting, "pt-BR").says() == "Hello"); // not one the setting takes
	{
		Opened chooses(folder.path() / "a", setting, "fr");
		chooses.run("plain");
	}
	CHECK(Opened(folder.path() / "a", setting, "fr").says() == "Hello");

	const std::string inside = greeting("{{state.own.language}}").dump();
	{
		Opened opened(folder.path() / "b", inside, "fr");
		CHECK(opened.says() == "Hello");
		opened.run("bigger");
	}
	const Opened back(folder.path() / "b", inside, "");
	CHECK(back.state()["own"] == json{{"language", "en"}, {"size", 4}});
}

TEST_CASE("language: what isn't one plain place, or isn't a language, changes nothing") {
	const TemporaryFolder folder;
	int count = 0;
	for(const char* locale : {"{{state.locale == 'en' ? 'en' : 'fr'}}", "{{state.missing}}", "{{settings.missing}}",
	                          "en", "{{state.locale}}{{state.locale}}"}) {
		CAPTURE(locale);
		const json screen = greeting(locale);
		const Opened opened(folder.path() / std::to_string(++count), screen.dump(), "fr");
		CHECK(opened.state()["locale"] == "en");
	}
	const std::string screen = greeting("{{state.locale}}").dump();
	for(const std::string& tag : {std::string("../../fr"), std::string("fr\0x", 4), std::string(5000, 'f'),
	                              std::string("f"), std::string("locale"), std::string("default")}) {
		Opened opened(folder.path() / std::to_string(++count), screen, tag);
		CHECK(opened.says() == "Hello");
	}
	CHECK(Opened(folder.path() / "z", greeting("").dump(), "fr").says() == "Bonjour"); // as setLocale() does
}

TEST_CASE("language: a program in Lisp starts in it too") {
	const TemporaryFolder folder;
	const std::string program = R"((ns greeting)
(defstate locale en "The language.")
(defscreen main "A greeting."
  :strings {:default en :locale ~state.locale :en {:hi "Hello"} :fr {:hi "Bonjour"}}
  :persist [state.locale]
  (node#root (label#hi :width 200 :height 20 :text ~(t "hi"))))
)";
	CHECK(Opened(folder.path(), program, "", "index.screen.lisp").says() == "Hello");
	CHECK(Opened(folder.path(), program, "fr-CA", "index.screen.lisp").says() == "Bonjour");
	CHECK(Opened(folder.path(), program, "", "index.screen.lisp").says() == "Hello");
}
