/// @file
/// "Join a running app" (apps/ui/launcher/Join.hpp) without a network: a link that isn't one is told at once, the app
/// that comes shows and stays in step, each way of losing it is told apart, and the window's screen, in both notations
/// and every language, says so. The other computer is a home in this process (DevicePair.hpp).

#include "../../apps/ui/launcher/HostScreens.hpp"
#include "../../apps/ui/launcher/Join.hpp"
#include "DevicePair.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using host::Join;
using host::JoinState;

namespace {

/// A code of the length a link has (nothing checks it here).
constexpr const char* secret = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
/// A link as the other computer copies it.
constexpr const char* copied = "http://192.168.1.4:7000/device.html#AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
/// The app of the other computer.
constexpr const char* counter = R"json({
	"format": "affrescoui-screen", "version": 2, "state": { "count": 0 }, "persist": ["state.count"],
	"actions": { "add": [{ "set": "state.count", "to": "{{state.count + 1}}" }] },
	"root": { "type": "panel", "id": "root" }
})json";

/// Joins the app of a home in this process.
struct Joining {
	devicepair::Home home;                                       ///< The other computer.
	ManualClock clock;                                           ///< The clock of the app's window here.
	std::unique_ptr<affresco::Window> window;                    ///< The app's window here, which outlives its screen.
	devicepair::Link wires;                                      ///< The connection under way.
	std::vector<std::string> asked;                              ///< The addresses connected with.
	std::function<void(const std::string&)> ticket;              ///< Gives the connection a ticket.
	std::function<void(bool)> answer;                            ///< The answer to whether the computer is there.
	std::vector<std::pair<double, std::function<void()>>> later; ///< The tasks waiting, with their waits.
	int arrivals = 0;                                            ///< Screens that arrived.
	Join join;                                                   ///< What is tested; ends before the window.

	/// Joins nothing yet.
	/// @param app The other computer's app.
	explicit Joining(const std::string& app = counter)
	    : home(app), join(page(), [this](affresco::Screen& screen) { arrived(screen); }, {}) {}

	/// The network, faked.
	/// @return It.
	host::MirrorPage page() {
		host::MirrorPage page;
		page.silent = true;
		page.open = [this](const std::string& url, const std::string& kept,
		                   std::function<void(const std::string&)> onTicket) -> std::unique_ptr<affresco::Channel> {
			asked.push_back(kept.empty() ? url : "ticket " + kept);
			ticket = std::move(onTicket);
			wires = {};
			auto here = std::make_unique<devicepair::End>(wires.toHome);
			wires.device = here.get();
			return here;
		};
		page.probe = [this](const std::string&, std::function<void(bool)> answered) { answer = std::move(answered); };
		page.after = [this](double wait, std::function<void()> task) { later.emplace_back(wait, std::move(task)); };
		return page;
	}
	/// Shows the app that arrived.
	/// @param screen Its screen.
	void arrived(affresco::Screen& screen) {
		++arrivals;
		window = createHeadlessWindow(300, 300, clock);
		screen.build(*window);
	}
	/// Runs the tasks waiting now.
	void turn() {
		for(const auto& [wait, task] : std::exchange(later, {})) task();
	}
	/// The other computer takes the connection under way, and both say all they have to.
	void accept() {
		ticket("ticket-1");
		auto there = std::make_unique<devicepair::End>(wires.toDevice);
		wires.home = there.get();
		home.devices->add(std::move(there), "mac");
		settle();
	}
	/// Delivers what waits, both ways, until there is nothing more.
	void settle() const {
		bool more = true;
		for(int round = 0; more && round < 100; ++round) {
			more = devicepair::deliver(*wires.toHome, wires.home);
			more = devicepair::deliver(*wires.toDevice, wires.device) || more;
		}
		CHECK_FALSE(more);
	}
	/// The connection under way closes.
	/// @param reachable Whether the other computer still answers.
	void close(bool reachable) {
		wires.toHome->open = wires.toDevice->open = false;
		wires.home = nullptr;
		if(wires.device) std::exchange(wires.device, nullptr)->onClosed();
		turn();
		if(answer) std::exchange(answer, nullptr)(reachable);
	}
	/// Joins until the app shows.
	void show() {
		join.start(copied);
		accept();
		REQUIRE(arrivals == 1);
		join.opened();
		REQUIRE((join.state() == JoinState::Open));
	}
};

/// The window's screen over a Join, on a headless window.
struct Panel {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< The window, which outlives the screen.
	affresco::Screen screen;                  ///< The screen.
	int closed = 0;                           ///< How many times it was closed.

	/// Opens it.
	/// @param join What it shows.
	/// @param notation "json" or "lisp".
	/// @param language Its language.
	Panel(Join& join, const std::string& notation, const std::string& language = "en")
	    : window(createHeadlessWindow(460, 320, clock)),
	      screen(host::readHostScreen(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "shared" / "host" /
		                              ("join.screen." + notation))) {
		screen.setLocale(language);
		host::giveJoinCalls(screen, join, [this] { ++closed; });
		screen.build(*window);
		window->render();
	}
	/// Shows what the host pushes.
	/// @param join What it shows.
	void push(const Join& join) {
		screen.runAction("join.show", window->root(), json{{"view", join.status()}}.dump());
		window->render();
	}
	/// Types into the field, as the person does.
	/// @param text What.
	void type(const std::string& text) {
		window->setFocus(screen.find("joinLink"));
		for(const char character : text) window->routeChar({static_cast<char32_t>(character)});
		window->render();
	}
	/// Presses and releases a key.
	/// @param key It.
	void press(affresco::Key key) const {
		affresco::KeyEvent event;
		event.key = key;
		event.action = affresco::Action::Press;
		window->routeKey(event);
		event.action = affresco::Action::Release;
		window->routeKey(event);
		window->render();
	}
	/// The text of a label.
	/// @param id Its id.
	/// @return It.
	[[nodiscard]] std::string text(const std::string& id) {
		const auto* label = dynamic_cast<const affresco::Label*>(screen.find(id));
		REQUIRE_MESSAGE(label != nullptr, id);
		return label->text();
	}
};

} // namespace

TEST_CASE("join: what isn't a link to a running app nearby is told at once, and nothing connects") {
	Joining fake;
	CHECK((fake.join.state() == JoinState::Idle));
	const std::vector<std::pair<std::string, JoinState>> wrong{
	    {"", JoinState::Empty},
	    {"   ", JoinState::Empty},
	    {"hello", JoinState::NotALink},
	    {"https://example.com/", JoinState::NotALink},
	    {std::string("http://8.8.8.8:7000/device.html#") + secret, JoinState::NotPrivate},
	    {"http://192.168.1.4:7000/device.html", JoinState::NoCode}};
	for(const auto& [text, state] : wrong) {
		CAPTURE(text);
		fake.join.start(text);
		CHECK((fake.join.state() == state));
		CHECK(fake.join.status()["state"] != "idle");
	}
	CHECK(fake.asked.empty());
}

TEST_CASE("join: the app shows, follows its computer, and changes go both ways") {
	Joining fake;
	fake.join.start(std::string("  ") + copied + "\n");
	CHECK((fake.join.state() == JoinState::Connecting));
	CHECK(fake.asked == std::vector<std::string>{copied});
	fake.accept();
	fake.join.opened();
	CHECK((fake.join.state() == JoinState::Open));
	affresco::Screen& screen = *fake.join.mirror()->screen();
	screen.runAction("add", fake.window->root());
	fake.window->render(); // a frame sends what changed
	fake.settle();
	CHECK(fake.home.state()["count"] == 1);
	fake.home.run("add");
	fake.settle();
	CHECK(json::parse(screen.stateJson())["count"] == 2);
}

TEST_CASE("join: a used or old link, and a computer that is away, are told apart") {
	Joining fake;
	fake.join.start(copied);
	fake.close(true); // it answers, and refused the code
	CHECK((fake.join.state() == JoinState::Expired));
	fake.join.start(copied);
	fake.close(false);
	CHECK((fake.join.state() == JoinState::Away));
	REQUIRE_FALSE(fake.later.empty()); // it tries again by itself
	fake.turn();
	CHECK(fake.asked.size() == 3);
	fake.accept();
	fake.join.opened();
	CHECK((fake.join.state() == JoinState::Open));
}

TEST_CASE("join: a lost connection is tried again with the ticket, and the app stays") {
	Joining fake;
	fake.show();
	fake.close(false);
	CHECK((fake.join.state() == JoinState::Lost));
	fake.turn();
	CHECK(fake.asked.back() == "ticket ticket-1");
	fake.accept();
	CHECK((fake.join.state() == JoinState::Open));
	CHECK(fake.arrivals == 1);
}

TEST_CASE("join: an app whose computer disconnected it stays, and a new link goes on with it") {
	Joining fake;
	fake.show();
	for(int closes = 0; closes <= host::MirrorLink::mostRefusals; ++closes) { // lost once, then refused each time
		fake.close(true);
		fake.turn();
	}
	CHECK((fake.join.state() == JoinState::Ended));
	fake.join.start(copied);
	CHECK((fake.join.state() == JoinState::Connecting));
	fake.accept();
	CHECK((fake.join.state() == JoinState::Open));
	CHECK(fake.arrivals == 1); // the same window goes on
}

TEST_CASE("join: a new link that is refused leaves the app that shows, and says the link expired") {
	Joining fake;
	fake.show();
	fake.join.start(copied);
	fake.close(true);
	CHECK((fake.join.state() == JoinState::Expired));
	CHECK(fake.join.mirror()->screen() != nullptr);
}

TEST_CASE("join: neither the link nor the ticket is in what the window is told") {
	Joining fake;
	fake.show();
	const std::string told = fake.join.status().dump();
	CHECK(told == R"({"state":"open","why":""})");
}

TEST_CASE("join: the window takes a pasted link, forgets it once used, and says what is wrong, in both notations") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Joining fake;
		Panel panel(fake.join, notation);
		CHECK(panel.text("joinMessage") == "Join only an app of yours, on a network you trust.");
		panel.clock.advance(10.0);
		panel.window->render();
		CHECK(panel.window->focusedPanel() == panel.screen.find("joinLink")); // ready to paste into

		panel.type("hello");
		panel.press(affresco::Key::Enter);
		CHECK(panel.text("joinMessage").find("isn't a link to a running app") != std::string::npos);
		CHECK(fake.asked.empty());

		for(std::size_t left = std::string("hello").size(); left > 0; --left) panel.press(affresco::Key::Backspace);
		panel.type(copied);
		CHECK(panel.screen.stateJson().find(secret) != std::string::npos);
		panel.press(affresco::Key::Enter);
		CHECK(fake.asked == std::vector<std::string>{copied});
		CHECK(panel.text("joinMessage") == "Connecting\u2026");
		CHECK(panel.screen.stateJson().find(secret) == std::string::npos);
		fake.close(false);
		panel.push(fake.join);
		CHECK(panel.text("joinMessage").find("doesn't answer") != std::string::npos);

		panel.press(affresco::Key::Escape);
		CHECK(panel.closed == 1);
	}
}

TEST_CASE("join: only the person's own press joins, whatever a step, an action or a timer calls") {
	for(const std::string notation : {"json", "lisp"}) {
		CAPTURE(notation);
		Joining fake;
		Panel panel(fake.join, notation);
		panel.type(copied);
		std::string told;
		static_cast<void>(panel.screen.onError([&](const std::string& error) { told += error; }));
		// The field's own steps, run without a key
		panel.screen.runAction(notation == "json" ? "join" : "join-app", panel.window->root());
		CHECK(told.find("only the person's own click or key") != std::string::npos);
		panel.clock.advance(60'000.0);
		panel.window->render();
		CHECK(fake.asked.empty());
		CHECK((fake.join.state() == JoinState::Idle));
	}
}

TEST_CASE("join: every state has its sentence in every language, in both notations") {
	const std::vector<std::string> states{"idle", "empty",   "notALink", "notPrivate", "noCode", "connecting",
	                                      "away", "expired", "failed",   "open",       "lost",   "ended"};
	for(const std::string notation : {"json", "lisp"})
		for(const std::string language : {"en", "es", "fr"}) {
			CAPTURE(notation);
			CAPTURE(language);
			Joining fake;
			Panel panel(fake.join, notation, language);
			for(const std::string& state : states) {
				CAPTURE(state);
				panel.screen.runAction("join.show", panel.window->root(),
				                       json{{"view", {{"state", state}, {"why", "REASON"}}}}.dump());
				panel.window->render();
				const std::string text = panel.text("joinMessage");
				CHECK(text.find("join.") == std::string::npos);
				CHECK(text.size() > 5);
				CHECK((state != "failed" || text.contains("REASON")));
			}
		}
}
