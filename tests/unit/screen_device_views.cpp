/// @file
/// Going on at another device with what the person is in the middle of, and a device that shows one part of the app
/// alone (DeviceSync.hpp): both ways, what stays behind (a password, what a rule keeps), and what a device that means
/// harm can't do with them.

#include "DevicePair.hpp"

#include <affresco/format/Rules.hpp>

using affresco::json;
using affresco::Panel;
using affresco::TextArea;
using affresco::format::PortalSpec;
/// What asking something of a device comes to.
using DeviceAnswer = affresco::DeviceAnswer;
using namespace devicepair;

namespace {

/// An app with a shared list, and what each device keeps for itself: an open section, a draft, a sign-in form.
/// @param more What to add to it.
/// @return The app.
std::string mail(const json& more = json::object()) {
	json document = json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "songs": [{ "id": "a", "name": "A" }, { "id": "b", "name": "B" }], "count": 0,
		           "section": "inbox", "open": { "deep": { "more": true } }, "draft": "",
		           "form": { "user": "", "password": "" }, "copied": "", "heard": "", "player": true },
		"stateTypes": { "section": { "type": "string", "maxLength": 20 } },
		"persist": ["state.songs", "state.count"],
		"actions": {
			"section": [{ "set": "state.section", "to": "{{event.to}}" }],
			"player": [{ "set": "state.player", "to": "{{event.to}}" }],
			"drop": [{ "set": "state.songs", "to": [] }],
			"copy": [{ "set": "state.copied", "to": "{{state.form.password}}" }]
		},
		"root": { "type": "column", "id": "main", "children": [
			{ "type": "textarea", "id": "draft", "bind": "state.draft", "height": 20 },
			{ "type": "textarea", "id": "loose", "height": 20, "onChange": [{ "set": "state.heard", "to": "{{event.value}}" }] },
			{ "type": "textarea", "id": "short", "height": 20, "maxLength": 3 },
			{ "type": "textarea", "id": "password", "bind": "state.form.password", "secret": true, "height": 20 },
			{ "type": "textarea", "id": "pin", "secret": true, "height": 20 },
			{ "type": "column", "id": "list", "height": 50, "scroll": true, "children": [
				{ "type": "column", "id": "song", "repeat": { "for": "song", "in": "state.songs" }, "height": 60,
					"children": [{ "type": "textarea", "id": "note", "height": 20 }] } ] },
			{ "when": "{{state.player}}", "type": "column", "id": "player", "height": 30, "children": [
				{ "type": "label", "id": "count", "text": "{{state.count}}" }] }
		] }
	})json");
	document.merge_patch(more);
	return document.dump();
}

/// A panel of an app by its id.
/// @param app The app.
/// @param id The id.
/// @return It.
template <typename PanelType = Panel> PanelType& at(const auto& app, const char* id) {
	auto* const found = dynamic_cast<PanelType*>(app.window->root().findById(id));
	REQUIRE_MESSAGE(found != nullptr, id);
	return *found;
}

/// Types in a field, as the person.
/// @param app The app.
/// @param id The field.
/// @param text The text.
void type(auto& app, const char* id, const char* text) {
	app.window->setFocus(&at(app, id));
	static_cast<void>(at<TextArea>(app, id).insertText(text));
	app.window->render();
}

/// The latest message of a kind a wire carried.
/// @param wire The wire.
/// @param type The kind.
/// @return It.
json latest(const Wire& wire, std::string_view type) {
	json found;
	for(const json& message : wire.all)
		if(message.value("type", std::string()) == type) found = message;
	REQUIRE(found.is_object());
	return found;
}

/// Delivers everything, then lets what goes on finish: the focus and the lists come after the state.
/// @param home The home.
/// @param devices Its devices.
template <typename... Devices> void settleViews(Home& home, Devices&... devices) {
	settle(home, devices...);
	home.wait(1);
	(devices.wait(1), ...);
	settle(home, devices...);
}

/// A device's message sent as it is.
/// @param device The device.
/// @param message The message.
void sendRaw(Device& device, const json& message) { device.link.home->onMessage(message.dump()); }

} // namespace

TEST_CASE("devices, go on: what the person is in the middle of goes to a device") {
	Home home(mail());
	Device device(home);
	settle(home, device);
	home.run("section", {{"to", "archive"}});
	type(home, "draft", "Dear Ann");
	at(home, "list").scrollBy({0.0f, 40.0f});
	home.window->render();
	CHECK(device.state()["section"] == "inbox");

	CHECK(home.devices->continueOn("phone") == DeviceAnswer::Sent);
	settleViews(home, device);
	CHECK(device.state()["section"] == "archive");
	CHECK(device.state()["draft"] == "Dear Ann");
	CHECK(device.window->focusedPanel() == &at(device, "draft"));
	CHECK(at<TextArea>(device, "draft").text() == "Dear Ann");
	CHECK(at(device, "list").scrollOffset().y == at(home, "list").scrollOffset().y);
	CHECK(at(home, "list").scrollOffset().y > 0.0f);
	CHECK(countOf(*device.link.toHome, "write") == 0); // its own places: nothing is sent back

	// A field nothing is bound to, in a row found by its item
	home.run("section", {{"to", "inbox"}});
	Panel& note = *at(home, "list").children()[1]->children()[0];
	home.window->setFocus(&note);
	static_cast<void>(dynamic_cast<TextArea&>(note).insertText("Loud"));
	CHECK(home.devices->continueOn("phone") == DeviceAnswer::Sent);
	settleViews(home, device);
	Panel& there = *at(device, "list").children()[1]->children()[0];
	CHECK(device.window->focusedPanel() == &there);
	CHECK(dynamic_cast<TextArea&>(there).text() == "Loud");
	CHECK(home.devices->continueOn("nobody") == DeviceAnswer::NotConnected);
}

TEST_CASE("devices, go on: what a device offers waits for the person at the home") {
	Home home(mail());
	Device device(home);
	settle(home, device);
	std::vector<std::string> seen;
	home.devices->onView.connect([&seen](const std::string& id) { seen.push_back(id); });
	device.run("section", {{"to", "sent"}});
	type(device, "loose", "Half a\nsentence");
	CHECK(device.mirror->offerContinue());
	settleViews(home, device);
	CHECK(home.state()["section"] == "inbox");
	CHECK(home.window->focusedPanel() == nullptr);
	CHECK(seen == std::vector<std::string>{"phone"});
	REQUIRE(home.devices->view("phone").offer);
	CHECK(home.devices->view("phone").offer->text.starts_with("Half a"));
	CHECK(home.devices->view("phone").offer->places > 0);

	SUBCASE("no") {
		home.devices->declineContinue("phone");
		CHECK_FALSE(home.devices->view("phone").offer);
		CHECK_FALSE(home.devices->acceptContinue("phone"));
		settleViews(home, device);
		CHECK(home.state()["section"] == "inbox");
	}
	SUBCASE("yes") {
		CHECK(home.devices->acceptContinue("phone"));
		CHECK_FALSE(home.devices->view("phone").offer);
		settleViews(home, device);
		CHECK(home.state()["section"] == "sent");
		CHECK(home.window->focusedPanel() == &at(home, "loose"));
		CHECK(at<TextArea>(home, "loose").text() == at<TextArea>(device, "loose").text());
	}
	SUBCASE("a device that goes takes its offer with it") {
		device.cut(home);
		CHECK_FALSE(home.devices->view("phone").offer);
		CHECK_FALSE(home.devices->acceptContinue("phone"));
	}
}

TEST_CASE("devices, go on: a password never goes, wherever it was copied") {
	Home home(mail());
	Device device(home);
	settle(home, device);
	const auto go = [&] {
		SUBCASE("to a device") {
			CHECK(home.devices->continueOn("phone") == DeviceAnswer::Sent);
			return latest(*device.link.toDevice, "continue");
		}
		SUBCASE("to the home") {
			CHECK(device.mirror->offerContinue());
			return latest(*device.link.toHome, "continue");
		}
		return json();
	};
	for(auto* const app : {home.window.get(), device.window.get()}) {
		auto& pin = dynamic_cast<TextArea&>(*app->root().findById("pin"));
		static_cast<void>(pin.insertText("pin-4711"));
		auto& password = dynamic_cast<TextArea&>(*app->root().findById("password"));
		app->setFocus(&password);
		static_cast<void>(password.insertText("hunter2-secret"));
	}
	home.run("copy");
	device.run("copy");
	CHECK(home.state()["copied"] == "hunter2-secret");
	const json message = go();
	if(message.is_null()) return; // between the two
	CHECK(message["focus"]["id"] == "#password");
	CHECK_FALSE(message.dump().contains("hunter2"));
	CHECK_FALSE(message.dump().contains("4711"));
	CHECK(message.dump().contains("/form/user")); // the rest of the form goes
	settleViews(home, device);
	CHECK(countOf(*device.link.toHome, "again") == 0);
}

TEST_CASE("devices, go on: a text from a device is a device's words, in a field no state holds too") {
	Home home(mail(json::parse(R"json({
		"actions": { "go": [{ "run": "{{state.heard}}" }] },
		"root": { "children": [
			{ "type": "textarea", "id": "loose", "height": 20, "onChange": [{ "set": "state.heard", "to": "{{event.value}}" }] }
		] }
	})json")));
	Device device(home);
	settle(home, device);
	type(device, "loose", "dr");
	CHECK(device.mirror->offerContinue());
	settleViews(home, device);
	REQUIRE(home.devices->acceptContinue("phone"));
	settleViews(home, device);
	REQUIRE(at<TextArea>(home, "loose").text() == "dr");
	type(home, "loose", "op"); // the person's own characters after a device's: the whole is a device's still
	CHECK(home.state()["heard"] == "drop");
	std::vector<std::string> errors;
	home.screen.onError([&errors](const std::string& error) { errors.push_back(error); });
	home.run("go");
	REQUIRE(errors.size() == 1);
	CHECK(errors.front().contains("another device wrote this"));
	CHECK(home.state()["songs"].size() == 2);
	for(int i = 0; i < 4; ++i)
		for(const auto action : {affresco::Action::Press, affresco::Action::Release})
			home.window->routeKey({affresco::Key::Backspace, 0, action, {}});
	CHECK(home.state()["heard"] == "");
	type(home, "loose", "drop"); // all their own now
	home.run("go");
	CHECK(home.state()["songs"].empty());
}

TEST_CASE("devices, go on: rules hold both ways, and what doesn't fit is left out") {
	Home home(mail(json::parse(R"json({
		"permissions": { "data": [ { "author": "device", "never": ["/state/heard"], "write": ["/state/section", "/state/draft", "/state/form", "/state/open", "/state/songs", "/state/count"] } ] }
	})json")));
	INFO(json(home.gone).dump());
	Device device(home);
	settle(home, device);
	REQUIRE(device.mirror->screen() != nullptr);
	CHECK(home.devices->continueOn("phone") == DeviceAnswer::Sent); // with nothing focused
	CHECK(latest(*device.link.toDevice, "continue")["focus"] == nullptr);
	type(home, "loose", "for the home alone");
	CHECK(home.devices->continueOn("phone") == DeviceAnswer::Sent);
	const json told = latest(*device.link.toDevice, "continue");
	CHECK_FALSE(told.dump().contains("for the home alone"));
	settleViews(home, device);

	sendRaw(device, {{"type", "continue"},
	                 {"state", json::parse(R"([["/copied", "x"], ["/section", "sent"], ["/songs", []], ["/count", 9],
	                     ["/heard", "y"], ["/nowhere", 1], ["/form/password", "z"], ["/open/deep/more", false]])")},
	                 {"focus", {{"id", "#gone"}, {"text", "x"}}},
	                 {"scroll", json::parse(R"([["#gone", 1, 2], ["#list", "x", 2], ["#list", 0, 1e30]])")}});
	REQUIRE(home.devices->acceptContinue("phone"));
	home.wait(1);
	const json state = home.state();
	CHECK(state["section"] == "sent");
	CHECK(state["copied"] == "");
	CHECK(state["heard"] == "for the home alone");
	CHECK(state["songs"].size() == 2);
	CHECK(state["count"] == 0);
	CHECK_FALSE(state.contains("nowhere"));
	CHECK(state["form"]["password"] == "");
	CHECK(home.window->focusedPanel() == &at(home, "loose")); // where it was
	CHECK(home.gone.empty());

	sendRaw(device,
	        {{"type", "continue"},
	         {"state", json::array({json::array({"/section", std::string(30, 'x')}), json::array({"/draft", "kept"})})},
	         {"focus", {{"id", "#short"}, {"text", "too long"}}},
	         {"scroll", json::array()}});
	REQUIRE(home.devices->acceptContinue("phone"));
	home.wait(1);
	CHECK(home.state()["section"] == "sent"); // a text its type doesn't take
	CHECK(home.state()["draft"] == "kept");
	CHECK(home.window->focusedPanel() == &at(home, "short"));
	CHECK(at<TextArea>(home, "short").text().empty()); // longer than the field takes

	sendRaw(device, {{"type", "continue"},
	                 {"state", json::array()},
	                 {"focus", {{"id", "#pin"}, {"text", "guess"}}},
	                 {"scroll", json::array()}});
	REQUIRE(home.devices->acceptContinue("phone"));
	home.wait(1);
	CHECK(at<TextArea>(home, "pin").text().empty()); // nobody types a password from elsewhere
}

TEST_CASE("devices, go on: a malformed offer lets the device go, and too many are not heard") {
	const std::vector<json> bad{
	    {{"type", "continue"}, {"scroll", json::array()}},
	    {{"type", "continue"}, {"state", json::array({json::array({"section", 1})})}, {"scroll", json::array()}},
	    {{"type", "continue"}, {"state", json::array()}, {"scroll", json::array()}, {"focus", 7}},
	    {{"type", "continue"}, {"state", json::array()}, {"scroll", json(std::vector<int>(1000, 1))}},
	    {{"type", "continue"}, {"state", json::array()}},
	    {{"type", "continue"}, {"state", std::string(3U << 20U, 'x')}},
	};
	for(const json& message : bad) {
		Home home(mail());
		Device device(home);
		settle(home, device);
		sendRaw(device, message);
		CHECK(home.gone == std::vector<std::string>{"phone"});
		CHECK_FALSE(home.devices->view("phone").offer);
	}
	Home home(mail());
	Device device(home);
	settle(home, device);
	int heard = 0;
	home.devices->onView.connect([&heard](const std::string&) { ++heard; });
	for(int i = 0; i < 50; ++i)
		sendRaw(device, {{"type", "continue"}, {"state", json::array()}, {"scroll", json::array()}});
	CHECK(heard >= 10);
	CHECK(heard < 15);
	CHECK(home.gone.empty());
}

TEST_CASE("devices, part: a device shows a part alone, live, and can go back") {
	Home home(mail());
	Device device(home);
	Device other(home, "tablet");
	settle(home, device, other);
	int changes = 0;
	device.mirror->onPart.connect([&changes] { ++changes; });
	CHECK(home.devices->showPart("phone", {"#player", nullptr, {}}, "Play\ner") == DeviceAnswer::Sent);
	settleViews(home, device, other);
	CHECK(device.mirror->part() == "Play er");
	CHECK(home.devices->view("phone").part == "Play er");
	CHECK(device.window->alone() == &at(device, "player"));
	CHECK(at(device, "player").frame() == affresco::Rect{0.0f, 0.0f, 200.0f, 400.0f});
	CHECK(changes == 1);
	CHECK_FALSE(home.devices->view("tablet").part); // the other device goes on as it was
	CHECK(other.window->alone() == nullptr);

	SUBCASE("back, by the person at the device") {
		device.mirror->leavePart();
		settleViews(home, device, other);
		CHECK(device.window->alone() == nullptr);
		CHECK_FALSE(home.devices->view("phone").part);
	}
	SUBCASE("back, by the person at the home") {
		home.devices->showWhole("phone");
		settleViews(home, device, other);
		CHECK(device.window->alone() == nullptr);
		CHECK_FALSE(device.mirror->part());
	}
	SUBCASE("the part goes from the app") {
		device.run("player", {{"to", false}});
		device.wait(1);
		settleViews(home, device, other);
		CHECK(device.window->alone() == nullptr);
		CHECK_FALSE(device.mirror->part());
		CHECK_FALSE(home.devices->view("phone").part);
		REQUIRE(device.notices.size() == 1);
		CHECK(device.notices.front().contains("isn't there any more"));
	}
	SUBCASE("the link breaks: it goes on where it was") {
		device.cut(home);
		CHECK_FALSE(home.devices->view("phone").part);
		CHECK(device.window->alone() == &at(device, "player"));
		device.mirror->reconnect(device.join(home));
		settleViews(home, device, other);
		CHECK(home.devices->view("phone").part == "Play er");
		CHECK(device.window->alone() == &at(device, "player"));
	}
	SUBCASE("left while the link was down") {
		device.cut(home);
		device.mirror->leavePart();
		device.mirror->reconnect(device.join(home));
		settleViews(home, device, other);
		CHECK_FALSE(home.devices->view("phone").part);
		CHECK_FALSE(device.mirror->part());
	}
	SUBCASE("a device opened again shows its part again") {
		device.cut(home);
		Device again(home);
		settleViews(home, again, other);
		CHECK(again.mirror->part() == "Play er");
		CHECK(again.window->alone() == &at(again, "player"));
	}
	SUBCASE("the home begins again: it knows of no part, and the device shows the whole app") {
		device.cut(home);
		Home restarted(mail());
		device.mirror->reconnect(device.join(restarted));
		settleViews(restarted, device);
		CHECK_FALSE(restarted.devices->view("phone").part);
		CHECK_FALSE(device.mirror->part());
		CHECK(device.window->alone() == nullptr);
	}
}

TEST_CASE("devices, part: a row is shown until its item goes") {
	Home home(mail());
	Device device(home);
	settle(home, device);
	CHECK(home.devices->showPart("phone", {"#song", "b", {}}, "B") == DeviceAnswer::Sent);
	settleViews(home, device);
	REQUIRE(device.window->alone() != nullptr);
	CHECK(device.window->alone() == at(device, "list").children()[1].get());
	home.run("drop");
	settleViews(home, device);
	CHECK(device.window->alone() == nullptr);
	CHECK_FALSE(home.devices->view("phone").part);
	CHECK(device.notices.size() == 1);
}

TEST_CASE("devices, part: the form that has the part is shown, and the one before comes back") {
	Home home(mail(json::parse(R"json({
		"forms": { "small": { "when": "window.width < 300", "node": { "type": "column", "id": "tiny", "children": [
			{ "type": "label", "id": "hello", "text": "Hello" } ] } } }
	})json")));
	Device device(home);
	settle(home, device);
	CHECK(device.screen().form() == "small");
	CHECK(home.devices->showPart("phone", {"#player", nullptr, {}}, "Player") == DeviceAnswer::Sent);
	settleViews(home, device);
	CHECK(device.screen().form() == "full");
	CHECK(device.window->alone() == &at(device, "player"));
	device.mirror->leavePart();
	settleViews(home, device);
	CHECK(device.screen().form() == "small");
	CHECK(device.screen().pinnedForm().empty());
	// A part of a form the home's window doesn't show
	CHECK(home.devices->showPart("phone", {"#hello", nullptr, {}}, "Hello") == DeviceAnswer::Sent);
	settleViews(home, device);
	CHECK(device.window->alone() == &at(device, "hello"));
}

TEST_CASE("devices, part: what isn't there, or a rule keeps from devices, isn't shown") {
	Home home(mail(json::parse(R"json({
		"permissions": { "data": [ { "author": "device", "never": ["/root/children/6/children"] } ] }
	})json")));
	CHECK(home.devices->showPart("phone", {"#player", nullptr, {}}, "Player") == DeviceAnswer::NotConnected);
	Device device(home);
	settle(home, device);
	INFO(device.why());
	CHECK(home.devices->showPart("phone", {"#nowhere", nullptr, {}}, "x") == DeviceAnswer::Missing);
	CHECK(home.devices->showPart("phone", {"{{state.form}}", nullptr, {}}, "x") == DeviceAnswer::Missing);
	CHECK(home.devices->showPart("phone", {std::string(9000, '#'), nullptr, {}}, "x") == DeviceAnswer::Missing);
	CHECK(home.devices->showPart("phone", {"#count", nullptr, {}}, "x") == DeviceAnswer::Hidden);
	CHECK(home.devices->showPart("phone", {"#draft", nullptr, {}}, "Draft") == DeviceAnswer::Sent);
}

TEST_CASE("devices: a home whose devices only use the app takes no change of it, and passes on no request") {
	Home home(mail());
	home.devices->setUseOnly(true);
	std::vector<std::string> seen;
	home.devices->onView.connect([&seen](const std::string& id) { seen.push_back(id); });
	Device device(home);
	settle(home, device);
	CHECK(seen == std::vector<std::string>{"phone"}); // from here on it can be handed something
	const std::string before = home.screen.documentJson();
	sendRaw(device,
	        {{"type", "change"},
	         {"n", 1},
	         {"head", latest(*device.link.toDevice, "snapshot")["head"]},
	         {"revision", {{"message", "x"}, {"patch", json::array({{{"op", "remove"}, {"path", "/root"}}})}}}});
	sendRaw(device, {{"type", "ask"}, {"id", "q1"}, {"text", "Change it"}});
	settle(home, device);
	CHECK(latest(*device.link.toDevice, "proposal")["status"] == "rejected");
	CHECK(latest(*device.link.toDevice, "reply")["error"] == "nobody answers requests here");
	CHECK(home.screen.documentJson() == before);
	CHECK(home.gone.empty());
	device.run("section", {{"to", "sent"}});
	device.run("drop"); // its use goes on
	settle(home, device);
	CHECK(home.state()["songs"].empty());
}

TEST_CASE("devices: an end of an older version is asked nothing it doesn't know") {
	Home home(mail());
	Device device(home);
	json hello = json::parse(device.link.toHome->waiting.front());
	hello.erase("can");
	device.link.toHome->waiting.front() = hello.dump();
	settle(home, device);
	CHECK(home.devices->continueOn("phone") == DeviceAnswer::Unsupported);
	CHECK(home.devices->showPart("phone", {"#player", nullptr, {}}, "Player") == DeviceAnswer::Unsupported);

	Device second(home, "second");
	deliver(*second.link.toHome, second.link.home);
	json snapshot = json::parse(second.link.toDevice->waiting.front());
	REQUIRE(snapshot["type"] == "snapshot");
	snapshot.erase("can");
	second.link.toDevice->waiting.front() = snapshot.dump();
	settle(home, second);
	REQUIRE(second.mirror->screen() != nullptr);
	CHECK_FALSE(second.mirror->offerContinue());
}

TEST_CASE("devices, go on: two devices offer at once, and a link that breaks takes only what was on it") {
	Home home(mail());
	Device phone(home);
	Device tablet(home, "tablet");
	settle(home, phone, tablet);
	phone.run("section", {{"to", "phone's"}});
	tablet.run("section", {{"to", "tablet's"}});
	type(tablet, "draft", "From the tablet");
	CHECK(phone.mirror->offerContinue());
	CHECK(tablet.mirror->offerContinue());
	SUBCASE("each is answered on its own") {
		settleViews(home, phone, tablet);
		CHECK(home.devices->view("phone").offer);
		CHECK(home.devices->view("tablet").offer);
		CHECK(home.devices->acceptContinue("tablet"));
		settleViews(home, phone, tablet);
		CHECK(home.state()["section"] == "tablet's");
		CHECK(home.state()["draft"] == "From the tablet");
		CHECK(phone.state()["section"] == "phone's"); // what one was at isn't another's
		CHECK(home.devices->view("phone").offer);
		CHECK(home.devices->acceptContinue("phone"));
		CHECK(home.state()["section"] == "phone's");
	}
	SUBCASE("lost on its way: made again when the person asks again") {
		phone.cut(home);
		settleViews(home, tablet);
		CHECK_FALSE(home.devices->view("phone").offer);
		CHECK(home.devices->view("tablet").offer);
		CHECK_FALSE(phone.mirror->offerContinue()); // nobody to tell
		phone.mirror->reconnect(phone.join(home));
		settleViews(home, phone, tablet);
		CHECK_FALSE(home.devices->view("phone").offer);
		CHECK(phone.state()["section"] == "phone's");
		CHECK(phone.mirror->offerContinue());
		settleViews(home, phone, tablet);
		CHECK(home.devices->view("phone").offer);
	}
	SUBCASE("half of it came") {
		phone.link.toHome->waiting.clear();
		sendRaw(phone, {{"type", "part"}, {"last", false}, {"text", R"({"type":"continue","state":[["/section",)"}});
		phone.cut(home);
		phone.mirror->reconnect(phone.join(home));
		settleViews(home, phone, tablet);
		CHECK(home.gone.empty()); // nothing it said was wrong
		CHECK_FALSE(home.devices->view("phone").offer);
		CHECK(home.state()["section"] == "inbox");
		CHECK(phone.mirror->offerContinue());
		settleViews(home, phone, tablet);
		CHECK(home.devices->view("phone").offer);
	}
	SUBCASE("handed to a device that goes before it arrives") {
		CHECK(home.devices->continueOn("tablet") == DeviceAnswer::Sent);
		tablet.cut(home, "tablet");
		CHECK(home.devices->continueOn("tablet") == DeviceAnswer::NotConnected);
		tablet.mirror->reconnect(tablet.join(home, "tablet"));
		settleViews(home, phone, tablet);
		CHECK(tablet.state()["section"] == "tablet's");
	}
}

TEST_CASE("a visitor's screen: the steps that decide on the app fail, and the rest runs") {
	Home home(mail(json::parse(R"json({
		"state": { "why": "" },
		"actions": {
			"undo": [{ "undo": "main", "onError": [{ "set": "state.why", "to": "{{error}}" }] },
			         { "set": "state.section", "to": "after" }],
			"accept": [{ "accept": "1", "onError": [{ "set": "state.why", "to": "{{error}}" }] }]
		}
	})json")));
	const std::string before = home.screen.documentJson();
	home.screen.allowReview(false);
	SUBCASE("undo") {
		home.run("undo");
		CHECK(home.state()["section"] == "after"); // the steps after it go on, as on a device
	}
	SUBCASE("accept") { home.run("accept"); }
	CHECK(home.state()["why"]["code"] == "notAllowed");
	CHECK(home.screen.documentJson() == before);
	home.run("drop");
	CHECK(home.state()["songs"].empty());
}
