/// @file
/// Draw to ask, end to end with a scripted agent and no model: the person draws a box between two parts of a column
/// and asks; the agent reads the first place from the request, proposes a label exactly there and replies; the card
/// says the proposal landed where the person drew, the drawing's ink is found for the preview, and the accepted label
/// stands at the place's index. Both notations, on tests/render/screens/draw-loop.screen.{json,lisp}.

#include "Headless.hpp"
#include "Helpers.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A folder of its own for one test's "persist" state, removed after it.
struct LoopFolder {
	/// Creates it.
	LoopFolder() { std::filesystem::create_directories(path); }
	LoopFolder(const LoopFolder&) = delete;
	LoopFolder& operator=(const LoopFolder&) = delete;
	/// Removes it and what is in it.
	~LoopFolder() {
		std::error_code ignored;
		std::filesystem::remove_all(path, ignored);
	}

	/// The folder: unique to this process, so parallel runs don't meet.
	std::filesystem::path path = std::filesystem::temp_directory_path() /
#ifdef _WIN32
	                             ("affrescoui-draw-loop-" + std::to_string(_getpid()));
#else
	                             ("affrescoui-draw-loop-" + std::to_string(getpid()));
#endif
};

/// The loop's page in one notation.
/// @param extension ".json" or ".lisp".
/// @return Its path.
std::filesystem::path loopScreen(const std::string& extension) {
	return std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / ".." / "tests" / "render" / "screens" /
	       ("draw-loop.screen" + extension);
}

/// The page built in a headless window, with an agent connected on a channel of the test's own.
struct Loop {
	affresco::test::MemoryChannel agent;      ///< The scripted agent's channel; outlives the screen.
	ManualClock clock;                        ///< The window's time.
	std::unique_ptr<affresco::Window> window; ///< The window.
	affresco::Screen screen;                  ///< The screen.

	/// Loads and builds the page and connects the agent.
	/// @param file The page.
	/// @param data The folder its "persist" state is kept in.
	Loop(const std::filesystem::path& file, const std::filesystem::path& data)
	    : window(createHeadlessWindow(800, 700, clock)),
	      screen(affresco::Screen::fromFile(file, data, affresco::Screen::History::InMemory)) {
		screen.build(*window);
		screen.connect(agent, "agent");
		window->render();
		screen.runAction("assistant.open", window->root(), "{}");
		settle();
	}

	/// Renders frames a quarter of a second apart, so animations and deferred steps finish.
	void settle() {
		for(int frame = 0; frame < 4; ++frame) {
			clock.advance(250.0);
			window->render();
		}
	}

	/// Presses and releases a key, as the person does.
	/// @param key The key.
	/// @param mods The modifier bits held.
	void press(affresco::Key key, int mods = 0) {
		window->routeKey({key, 0, affresco::Action::Press, {mods}});
		window->routeKey({key, 0, affresco::Action::Release, {mods}});
		settle();
	}

	/// Types characters into the focused panel.
	/// @param text The characters (ASCII).
	void type(const std::string& text) const {
		for(const char c : text) window->routeChar({static_cast<char32_t>(c)});
		window->render();
	}

	/// Draws a closed box in one stroke, from a press to a release, through 20 moves a side.
	/// @param around The box.
	void drawBox(const affresco::Rect& around) {
		const std::vector<affresco::Vec2> corners = {{around.left, around.top},
		                                             {around.right, around.top},
		                                             {around.right, around.bottom},
		                                             {around.left, around.bottom},
		                                             {around.left, around.top}};
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, {}, corners.front()});
		for(std::size_t side = 0; side + 1U < corners.size(); ++side)
			for(int step = 1; step <= 20; ++step) {
				const float along = static_cast<float>(step) / 20.0f;
				const affresco::Vec2 from = corners[side];
				const affresco::Vec2 to = corners[side + 1U];
				window->routeMouseMove({from.x + (to.x - from.x) * along, from.y + (to.y - from.y) * along});
			}
		window->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, {}, corners.back()});
		settle();
	}

	/// The requests the agent was sent so far.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> requests() const {
		std::vector<json> asked;
		for(const json& message : agent.sent)
			if(message.value("type", "") == "request") asked.push_back(message);
		return asked;
	}

	/// The add-on's proposal cards.
	/// @return Them, oldest first.
	[[nodiscard]] std::vector<json> cards() const {
		const json assistant = json::parse(screen.stateJson())["assistant"];
		std::vector<json> found;
		for(const json& message : assistant["messages"])
			if(message.value("kind", "") == "card") found.push_back(message);
		return found;
	}
};

/// Presses the add-on's draw shortcut, mod+alt+d ("mod" is Cmd on macOS, Ctrl elsewhere): the person's own press.
/// @param loop The page.
void pressDraw(Loop& loop) {
#ifdef __APPLE__
	loop.press(affresco::Key::D, 0x0008 | 0x0004); // Super and Alt
#else
	loop.press(affresco::Key::D, 0x0002 | 0x0004); // Control and Alt
#endif
}

/// The scripted agent's revision: a label added at the place's index, as an agent that reads places writes it. In
/// JSON by the container's id; in Lisp in the view that defines the column, as a program's parts are changed.
/// @param lisp Whether the page is the program.
/// @param container The place's container, as the record names it.
/// @param index The place's index among the container's children.
/// @return The revision.
json labelAt(bool lisp, const json& container, int index) {
	const json label = {{"type", "label"}, {"id", "added"}, {"text", "Added"}, {"height", 32}};
	if(!lisp) {
		const std::string node = container.value("node", "");
		return {{"author", "agent/helper"},
		        {"message", "Add a label where the person drew"},
		        {"add", {{node + "/children/" + std::to_string(index), label}}}};
	}
	std::vector<std::string> lines = {R"(     (label#first :text "First" :height 32 :textColor "#1f2328"))",
	                                  R"(     (label#second :text "Second" :height 32 :textColor "#1f2328"))",
	                                  R"(     (label#third :text "Third" :height 32 :textColor "#1f2328"))"};
	lines.insert(lines.begin() + index, R"(     (label#added :text "Added" :height 32))");
	std::string view = "(defview items\n  \"The column of three labels a drawing points into.\"\n  []\n"
	                   "  `(column#items :anchors {:left 24 :top 40} :width 320 :height 300 :gap 8";
	for(const std::string& line : lines) view += "\n" + line;
	view += "))";
	return {{"author", "agent/helper"},
	        {"message", "Add a label where the person drew"},
	        {"set", {{"/program/draw-loop.screen.lisp/items", view}}}};
}

/// The ids of a panel's children, in order.
/// @param panel The panel.
/// @return Their ids.
std::vector<std::string> childIds(const affresco::Panel& panel) {
	std::vector<std::string> ids;
	for(const std::unique_ptr<affresco::Panel>& child : panel.children()) ids.emplace_back(child->id());
	return ids;
}

} // namespace

TEST_CASE("draw to ask, end to end: a scripted agent reads the drawn place and proposes exactly there") {
	for(const std::string extension : {".json", ".lisp"}) {
		CAPTURE(extension);
		const bool lisp = extension == ".lisp";
		const LoopFolder data;
		Loop loop(loopScreen(extension), data.path);
		const affresco::Panel* first = loop.screen.find("first");
		const affresco::Panel* second = loop.screen.find("second");
		REQUIRE(first != nullptr);
		REQUIRE(second != nullptr);

		// The person draws a box over the gap between First and Second, ends it with Enter, types and sends.
		pressDraw(loop);
		REQUIRE(loop.window->sketching());
		loop.drawBox({first->bounds().left + 6.0f, first->bounds().bottom - 6.0f, first->bounds().right - 6.0f,
		              second->bounds().top + 6.0f});
		loop.press(affresco::Key::Enter);
		REQUIRE_FALSE(loop.window->sketching());
		loop.type("Put a label here");
		loop.press(affresco::Key::Enter);

		// The scripted agent waits for the request and reads its first place: never the ink.
		const std::vector<json> asked = loop.requests();
		REQUIRE(asked.size() == 1);
		REQUIRE(asked[0]["picks"].size() == 1);
		const json& sketch = asked[0]["picks"][0];
		CHECK(sketch["kind"] == "sketch");
		CHECK(asked[0].dump().find("\"ink\"") == std::string::npos);
		REQUIRE(sketch["marks"].size() == 1);
		const json& mark = sketch["marks"][0];
		CHECK(mark["shape"] == "box");
		REQUIRE(mark.contains("places"));
		REQUIRE_FALSE(mark["places"].empty());
		const json& place = mark["places"][0];
		CAPTURE(place.dump());
		CHECK(place["container"].value("node", "").find("items") != std::string::npos);
		const int index = place["index"].get<int>();
		CHECK(index == 1); // between First and Second

		// It proposes a label there, then replies.
		const affresco::RevisionResult proposed =
		    loop.screen.submitRevision(labelAt(lisp, place["container"], index).dump());
		REQUIRE_MESSAGE(proposed.status == affresco::RevisionStatus::Proposed, proposed.error);
		loop.agent.receive(
		    json{{"type", "reply"}, {"request", asked[0]["id"]}, {"text", "Scripted reply: added."}, {"done", true}}
		        .dump());
		loop.settle();

		// The card says it landed where the person drew, and the host finds the drawing's ink for the preview.
		const std::vector<json> cards = loop.cards();
		REQUIRE(cards.size() == 1);
		CHECK(cards[0].value("summary", "").ends_with(" · Where you drew"));
		const std::optional<json> drawing = loop.screen.sketchFor(proposed.proposal);
		REQUIRE(drawing.has_value());
		CHECK(drawing->contains("ink"));

		// A peer's picture shows only the ink it asks for; the ink the person sees (a preview's) shows again after.
		loop.window->showInk("M1 1L9 9", affresco::Color::hex(0x123456));
		for(const json& render :
		    {json{{"type", "render"}, {"id", 7}}, json{{"type", "render"}, {"sketch", sketch["id"]}, {"id", 8}}}) {
			CAPTURE(render.dump());
			loop.agent.receive(render.dump());
			loop.settle();
			CHECK(loop.window->shownInk() == "M1 1L9 9");
		}
		loop.window->hideInk();
		CHECK(loop.window->shownInk().empty());

		// The person accepts it (a reviewer's decision, as on the card): the label stands at the place's index.
		const std::vector<affresco::ProposalInfo> waiting = loop.screen.proposals();
		REQUIRE(waiting.size() == 1);
		REQUIRE(loop.screen.acceptProposal(proposed.proposal, waiting[0].head));
		loop.settle();
		const affresco::Panel* items = loop.screen.find("items");
		REQUIRE(items != nullptr);
		const std::vector<std::string> ids = childIds(*items);
		REQUIRE(ids.size() == 4U);
		CHECK(ids[static_cast<std::size_t>(index)] == "added");
	}
}
