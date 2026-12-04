/// @file
/// @brief A terminal's sessions on a pty that records what it is sent: the person's own keys reach the program, keys
/// a step or a binding presses don't; the pty learns the screen's size when it opens; a closed session's lines not run
/// yet are dropped; a view past the most terminals attaches once one closes; and its `scrollback` is always a count.

#include "Headless.hpp"
#include "TerminalView.hpp"
#include "TypeRegistry.hpp"

#include <affresco/core/Executor.hpp>
#include <affresco/core/Services.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;
using affresco::services::Call;

/// @brief Services of one pty that records what it is sent: each "open" gets a new session at once.
class RecordingPty final : public affresco::services::Services {
public:
	std::map<std::uint64_t, std::string> written = {}; ///< What each session was sent.
	std::vector<json> resizes = {};                    ///< Each resize's arguments.
	std::vector<std::shared_ptr<Call>> opened = {};    ///< Each open's call, kept as a pty keeps it.

	/// @brief Loads nothing: its one pty is fixed. @return No refusals.
	std::vector<std::string> load(const json& /*section*/) override { return {}; }
	/// @brief No method spec: nullptr for every name.
	[[nodiscard]] const affresco::services::MethodSpec* method(std::string_view /*service*/,
	                                                           std::string_view /*method*/) const override {
		return nullptr;
	}
	/// @brief Records a call: "open" gets a new session, "write" the session's text, "resize" its arguments.
	/// @param method The method's name. @param call The call. @return std::nullopt: every call starts.
	std::optional<std::string> invoke(std::string_view /*service*/, std::string_view method,
	                                  std::shared_ptr<Call> call) override {
		if(method == "open") {
			call->event({{"session", std::uint64_t{100} + opened.size()}});
			opened.push_back(std::move(call));
		} else if(method == "write") {
			written[call->arguments()["session"].get<std::uint64_t>()] += call->arguments()["data"].get<std::string>();
		} else if(method == "resize") {
			resizes.push_back(call->arguments());
		}
		return std::nullopt;
	}
	/// @brief Starts no subscription: there are no streams. @return Always an error.
	std::optional<std::string> subscribe(std::string_view /*service*/, std::string_view /*stream*/,
	                                     std::shared_ptr<Call> /*call*/) override {
		return "no streams";
	}
	/// @brief No service's state: an empty object.
	[[nodiscard]] json status() const override { return json::object(); }
	/// @brief Ignores the callback: no state ever changes.
	void onStatus(std::function<void()> /*callback*/) override {}
	/// @brief Ignores the handler: the pty sends no requests.
	void onRequest(affresco::services::RequestHandler /*handler*/) override {}

	/// @brief Everything every session was sent.
	/// @return It.
	[[nodiscard]] std::string all() const {
		std::string text;
		for(const auto& [session, bytes] : written) text += bytes;
		return text;
	}
};

/// @brief Runs posted tasks when asked, on the test's thread.
class Tasks final : public affresco::Executor {
public:
	/// @brief Keeps a task.
	/// @param task It.
	void post(std::function<void()> task) override { tasks_.push_back(std::move(task)); }
	/// @brief Runs the tasks, and those they post.
	void drain() {
		while(!tasks_.empty()) {
			std::vector<std::function<void()>> batch = std::exchange(tasks_, {});
			affresco::runTasks(batch);
		}
	}

private:
	std::vector<std::function<void()>> tasks_; ///< The tasks waiting.
};

/// @brief A screen with terminals on the recording pty, on a headless window.
struct Terminals {
	ManualClock clock;                                                                 ///< The window's clock.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(300, 1200, clock); ///< The window.
	RecordingPty pty;                                                                  ///< The pty.
	Tasks tasks;                                                                       ///< The executor.
	affresco::format::Rules rules;                                                     ///< The format's rules.
	affresco::vcs::Repository repository;                                              ///< The history.
	affresco::format::Runtime runtime;                                                 ///< The running screen.

	/// @brief Builds it, and lets the ptys open.
	/// @param document The document.
	explicit Terminals(const json& document) : repository(rules, document), runtime(repository, "") {
		runtime.setExecutor(&tasks);
		runtime.setServices(&pty);
		runtime.build(*window);
		frame();
	}

	/// @brief Lays out and draws, and runs what the ptys posted.
	void frame() {
		window->render();
		tasks.drain();
		window->render();
	}
	/// @brief Runs an action as a timer would.
	/// @param name It.
	void act(const char* name) {
		runtime.runAction(name, window->root(), json::object());
		frame();
	}
	/// @brief A terminal view.
	/// @param id Its node's id.
	/// @return It.
	[[nodiscard]] affresco::format::TerminalView& view(const char* id) const {
		return dynamic_cast<affresco::format::TerminalView&>(*window->root().findById(id));
	}
};

/// @brief A terminal node.
/// @param id Its id.
/// @param session Its session.
/// @param height Its height.
/// @return It.
json terminal(const std::string& id, const std::string& session, int height = 200) {
	return {{"type", "terminal"}, {"id", id}, {"session", session}, {"width", 280}, {"height", height}};
}

/// @brief A screen of terminals, its actions and its keys, with the examples' font.
/// @param children The terminals.
/// @param actions The actions.
/// @param keys The keys.
/// @return The document.
json terminalScreen(const json& children, const json& actions, const json& keys = json::object()) {
	const std::filesystem::path fonts = AFFRESCOUI_FONTS_DIR; // a view lays out its cells by a font
	return {{"format", "affrescoui-screen"},
	        {"version", 2},
	        {"fonts", {{"default", {{"file", (fonts / "Roboto-Regular.ttf").string()}, {"size", 15}}}}},
	        {"state", {{"session", "t1"}}},
	        {"actions", actions},
	        {"keys", keys},
	        {"root", {{"type", "column"}, {"id", "root"}, {"children", children}}}};
}

/// @brief Reads no colour, font or image: a terminal's apply() given none.
class NoReader final : public affresco::format::PropertyReader {
public:
	/// @brief Refuses every colour. @param at Where it is, for the error. @throws affresco::DocumentError Always.
	[[nodiscard]] affresco::Color color(const json& /*value*/, const std::string& at) const override {
		throw affresco::DocumentError(at + ": no colours here");
	}
	/// @brief Refuses every font. @param at Where it is, for the error. @throws affresco::DocumentError Always.
	[[nodiscard]] std::shared_ptr<const affresco::Font> font(const json& /*value*/,
	                                                         const std::string& at) const override {
		throw affresco::DocumentError(at + ": no fonts here");
	}
	/// @brief Refuses every variant of a font. @param at Where it is, for the error.
	/// @throws affresco::DocumentError Always.
	[[nodiscard]] std::shared_ptr<const affresco::Font> fontVariant(const affresco::Font* /*base*/,
	                                                                float /*pixelHeight*/,
	                                                                affresco::FontStyle /*style*/,
	                                                                const std::string& at) const override {
		throw affresco::DocumentError(at + ": no fonts here");
	}
	/// @brief Refuses to give an image cache. @throws affresco::DocumentError Always.
	[[nodiscard]] affresco::ImageCache& images() const override { throw affresco::DocumentError("no images here"); }
	/// @brief Refuses every image file. @param at Where it is, for the error. @throws affresco::DocumentError Always.
	[[nodiscard]] std::filesystem::path imageFile(const json& /*value*/, const std::string& at) const override {
		throw affresco::DocumentError(at + ": no images here");
	}
};

} // namespace

TEST_CASE("terminal: the person's own keys reach the program; keys a step or a binding presses don't") {
	const json actions = {{"typeX", json::array({{{"press", "x"}, {"in", "#shell"}}})},
	                      {"enter", json::array({{{"press", "enter"}, {"in", "#shell"}, {"times", 2}}})}};
	Terminals app(terminalScreen(json::array({terminal("shell", "t1")}), actions, {{"f2", "typeX"}}));
	REQUIRE(app.pty.opened.size() == 1);
	app.window->setFocus(app.window->root().findById("shell"));

	// The person's own: a character and a key
	app.window->routeChar({U'a'});
	app.window->routeKey({affresco::Key::Enter, 0, affresco::Action::Press, {}});
	app.window->routeKey({affresco::Key::Enter, 0, affresco::Action::Release, {}});
	app.frame();
	const std::string own = app.pty.all();
	CHECK(own.contains('a'));
	CHECK(own.size() >= 2); // and the Enter's

	// A step's, from a timer or an action run for the screen; and a binding's, while the person presses its key
	app.act("typeX");
	app.act("enter");
	CHECK(app.pty.all() == own);
	app.window->routeKey({affresco::Key::F2, 0, affresco::Action::Press, {}});
	app.window->routeKey({affresco::Key::F2, 0, affresco::Action::Release, {}});
	app.frame();
	const std::string pressed = app.pty.all();
	CHECK(pressed.starts_with(own));
	CHECK_FALSE(pressed.contains('x')); // the F2 is the person's and reaches it; the "x" its binding presses doesn't

	// The person's keys still reach it after
	app.window->routeChar({U'b'});
	app.frame();
	CHECK(app.pty.all() == pressed + "b");
}

TEST_CASE("terminal: a pty learns the screen's size when it opens, even when the screen kept its size") {
	Terminals app(terminalScreen(json::array({terminal("shell", "t1")}), json::object()));
	REQUIRE(app.pty.opened.size() == 1);
	REQUIRE_FALSE(app.pty.resizes.empty());
	const json& sent = app.pty.resizes.front();
	CHECK(sent["session"] == 100);
	const json& opened = app.pty.opened.front()->arguments();
	CHECK(sent["cols"] == opened["cols"]);
	CHECK(sent["rows"] == opened["rows"]);
}

TEST_CASE("terminal: a closed session's lines not run yet are dropped, not run in a later one of its id") {
	const json actions = {{"queue", json::array({{{"runInTerminal", "t9"}, {"text", "echo kept"}}})},
	                      {"close", json::array({{{"closeTerminal", "t9"}}})},
	                      {"show", json::array({{{"set", "state.session"}, {"to", "t9"}}})}};
	json shell = terminal("shell", "{{state.session}}");
	{
		Terminals app(terminalScreen(json::array({shell}), actions));
		app.act("queue");
		app.act("show");
		CHECK(app.pty.all().contains("echo kept")); // a line waits for its terminal to be shown
	}
	Terminals app(terminalScreen(json::array({shell}), actions));
	app.act("queue");
	app.act("close");
	app.act("show");
	REQUIRE(app.pty.opened.size() == 2);
	CHECK_FALSE(app.pty.all().contains("echo kept"));
}

TEST_CASE("terminal: a view past the most terminals attaches once one closes, trying a few layouts") {
	json children = json::array();
	for(int i = 0; i < 17; ++i) children.push_back(terminal("v" + std::to_string(i), "s" + std::to_string(i), 60));
	const json actions = {{"close", json::array({{{"closeTerminal", "s0"}}})}};
	{
		Terminals app(terminalScreen(children, actions));
		CHECK(app.pty.opened.size() == 16);
		app.act("close");
		app.window->invalidate();
		app.frame();
		CHECK(app.pty.opened.size() == 17); // the last view's session started
		app.window->invalidate();
		app.frame();
		CHECK(app.pty.opened.size() == 17); // and the closed one isn't remade
	}
	Terminals app(terminalScreen(children, actions));
	for(int layout = 0; layout < affresco::format::mostAttachTries + 2; ++layout) {
		app.window->invalidate();
		app.frame();
	}
	app.act("close");
	app.window->invalidate();
	app.frame();
	CHECK(app.pty.opened.size() == 16); // it stopped trying
}

TEST_CASE("terminal: its scrollback is a count of lines, whatever number it is given") {
	affresco::format::TerminalView view;
	const NoReader reader;
	const auto scrollbackFor = [&view, &reader](const json& lines) {
		view.apply(nullptr, {{"scrollback", lines}}, reader, "root");
		return view.scrollback();
	};
	CHECK(scrollbackFor(50) == 50);
	CHECK(scrollbackFor(50.9) == 50);
	CHECK(scrollbackFor(-3) == 0);
	CHECK(scrollbackFor(1e300) == affresco::format::mostScrollbackLines);
	CHECK(scrollbackFor(-1e300) == 0);
	CHECK(scrollbackFor(std::numeric_limits<std::uint64_t>::max()) == affresco::format::mostScrollbackLines);
	CHECK(scrollbackFor(std::numeric_limits<double>::infinity()) == affresco::format::mostScrollbackLines);
	CHECK(scrollbackFor(std::numeric_limits<double>::quiet_NaN()) == affresco::format::defaultScrollbackLines);
	view.apply(nullptr, json::object(), reader, "root");
	CHECK(view.scrollback() == affresco::format::defaultScrollbackLines);
	CHECK_THROWS_AS(scrollbackFor("many"), affresco::DocumentError);
}
