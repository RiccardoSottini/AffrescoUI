/// @file
/// The player for phones (apps/ui/player), without a phone: what each app keeps and its deletion, joining with a link
/// or with what an earlier time left, on a network that is a fake, and the first screen's natives.

#include "../../apps/ui/player/src/AppData.hpp"
#include "../../apps/ui/player/src/Joining.hpp"
#include "../../apps/ui/player/src/ShelfCalls.hpp"
#include "Headless.hpp"
#include "Helpers.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using player::AppData;
using player::Joining;
using player::JoinStage;

namespace {

/// A code's link, as a computer shows it.
constexpr const char* codeLink = "http://192.168.1.4:7000/device.html#AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
constexpr const char* address = "http://192.168.1.4:7000/device.html"; ///< Its address.

/// A folder of a test's own, deleted with it.
struct TemporaryFolder {
	std::filesystem::path path; ///< Where it is.
	/// Makes it.
	/// @param name Its name.
	explicit TemporaryFolder(const std::string& name) : path(std::filesystem::temp_directory_path() / name) {
		std::filesystem::remove_all(path);
		std::filesystem::create_directories(path);
	}
	~TemporaryFolder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}
	TemporaryFolder(const TemporaryFolder&) = delete;
	TemporaryFolder& operator=(const TemporaryFolder&) = delete;
};

/// Writes a small file, with its folders.
/// @param file The file.
/// @param text What it holds.
void write(const std::filesystem::path& file, const std::string& text) {
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
}

/// A file's text.
/// @param file The file.
/// @return It.
std::string textIn(const std::filesystem::path& file) {
	std::ifstream in(file, std::ios::binary);
	return {std::istreambuf_iterator<char>(in), {}};
}

/// A connection nobody answers on.
class SilentChannel final : public affresco::Channel {
public:
	/// Drops what is sent.
	void send(std::string_view /*message*/) override {}
};

/// A network, a clock and a store that keep what is asked of them.
struct FakePhone {
	std::vector<std::pair<std::string, std::string>> asked; ///< Each connection: the address and the ticket.
	std::function<void(const std::string&)> onTicket;       ///< Gives the last one a ticket.
	std::function<void(bool)> answered;                     ///< Says whether the computer is there.
	std::vector<std::function<void()>> later;               ///< The tasks that wait.
	std::string kept;                                       ///< What the store keeps.

	/// The network.
	/// @return It.
	host::MirrorPage network() {
		host::MirrorPage page;
		page.open = [this](const std::string& url, const std::string& ticket,
		                   std::function<void(const std::string&)> given) -> std::unique_ptr<affresco::Channel> {
			asked.emplace_back(url, ticket);
			onTicket = std::move(given);
			return std::make_unique<SilentChannel>();
		};
		page.probe = [this](const std::string&, std::function<void(bool)> told) { answered = std::move(told); };
		page.after = [this](double, std::function<void()> task) { later.push_back(std::move(task)); };
		return page;
	}

	/// The store.
	/// @return It.
	player::SecretStore store() {
		return {[this] { return kept; }, [this](const std::string& text) { kept = text; }, [this] { kept.clear(); }};
	}

	/// Runs the tasks that wait, and those they leave.
	void turn() {
		while(!later.empty())
			for(const std::function<void()>& task : std::exchange(later, {})) task();
	}
};

} // namespace

TEST_CASE("player: an app's data is its own folder, found and deleted by its name alone") {
	const TemporaryFolder folder("affrescoui-player-data");
	const AppData data(folder.path / "apps");
	const std::vector<std::string> apps{"flow", "tempo"};
	CHECK(data.kept(apps).empty());
	write(data.of("tempo") / "apps" / "music-player" / "state.json", "{}");
	CHECK(data.kept(apps) == std::vector<std::string>{"tempo"});
	data.remove("tempo");
	CHECK(data.kept(apps).empty());
	CHECK(std::filesystem::exists(folder.path / "apps"));
	data.remove("flow"); // nothing there is no error
	for(const char* bad : {"", ".", "..", "../flow", "flow/x", "Flow", "a b"}) {
		CAPTURE(bad);
		CHECK_THROWS_AS(static_cast<void>(data.of(bad)), std::invalid_argument);
	}
}

TEST_CASE("player: an app keeps its data when an update puts its files elsewhere") {
	const TemporaryFolder folder("affrescoui-player-moved");
	const AppData data(folder.path / "data");
	const auto place = [&](const char* version) { return folder.path / version / "note" / "lisp"; };
	const std::string app = R"({"format": "affrescoui-app", "version": 1, "id": "note", "name": "Note",
		"entry": "index.screen.json"})";
	const std::string screen = R"({"format": "affrescoui-screen", "version": 2, "state": {"text": "new"},
		"persist": ["state.text"], "actions": {"keep": [{"set": "state.text", "to": "mine"}]},
		"root": {"children": [{"type": "label", "id": "text", "text": "{{state.text}}"}]}})";
	for(const char* version : {"one", "two"}) {
		write(place(version) / "app.json", app);
		write(place(version) / "index.screen.json", screen);
	}
	affresco::detail::ManualClock clock;
	const auto open = [&](const char* version, bool change) {
		data.moved("note", place(version));
		const auto window = affresco::detail::createHeadlessWindow(300, 200, clock); // it outlives the screen
		affresco::Screen shown = affresco::Screen::fromApp(place(version), data.of("note"));
		shown.build(*window);
		if(change) shown.runAction("keep", window->root(), "{}");
		window->render(); // what changed is written with the next update
		return json::parse(shown.stateJson()).at("text").get<std::string>();
	};
	CHECK(open("one", true) == "mine");
	std::filesystem::remove_all(folder.path / "one");
	CHECK(open("two", false) == "mine");
	CHECK(textIn(data.of("note") / "apps" / "note" / "location") ==
	      std::filesystem::weakly_canonical(place("two")).string() + "\n");
}

TEST_CASE("player: only a link to an app on the local network is connected with") {
	FakePhone phone;
	Joining joining(phone.network(), phone.store(), {});
	for(const char* text : {"", "hello", "https://example.com/#abc", "http://93.184.216.34:80/device.html#abc",
	                        "affrescoui:open?app=flow"}) {
		CAPTURE(text);
		joining.start(text);
		CHECK(joining.stage() == JoinStage::NotALink);
	}
	CHECK(phone.asked.empty());
	joining.start("  " + std::string(codeLink) + "\n");
	CHECK(joining.stage() == JoinStage::Connecting);
	REQUIRE(phone.asked.size() == 1);
	CHECK(phone.asked[0].first == codeLink);
}

TEST_CASE("player: a code that is refused, and a computer that isn't there, each say so and stop") {
	FakePhone phone;
	Joining joining(phone.network(), phone.store(), {});
	int changes = 0;
	joining.onChanged = [&] { ++changes; };
	joining.start(codeLink);
	joining.mirror()->onClosed.emit();
	phone.turn();
	std::exchange(phone.answered, nullptr)(true); // it is there: it refused the code
	phone.turn();
	CHECK(joining.stage() == JoinStage::Expired);
	CHECK(joining.mirror() == nullptr);

	joining.start(codeLink);
	joining.mirror()->onClosed.emit();
	phone.turn();
	std::exchange(phone.answered, nullptr)(false);
	phone.turn();
	CHECK(joining.stage() == JoinStage::NotFound);
	CHECK(phone.asked.size() == 2); // no app opens by itself later
	CHECK(changes > 0);
	CHECK(phone.kept.empty());
}

TEST_CASE("player: the computer joined is remembered by its ticket, never by its code") {
	FakePhone phone;
	{
		Joining joining(phone.network(), phone.store(), {});
		CHECK(joining.knownApp().empty());
		joining.again(); // nothing to connect to
		CHECK(joining.stage() == JoinStage::Expired);
		joining.start(codeLink);
		phone.onTicket("ticket-one");
		CHECK(joining.knownApp() == "AffrescoUI"); // until the app says its name
	}
	CHECK(phone.kept.find("AAAA") == std::string::npos);
	const player::KnownComputer known = player::KnownComputer::read(phone.kept);
	CHECK(known.address == address);
	CHECK(known.ticket == "ticket-one");

	Joining joining(phone.network(), phone.store(), {});
	joining.again();
	REQUIRE(phone.asked.size() == 2);
	CHECK(phone.asked[1] == std::pair<std::string, std::string>(address, "ticket-one"));
	const json view = player::shelfView(true, {"flow"}, joining);
	CHECK(view.at("joining") == "connecting");
	CHECK(view.at("again") == "AffrescoUI");
	CHECK(view.dump().find("ticket-one") == std::string::npos); // the document never has a secret
	CHECK(view.dump().find("192.168") == std::string::npos);
	joining.forget();
	CHECK(phone.kept.empty());
	CHECK(joining.stage() == JoinStage::Idle);
	CHECK(joining.knownApp().empty());
}

TEST_CASE("player: a store that holds anything else is an empty one") {
	for(const char* text : {"", "x", "[]", "{}", R"({"address": 3, "ticket": "t"})", R"({"address": "a"})"}) {
		CAPTURE(text);
		CHECK_FALSE(static_cast<bool>(player::KnownComputer::read(text)));
	}
}

TEST_CASE("player: the first screen's natives need the person's press, and name only its own apps") {
	const affresco::detail::ManualClock clock;
	const auto window = affresco::detail::createHeadlessWindow(300, 200, clock); // it outlives the screen
	affresco::Screen shelf = affresco::Screen::fromString(R"({
		"format": "affrescoui-screen", "version": 2,
		"state": {"apps": [{"id": "flow"}, {"id": 3}, "x", {"id": "tempo"}], "id": "flow", "error": "", "view": {}},
		"actions": {"aim": [{"set": "state.id", "to": "../../secret"}], "open": [{"call": "player.open", "with": {"id": "{{state.id}}"},
			"onError": [{"set": "state.error", "to": "{{error}}"}]}],
			"scan": [{"call": "player.scan", "into": "state.view", "onError": [{"set": "state.error", "to": "{{error}}"}]}]},
		"root": {"children": [{"type": "panel", "id": "open", "width": 100, "height": 100, "onClick": "open"}]}})");
	CHECK(player::shelfApps(shelf) == std::vector<std::string>{"flow", "tempo"});
	std::vector<std::string> opened;
	int scans = 0;
	player::giveShelfCalls(shelf, player::shelfApps(shelf),
	                       {.open = [&](const std::string& app) { opened.push_back(app); },
	                        .deleteData = [](const std::string&) {},
	                        .scan = [&] { ++scans; },
	                        .paste = [] {},
	                        .again = [] {},
	                        .forget = [] {},
	                        .stop = [] {},
	                        .view = [] { return json{{"scan", true}, {"kept", json::array()}}; }});
	shelf.build(*window);
	window->render();
	shelf.runAction("scan", window->root(), "{}"); // a program, a timer: not the person
	CHECK(scans == 0);
	const auto click = [&] {
		window->routeMouseMove({50.0f, 50.0f});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, {50.0f, 50.0f}});
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, {50.0f, 50.0f}});
	};
	click();
	CHECK(opened == std::vector<std::string>{"flow"});
	shelf.runAction("aim", window->root(), "{}");
	click();
	CHECK(opened.size() == 1);
}
