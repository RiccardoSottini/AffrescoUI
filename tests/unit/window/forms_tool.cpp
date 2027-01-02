/// @file
/// The Toolbox's Forms tool and the form chooser: Tool::Forms offered only when a host offers it and Use again at
/// once, the chooser's options (Auto, each form with its note and sizes, Full) and the note shown under them, a look
/// at each form as the keys move, the pinned form named in the corner mark, the person's pin
/// kept in forms.json beside the lenses (written for them alone, read back untrusted), and host::Forms restoring,
/// pinning and unpinning through the Toolbox.

#include "../../../apps/ui/launcher/Forms.hpp"
#include "../../../apps/ui/launcher/Toolbox.hpp"
#include "Headless.hpp"
#include "window/Toolboxing.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Accessibility.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using affresco::Action;
using affresco::ChooseOptions;
using affresco::json;
using affresco::Key;
using affresco::Label;
using affresco::Mods;
using affresco::Panel;
using affresco::Screen;
using affresco::Tool;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

constexpr int command = affresco::detail::commandModifier; ///< Mod: Cmd on macOS, Ctrl elsewhere.

/// Presses and lets go of a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifiers.
void type(affresco::Window& window, Key key, int mods = 0) {
	window.routeKey({key, 0, Action::Press, Mods{mods}});
	window.routeKey({key, 0, Action::Release, Mods{mods}});
}

/// A folder of its own for a test's files, removed when it goes.
struct Folder {
	std::filesystem::path path; ///< The folder.

	/// Makes it, empty.
	/// @param name Its name, under the system's temporary folder.
	explicit Folder(const std::string& name)
	    : path(std::filesystem::temp_directory_path() / ("affrescoui-forms-" + name)) {
		std::filesystem::remove_all(path);
	}
	/// Removes it.
	~Folder() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}
	Folder(const Folder&) = delete;            ///< It owns the folder.
	Folder& operator=(const Folder&) = delete; ///< It owns the folder.
};

/// Writes a file.
/// @param file The file.
/// @param text What it holds.
void write(const std::filesystem::path& file, const std::string& text) {
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
}

/// The texts of the labels a panel holds, itself included, in tree order.
/// @param panel The panel.
/// @param texts Receives them.
void labelTexts(const Panel& panel, std::vector<std::string>& texts) {
	if(const auto* label = dynamic_cast<const Label*>(&panel); label && label->isVisible())
		texts.push_back(label->text());
	for(const std::unique_ptr<Panel>& child : panel.children()) labelTexts(*child, texts);
}

/// A plain screen: Forms reaches the app only through its link, so the document needs no forms.
constexpr const char* plainScreen = R"json({ "format": "affrescoui-screen", "version": 2,
	"window": { "title": "t", "width": 400, "height": 300 }, "root": { "id": "root" } })json";

/// An app the tests pin forms in: its forms, the form shown, and every form it was asked to show.
struct FakeApp {
	std::vector<host::FormEntry> forms{{"mini", "Cover, title and play"}, {"compact", ""}}; ///< Its forms.
	std::string shown = "full";                                                             ///< The form shown.
	std::vector<std::string> asked{};                                                       ///< Each form asked for.

	/// Its link, which refers to it.
	/// @return The link.
	host::Forms::Link link() {
		return {[this] { return forms; }, [this] { return shown; },
		        [this](const std::string& name) {
			        asked.push_back(name);
			        const bool known =
			            name == "auto" || name == "full" ||
			            std::ranges::any_of(forms, [&](const host::FormEntry& form) { return form.name == name; });
			        if(known) shown = name == "auto" ? "full" : name;
			        return known;
		        }};
	}
};

} // namespace

TEST_CASE("forms tool: Forms is offered only once a host offers it, and is Use again as soon as its listener ran") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	CHECK_FALSE(window->toolOffered(Tool::Forms)); // no app has forms until its host says so
	window->setToolboxOpen(true);
	window->render();
	CHECK(affresco::findByRole(*window->toolbox(), "radio", "Forms").empty());
	type(*window, Key::F, command); // not offered: Mod+F is the app's
	CHECK(window->tool() == Tool::Use);

	std::vector<Tool> told;
	window->onToolChanged.connect([&](Tool tool) {
		told.push_back(tool);
		if(tool == Tool::Forms) window->choose(ChooseOptions{{}, {{"a", "A", "", ""}, {"b", "B", "", ""}}}, {});
	});
	window->setToolOffered(Tool::Forms, true);
	window->render();
	CHECK(affresco::findByRole(*window->toolbox(), "radio", "Forms").size() == 1);
	type(*window, Key::F, command);
	CHECK(window->choosing()); // its listener opened the choice
	CHECK(window->tool() == Tool::Use);
	CHECK(told == std::vector<Tool>{Tool::Forms, Tool::Use});
	type(*window, Key::Escape);
	CHECK_FALSE(window->choosing());

	window->setToolOffered(Tool::Forms, false);
	CHECK_FALSE(window->toolOffered(Tool::Forms));
}

TEST_CASE("forms tool: the options are Auto, each form with its note, then Full, the pinned one selected") {
	const std::vector<host::FormEntry> forms =
	    host::formsOf({{"mini", "{{window.width <= 380}}", "Cover, title and play"},
		               {"compact", "", ""},
		               {"full", "", ""},
		               {"9bad", "", ""},
		               {"tile", "", ""}});
	REQUIRE(forms.size() == 3); // in the order written; "full" is the root and "9bad" no name
	CHECK(forms[0].name == "mini");
	CHECK(forms[0].note == "Cover, title and play");
	CHECK(forms[1].name == "compact");
	CHECK(forms[2].name == "tile");
	CHECK(forms[2].note.empty());
	CHECK(host::formsOf({}).empty());

	const ChooseOptions automatic = host::formsChoice(forms, "auto", "compact");
	REQUIRE(automatic.options.size() == 5);
	CHECK(automatic.selected == 0);
	CHECK(automatic.options[0].label == "Auto");
	CHECK(automatic.options[0].note == "The window's size chooses: compact now");
	CHECK(automatic.options[1].label == "mini \u00b7 \u2264 380 wide");
	CHECK(automatic.options[2].label == "compact"); // shown only when chosen: no size
	CHECK(automatic.options[1].note == "Cover, title and play");
	CHECK(automatic.options[4].label == "Full");
	CHECK(host::formsChoice(forms, "compact", "").selected == 2);
	CHECK(host::formsChoice(forms, "full", "").selected == 4);
	CHECK(host::formsChoice(forms, "gone", "").selected == 0);

	CHECK(host::formOfOption(forms, 0) == "auto");
	CHECK(host::formOfOption(forms, 1) == "mini");
	CHECK(host::formOfOption(forms, 4) == "full");
	CHECK(host::formOfOption(forms, 99) == "full");

	// A long note is cut, never inside a character
	const std::string note = std::string(host::maxFormNoteBytes - 1U, 'a') + "é";
	const std::vector<host::FormEntry> cut = host::formsOf({{"mini", "", note}});
	REQUIRE(cut.size() == 1);
	CHECK(cut[0].note == std::string(host::maxFormNoteBytes - 1U, 'a'));
}

TEST_CASE("forms tool: a form's name is an identifier of at most 64 bytes, or full; never auto") {
	CHECK(host::pinnableFormName("mini"));
	CHECK(host::pinnableFormName("_compact2"));
	CHECK(host::pinnableFormName("mini-player")); // kebab-case, as Lisp programs name them
	CHECK_FALSE(host::pinnableFormName("-mini"));
	CHECK(host::pinnableFormName("full"));
	CHECK(host::pinnableFormName(std::string(host::maxFormNameBytes, 'a')));
	CHECK_FALSE(host::pinnableFormName(std::string(host::maxFormNameBytes + 1U, 'a')));
	CHECK_FALSE(host::pinnableFormName("auto"));
	CHECK_FALSE(host::pinnableFormName(""));
	CHECK_FALSE(host::pinnableFormName("2up"));
	CHECK_FALSE(host::pinnableFormName("mini player"));
	CHECK_FALSE(host::pinnableFormName("../lenses"));
}

TEST_CASE("forms tool: the chooser shows the marked option's note under the options, else its caption") {
	const ManualClock clock;
	const std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock);
	ChooseOptions options = host::formsChoice({{"mini", "Cover, title and play"}, {"compact", ""}}, "auto", "");
	REQUIRE(window->choose(std::move(options), {}) != 0);
	const auto texts = [&] {
		window->render();
		std::vector<std::string> found;
		labelTexts(*window->chooser(), found);
		return found;
	};
	const auto has = [](const std::vector<std::string>& found, const std::string& text) {
		return std::ranges::find(found, text) != found.end();
	};
	CHECK(has(texts(), "The window's size chooses"));
	type(*window, Key::Right);
	CHECK(has(texts(), "Cover, title and play"));
	CHECK_FALSE(has(texts(), "The window's size chooses"));
	type(*window, Key::Right); // compact has no note: the caption
	CHECK(has(texts(), "Show the app in another form, for you alone: the app stays as written."));
	const std::vector<Panel*> mini = affresco::findByRole(*window->chooser(), "option", "mini");
	REQUIRE(mini.size() == 1);
	CHECK(mini.front()->accessibleDescription() == "Cover, title and play");
}

TEST_CASE(
    "forms tool: the pin is kept beside the lenses for the person alone, Auto removes it, a bad file is refused") {
	const Folder folder("pin");
	const std::filesystem::path file = host::formsFile(folder.path, "player", folder.path / "here" / "player");
	CHECK(file == Screen::appDataDirectory(folder.path, "player", folder.path / "here" / "player") / "forms.json");
	// another place with the same name: a pin of its own, never this one's
	const std::filesystem::path other = host::formsFile(folder.path, "player", folder.path / "there" / "player");
	CHECK_FALSE(other.empty());
	CHECK(other != file);
	CHECK(host::formsFile({}, "player", folder.path / "here" / "player").empty()); // no data folder: nothing kept
	CHECK(host::loadPinnedForm(file) == "auto");                                   // no file: nothing pinned

	REQUIRE(host::savePinnedForm(file, "mini"));
	CHECK_FALSE(std::filesystem::exists(file.string() + ".new"));
#ifndef _WIN32
	using std::filesystem::perms;
	CHECK((std::filesystem::status(file).permissions() & perms::all) == (perms::owner_read | perms::owner_write));
#endif
	CHECK(host::loadPinnedForm(file) == "mini");
	REQUIRE(host::savePinnedForm(file, "mini-player"));
	CHECK(host::loadPinnedForm(file) == "mini-player");
	REQUIRE(host::savePinnedForm(file, "full"));
	CHECK(host::loadPinnedForm(file) == "full");
	CHECK_FALSE(host::savePinnedForm(file, "not a name"));
	CHECK(host::loadPinnedForm(file) == "full"); // left as it was
	REQUIRE(host::savePinnedForm(file, "auto"));
	CHECK_FALSE(std::filesystem::exists(file));

	for(const std::string bad : {R"({ "pinned": "auto" })", R"({ "pinned": "../x" })", R"({ "pinned": 3 })",
	                             R"([ "mini" ])", "not json", R"({ "other": "mini" })"}) {
		write(file, bad);
		CHECK_FALSE(host::loadPinnedForm(file).has_value());
	}
	write(file, R"({ "pinned": "mini", "note": ")" + std::string(host::maxFormsFileBytes, 'x') + R"(" })");
	CHECK_FALSE(host::loadPinnedForm(file).has_value()); // too large
#ifndef _WIN32
	const std::filesystem::path elsewhere = folder.path / "elsewhere.json";
	write(elsewhere, R"({ "pinned": "mini" })");
	std::filesystem::remove(file);
	std::filesystem::create_symlink(elsewhere, file);
	CHECK_FALSE(host::loadPinnedForm(file).has_value()); // a link is never followed
#endif
}

TEST_CASE("forms tool: the Toolbox offers Forms with forms, F opens the chooser, a choice pins and is kept") {
	const Folder folder("toolbox");
	const std::filesystem::path file = folder.path / "forms.json";
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(plainScreen, {});
	affresco::Window& window = screen.createWindow(app);
	FakeApp fake;
	host::Forms forms(window, fake.link(), file);
	const host::Toolbox toolbox(screen, window, nullptr, &forms);
	CHECK(window.toolOffered(Tool::Forms));
	CHECK(forms.pinned() == "auto");
	CHECK(fake.asked.empty()); // nothing kept: nothing restored

	window.setToolboxOpen(true);
	type(window, Key::F, command);
	REQUIRE(window.choosing());
	CHECK(window.tool() == Tool::Use);
	type(window, Key::Right); // mini
	type(window, Key::Enter);
	CHECK_FALSE(window.choosing());
	CHECK(fake.asked == std::vector<std::string>{"mini", "mini"}); // a look as the key moved, then the pin
	CHECK(forms.pinned() == "mini");
	CHECK(host::loadPinnedForm(file) == "mini");

	CHECK(forms.open());       // straight to Auto: the pin goes, and so does the file
	CHECK_FALSE(forms.open()); // one at a time
	type(window, Key::Left);
	type(window, Key::Enter);
	CHECK(fake.asked == std::vector<std::string>{"mini", "mini", "auto", "auto"});
	CHECK(forms.pinned() == "auto");
	CHECK_FALSE(std::filesystem::exists(file));

	CHECK(forms.open()); // closing chooses nothing
	type(window, Key::Escape);
	CHECK(fake.asked.size() == 4); // no look: nothing to put back

	fake.forms.clear(); // the app lost its forms: the strip no longer offers the tool, and nothing opens
	window.setToolboxOpen(false);
	window.setToolboxOpen(true);
	CHECK_FALSE(window.toolOffered(Tool::Forms));
	CHECK_FALSE(forms.open());
}

TEST_CASE("forms tool: the pin comes back at open while the app has that form, and is kept when it hasn't") {
	const Folder folder("restore");
	const std::filesystem::path file = folder.path / "forms.json";
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(plainScreen, {});
	affresco::Window& window = screen.createWindow(app);
	REQUIRE(host::savePinnedForm(file, "compact"));
	{
		FakeApp fake;
		const host::Forms forms(window, fake.link(), file);
		CHECK(fake.asked == std::vector<std::string>{"compact"});
		CHECK(forms.pinned() == "compact");
		CHECK(fake.shown == "compact");
	}
	{
		FakeApp fake;
		fake.forms = {{"mini", ""}}; // compact is gone: shown by size, the file kept for when it comes back
		const host::Forms forms(window, fake.link(), file);
		CHECK(fake.asked.empty());
		CHECK(forms.pinned() == "auto");
		CHECK(host::loadPinnedForm(file) == "compact");
	}
	{
		write(file, "{ broken");
		FakeApp fake;
		const host::Forms forms(window, fake.link(), file);
		CHECK(fake.asked.empty()); // a refused file pins nothing
	}
	{
		FakeApp fake; // no file to keep it in: the chooser still pins, for this run
		host::Forms forms(window, fake.link(), {});
		REQUIRE(forms.open());
		type(window, Key::Right);
		type(window, Key::Enter);
		CHECK(forms.pinned() == "mini");
	}
}

TEST_CASE("forms tool: destroying the chooser's owner while it is open closes it, and a late answer is harmless") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(plainScreen, {});
	affresco::Window& window = screen.createWindow(app);
	FakeApp fake;
	{
		host::Forms forms(window, fake.link(), {});
		REQUIRE(forms.open());
	}
	CHECK_FALSE(window.choosing());
	type(window, Key::Enter);
	CHECK(fake.asked.empty());
}

namespace {

/// A screen with one form, "tile", beside its root.
constexpr std::string_view tiledScreen = R"json({ "format": "affrescoui-screen", "version": 2,
	"window": { "title": "t", "width": 400, "height": 300 },
	"root": { "type": "label", "id": "fullOnly", "text": "Full" },
	"forms": { "tile": { "note": "A small tile", "node": { "type": "label", "id": "tileOnly", "text": "Tile" } } }
})json";

/// Links Forms to a screen, as the host's Session does.
/// @param screen The screen.
/// @return The link.
host::Forms::Link screenLink(Screen& screen) {
	return {[&screen] { return host::formsOf(screen.forms()); }, [&screen] { return screen.form(); },
	        [&screen](const std::string& name) { return screen.setForm(name); },
	        [&screen] { return screen.pinnedForm(); },
	        [&screen](std::function<void()> changed) { screen.onFormChanged(std::move(changed)); }};
}

} // namespace

TEST_CASE("forms tool: over a screen with forms, F pins the form chosen and the screen shows it; Auto lets it go") {
	const Folder folder("screen");
	const std::filesystem::path file = folder.path / "forms.json";
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(tiledScreen, {});
	affresco::Window& window = screen.createWindow(app);
	host::Forms forms(window, screenLink(screen), file);
	const host::Toolbox toolbox(screen, window, nullptr, &forms);
	window.render();
	CHECK(screen.form() == "full");
	window.setToolboxOpen(true);
	CHECK(window.toolOffered(Tool::Forms));
	type(window, Key::F, command);
	REQUIRE(window.choosing());
	type(window, Key::Right); // tile
	type(window, Key::Enter);
	window.render();
	CHECK(screen.form() == "tile");
	CHECK(screen.find("tileOnly"));
	CHECK(host::loadPinnedForm(file) == "tile");

	REQUIRE(forms.open());
	type(window, Key::Left); // Auto
	type(window, Key::Enter);
	window.render();
	CHECK(screen.form() == "full");
	CHECK_FALSE(std::filesystem::exists(file));
}

TEST_CASE("forms tool: when the app unpins itself, the file follows, and choosing the same form again pins it") {
	const Folder folder("follow");
	const std::filesystem::path file = folder.path / "forms.json";
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(tiledScreen, {});
	affresco::Window& window = screen.createWindow(app);
	host::Forms forms(window, screenLink(screen), file);
	window.render();
	REQUIRE(forms.open());
	type(window, Key::Right); // tile
	type(window, Key::Enter);
	window.render();
	REQUIRE(screen.form() == "tile");
	REQUIRE(host::loadPinnedForm(file) == "tile");

	screen.setForm("auto"); // what the app's own {"form": "auto"} step does, without the host
	window.render();
	window.render();
	CHECK(screen.form() == "full");
	CHECK(forms.pinned() == "auto");
	CHECK_FALSE(std::filesystem::exists(file)); // the next open shows what the app left

	REQUIRE(forms.open());    // Auto is marked, as the app is unpinned
	type(window, Key::Right); // tile, the same as before: pinned again
	type(window, Key::Enter);
	window.render();
	CHECK(screen.form() == "tile");
	CHECK(forms.pinned() == "tile");
	CHECK(host::loadPinnedForm(file) == "tile");
}

TEST_CASE("forms tool: each form is named with the sizes it is shown at, those before it taken; else with none") {
	const auto range = [](std::string_view when) { return host::sizeRangeOf(when).transform(host::sizeText); };
	CHECK(range("{{window.width <= 380}}") == "\u2264 380 wide");
	CHECK(range("{{window.width < 400}}") == "\u2264 399 wide");
	CHECK(range("{{ 640 <= window.width && window.width < 900 }}") == "640\u2013899 wide");
	CHECK(range("{{window.height >= 700}}") == "\u2265 700 tall");
	CHECK(range("{{window.width > 600 && window.height <= 500}}") == "\u2265 601 wide, \u2264 500 tall");
	CHECK(range("{{window.width > 600 && window.width < 500}}") == ""); // no size fits
	CHECK(range("{{(window.width <= 640)}}") == "\u2264 640 wide");     // as the Lisp notation writes it
	CHECK(range("{{((window.width > 600) && (window.height <= 500))}}") == "\u2265 601 wide, \u2264 500 tall");
	for(const std::string_view other :
	    {"{{window.width <= 380 || state.mini}}", "{{state.mini}}", "{{window.width - computed.side > 860}}",
	     "{{window.width <= 38.5}}", "window.width <= 380", "{{}}", "{{window.depth <= 3}}",
	     "{{(window.width <= 380) || (state.mini)}}"})
		CHECK_FALSE(host::sizeRangeOf(other).has_value());

	const std::vector<host::FormEntry> forms = host::formsOf({{"mini", "{{window.width <= 380}}", ""},
	                                                          {"compact", "{{window.width <= 700}}", ""},
	                                                          {"pinnedOnly", "", ""},
	                                                          {"tall", "{{window.height >= 900}}", ""},
	                                                          {"other", "{{state.x}}", ""},
	                                                          {"after", "{{window.width <= 1200}}", ""}});
	REQUIRE(forms.size() == 6);
	CHECK(forms[0].size == "\u2264 380 wide");
	CHECK(forms[1].size == "381\u2013700 wide"); // a window up to 380 wide shows mini
	CHECK(forms[2].size.empty());                // shown only when chosen
	CHECK(forms[3].size == "\u2265 701 wide, \u2265 900 tall");
	CHECK(forms[4].size.empty()); // its "when" says more than sizes...
	CHECK(forms[5].size.empty()); // ...so no size after it is sure
}

TEST_CASE(
    "forms tool: the keys show each form for a look; Escape puts the pin back, Enter keeps it, and Mod+Alt steps") {
	const Folder folder("look");
	const std::filesystem::path file = folder.path / "forms.json";
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(tiledScreen, {});
	affresco::Window& window = screen.createWindow(app);
	host::Forms forms(window, screenLink(screen), file);
	window.render();
	const auto settle = [&window] {
		window.runDeferredTasks();
		window.render();
	};
	CHECK(window.toolMark() == nullptr); // nothing pinned: no note
	REQUIRE(forms.open());
	type(window, Key::Right); // tile, for a look
	settle();
	CHECK(screen.form() == "tile");
	CHECK(screen.find("tileOnly"));
	CHECK(window.choosing());
	CHECK(forms.pinned() == "auto"); // a look is not a pin
	CHECK_FALSE(std::filesystem::exists(file));
	type(window, Key::Escape);
	settle();
	CHECK_FALSE(window.choosing());
	CHECK(screen.form() == "full"); // put back
	CHECK(screen.pinnedForm().empty());
	CHECK(window.toolMark() == nullptr);

	REQUIRE(forms.open());
	type(window, Key::Down, command | 0x0004); // Mod+Alt+Down: the next, tile
	settle();
	CHECK(screen.form() == "tile");
	type(window, Key::Up, command | 0x0004); // and back: Auto
	settle();
	CHECK(screen.form() == "full");
	type(window, Key::Right, command | 0x0004); // tile
	settle();
	type(window, Key::Enter);
	settle();
	CHECK(screen.form() == "tile");
	CHECK(forms.pinned() == "tile");
	CHECK(host::loadPinnedForm(file) == "tile");
	REQUIRE(window.toolMark() != nullptr); // the corner mark names the pin
	CHECK(window.toolMark()->accessibleLabel().starts_with("Pinned form: tile. "));

	REQUIRE(forms.open());
	type(window, Key::Up, 0x0004); // Alt alone steps nothing
	settle();
	CHECK(screen.form() == "tile");
	type(window, Key::Left); // Auto, for a look, then Escape: tile stays pinned
	settle();
	CHECK(screen.form() == "full");
	type(window, Key::Escape);
	settle();
	CHECK(screen.form() == "tile");
	CHECK(host::loadPinnedForm(file) == "tile");
}

TEST_CASE("forms tool: the corner mark's note names the form pinned, Full by name, and none for Auto") {
	CHECK(host::pinnedFormNote("mini") == "Pinned form: mini");
	CHECK(host::pinnedFormNote("full") == "Pinned form: Full");
	CHECK(host::pinnedFormNote("auto").empty());
}

TEST_CASE("forms tool: Escape after a look at a form without the focused part gives the focus back") {
	affresco::Application app({nullptr, true});
	Screen screen = Screen::fromString(R"json({ "format": "affrescoui-screen", "version": 2,
		"window": { "title": "t", "width": 400, "height": 300 },
		"root": { "type": "column", "id": "fullOnly", "children": [ { "type": "toggle", "id": "go", "text": "Go" } ] },
		"forms": { "tile": { "node": { "type": "label", "id": "tileOnly", "text": "Tile" } },
		           "mini": { "node": { "type": "label", "id": "miniOnly", "text": "Mini" } } }
	})json",
	                                   {});
	affresco::Window& window = screen.createWindow(app);
	host::Forms forms(window, screenLink(screen), {});
	const auto settle = [&window] {
		window.runDeferredTasks();
		window.render();
	};
	settle();
	REQUIRE(screen.find("go"));
	window.setFocus(screen.find("go"));
	REQUIRE(forms.open());
	type(window, Key::Right); // a look at the first form, which hasn't the toggle
	settle();
	REQUIRE(screen.find("tileOnly"));
	type(window, Key::Right); // and at the next
	settle();
	type(window, Key::Escape);
	settle();
	CHECK(screen.form() == "full");
	REQUIRE(window.focusedPanel() != nullptr);
	CHECK(window.focusedPanel()->id() == "go");
}
