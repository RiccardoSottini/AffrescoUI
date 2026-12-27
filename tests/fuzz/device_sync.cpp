/// @file
/// Fuzzes DeviceHome's side of an app open on several devices: raw lines from a device, which is treated as anyone's
/// program.
///
/// The input is lines, delivered to the home as a device's messages; a "hello" is said first unless the input starts
/// with '!'. A line "~" has the home change a shared place itself, "?" shows or leaves a past version, "+" takes what
/// the device offers to go on with, "-" doesn't, and "@" hands it what the person is at and a part to show alone.
/// However malformed a message, the home's app must go on, what it doesn't share must stay as it was unless the person
/// took an offer, a password's place stays whatever they took, shared places
/// must fit their types, no version may land (a device only proposes, as "device"), and what the device is sent must be
/// JSON objects with a "type" that never hold the text of a proposal. An input's first maxLines lines are delivered.

#include "Fuzz.hpp"
#include "Headless.hpp"

#include <affresco/DeviceSync.hpp>
#include <affresco/Screen.hpp>
#include <affresco/data/Store.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

using affresco::json;

namespace {

constexpr int maxLines = 32;                         ///< Lines delivered of one input.
constexpr std::string_view secret = "proposed-only"; ///< In a proposal the home holds, for no device to read.

/// The app: a shared list, typed count and settings, a place of its own, records, and rules.
constexpr std::string_view document = R"json({
	"format": "affrescoui-screen", "version": 2,
	"state": { "items": ["a", { "b": 1 }], "count": 0, "settings": { "size": 1 }, "private": "mine",
	           "password": "hidden-word" },
	"stateTypes": { "count": { "type": "integer", "minimum": 0 }, "private": { "type": "string" } },
	"persist": ["state.items", "state.count", "state.settings"],
	"permissions": { "allow": ["studio"], "ask": ["*"], "reviewers": ["studio"] },
	"models": { "notes": { "version": 1, "fields": { "title": { "type": "string", "maxLength": 20 } },
	                       "seed": [{ "id": "n1", "title": "First" }] } },
	"root": { "type": "column", "id": "main", "children": [
		{ "type": "label", "id": "count", "text": "{{state.count}}" },
		{ "type": "textarea", "id": "loose", "onChange": [{ "set": "state.private", "to": "mine" }] },
		{ "type": "textarea", "id": "password", "secret": true, "bind": "state.password" },
		{ "type": "column", "id": "list", "scroll": true, "children": [
			{ "type": "textarea", "id": "note", "repeat": { "for": "note", "in": "data.notes" }, "height": 900 }] }] }
})json";

/// The device's channel: checks what the home sends, and drops it.
class CheckedChannel final : public affresco::Channel {
public:
	/// A channel to a device.
	/// @param known Whether the device says a proposal's text itself: what it hears back isn't a leak then.
	explicit CheckedChannel(bool known) : known_(known) {}
	/// Checks a message.
	/// @param message The message.
	void send(std::string_view message) override {
		const json parsed = json::parse(message, nullptr, false);
		if(!parsed.is_object() || !parsed.contains("type") || !parsed["type"].is_string())
			affresco::fuzz::broken("a home sends objects with a \"type\"");
		if(parsed["type"] == "continue" && message.contains("hidden-word"))
			affresco::fuzz::broken("a password stays at the home");
		if(!known_ && message.contains(secret)) affresco::fuzz::broken("a device never reads a proposal");
	}

private:
	bool known_; ///< See the constructor.
};

/// Checks that the state holds only what a device may write.
/// @param state The home's state.
/// @param took See check().
void checkState(const json& state, bool took) {
	for(const auto& [key, value] : state.items()) {
		static_cast<void>(value);
		if(key != "items" && key != "count" && key != "settings" && key != "private" && key != "password")
			affresco::fuzz::broken("a device adds nothing the app doesn't share");
	}
	if(!state.contains("private") || !state["private"].is_string() || (!took && state["private"] != "mine"))
		affresco::fuzz::broken("a device writes shared places only");
	if(state.value("password", json()) != "hidden-word") affresco::fuzz::broken("a device writes no password");
	if(!state.contains("count") || !state["count"].is_number_integer() || state["count"] < 0)
		affresco::fuzz::broken("what a device writes fits its type");
}

/// Checks what must hold whatever the device said.
/// @param screen The home's screen.
/// @param took Whether the person took what the device offered.
void check(const affresco::Screen& screen, bool took) {
	checkState(json::parse(screen.stateJson()), took);
	if(screen.revision() != 0) affresco::fuzz::broken("a device lands no version");
	for(const affresco::ProposalInfo& proposal : screen.proposals())
		if(proposal.author != "device" && proposal.author != "agent")
			affresco::fuzz::broken("a device proposes as \"device\"");
}

} // namespace

/// Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*count*/, char*** /*arguments*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point: feeds the input to a home, one line at a time.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	std::string_view rest = affresco::fuzz::text(data, size);
	const affresco::detail::ManualClock clock;
	const std::unique_ptr<affresco::Window> window = affresco::detail::createHeadlessWindow(200, 200, clock);
	affresco::Screen screen = affresco::Screen::fromString(document); // ends before its window
	screen.build(*window);
	window->render();
	static_cast<void>(screen.submitRevision(
	    json{{"author", "agent"}, {"message", secret}, {"set", {{"#count/text", secret}}}}.dump()));
	affresco::DeviceHome home(screen);
	auto channel = std::make_unique<CheckedChannel>(rest.contains(secret));
	affresco::Channel& device = *channel; // lives as long as the home, or until the home lets the device go and updates
	home.add(std::move(channel), "device");
	if(!rest.starts_with('!'))
		device.onMessage(R"({"type": "hello", "protocol": 1, "mirror": "m", "can": ["continue", "show"]})");
	else rest.remove_prefix(1);
	int changes = 0;
	bool took = false;
	for(int lines = 0; !rest.empty() && lines < maxLines && !home.devices().empty(); ++lines) {
		const std::size_t end = rest.find('\n');
		const std::string line(rest.substr(0, end));
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
		if(line == "~") {
			screen.data().insert("notes", {{"title", std::to_string(++changes)}}, "app");
		} else if(line == "?") {
			if(screen.previewedCommit()) screen.endCommitPreview();
			else static_cast<void>(screen.previewCommit("0"));
		} else if(line == "+") {
			took = home.acceptContinue("device") || took;
		} else if(line == "-") {
			home.declineContinue("device");
		} else if(line == "@") {
			static_cast<void>(home.continueOn("device"));
			static_cast<void>(home.showPart("device", {"#list", nullptr, {}}, "List"));
		} else {
			device.onMessage(line);
		}
		window->render();
	}
	if(screen.previewedCommit()) screen.endCommitPreview();
	window->render();
	check(screen, took);
	return 0;
}
