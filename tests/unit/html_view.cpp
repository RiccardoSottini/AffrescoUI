/// @file
/// Unit tests for html::PageReader and html::View (modules/ui/html): an app read as a page, kept up to date with
/// changes, and what a person does in the page reaching the app as in a window. No display.

#include <affresco/affresco.hpp>
#include <affresco/html/Document.hpp>
#include <affresco/html/PageReader.hpp>
#include <affresco/html/View.hpp>
#include <affresco/render/Application.hpp>

#include <nlohmann/json.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace affresco::html;
using nlohmann::json;

namespace {

/// An app shown as a page, without a window on screen.
struct Shown {
	affresco::Application app{affresco::ApplicationOptions{.drawn = false}}; ///< Draws nothing.
	affresco::Screen screen;                                                 ///< The app.
	affresco::Window& window;                                                ///< Its window.
	View view;                                                               ///< Its page.
	Page page;                                                               ///< The page as the browser has it.

	/// Opens an app.
	/// @param children The children of its root.
	/// @param state Its state.
	Shown(const json& children, const json& state)
	    : screen(affresco::Screen::fromString(
	          json{{"format", "affrescoui-screen"},
			       {"version", 2},
			       {"window", {{"title", "Test"}, {"width", 400}, {"height", 300}}},
			       {"fonts", {{"default", {{"file", AFFRESCOUI_FONTS_DIR "/Roboto-Regular.ttf"}, {"size", 14}}}}},
			       {"state", state},
			       {"root", {{"type", "panel"}, {"children", children}}}}
	              .dump())),
	      window(screen.createWindow(app)), view(window) {
		page.root.id = 0;
		update();
	}

	/// Brings the page up to date, as the applier does, and checks that it is the view's.
	/// @return The changes.
	std::vector<Patch> update() {
		window.render();
		const std::vector<Patch> patches = view.changes();
		if(page.root.id == 0) page.root.id = view.page().root.id;
		affresco::html::apply(page, patches);
		CHECK(page.root == view.page().root);
		CHECK(page.focus == view.page().focus);
		return patches;
	}
	/// The first element that answers a question, in the order they are written.
	/// @param wanted The question.
	/// @return It.
	const Element& find(const std::function<bool(const Element&)>& wanted) const {
		const Element* found = nullptr;
		const std::function<void(const Element&)> look = [&](const Element& element) {
			if(!found && wanted(element)) found = &element;
			for(const Element& child : element.children) look(child);
		};
		look(page.root);
		REQUIRE(found);
		return *found;
	}
	/// The first element with a tag.
	/// @param tag The tag.
	/// @return It.
	const Element& tagged(Tag tag) const {
		return find([tag](const Element& element) { return element.tag == tag; });
	}
	/// Does what a person does in a browser, which shows it at once and tells the app.
	/// @param input The input.
	/// @return Whether it reached something.
	bool act(const Input& input) {
		const auto set = [&](Attribute key, const std::string& value) {
			const std::function<void(Element&)> look = [&](Element& element) {
				if(element.id == input.id && element.attributes.find(key)) element.attributes.set(key, value);
				for(Element& child : element.children) look(child);
			};
			look(page.root);
		};
		const auto whole = [](double value) { return std::to_string(static_cast<int>(value)); };
		if(input.kind == Input::Kind::Focus) page.focus = input.id;
		if(input.kind == Input::Kind::Check) set(Attribute::Checked, input.number != 0.0 ? "true" : "false");
		if(input.kind == Input::Kind::Slide) set(Attribute::Value, whole(input.number));
		if(input.kind == Input::Kind::Scroll) set(Attribute::ScrollTop, whole(input.y));
		if(input.kind == Input::Kind::Text) {
			const Element& field = find([&input](const Element& element) { return element.id == input.id; });
			const std::string* type = field.attributes.find(Attribute::Type);
			const bool secret = type && *type == "password";
			set(Attribute::Value, secret ? std::string(input.text.size(), '*') : input.text);
		}
		return view.input(input);
	}
	/// Does what a person does, and brings the page up to date.
	/// @param input The input.
	/// @return Whether it reached something.
	bool send(const Input& input) {
		const bool reached = act(input);
		update();
		return reached;
	}
	/// A value of the app's state.
	/// @param name Its name.
	/// @return It.
	json state(const std::string& name) const { return json::parse(screen.stateJson()).at(name); }
};

/// All the text of an element.
/// @param element The element.
/// @return Its text, and that of what is inside it.
std::string textOf(const Element& element) { // NOLINT(misc-no-recursion): the page's tree
	std::string text = element.text;
	for(const Element& child : element.children) text += textOf(child);
	return text;
}

/// An app with one of each common part.
/// @return Its children.
json parts() {
	return json::parse(R"([{"type": "column", "id": "all", "fill": true, "gap": 8, "children": [
		{"type": "label", "id": "title", "text": "{{state.title}}", "role": "heading", "fitText": true},
		{"type": "label", "id": "add", "text": "Add", "fitText": true, "focusable": true, "role": "button", "onClick": [{"set": "state.count", "to": "{{state.count + 1}}"}]},
		{"type": "textarea", "id": "name", "bind": "state.name", "placeholder": "Your name", "width": 200, "height": 24,
		 "onSubmit": [{"set": "state.sent", "to": "{{state.name}}"}]},
		{"type": "textarea", "id": "secret", "bind": "state.secret", "secret": true, "width": 200, "height": 24},
		{"type": "checkbox", "id": "done", "bind": "state.done", "width": 20, "height": 20},
		{"type": "slider", "id": "level", "bind": "state.level", "min": 0, "max": 10, "step": 1, "width": 100, "height": 20},
		{"type": "label", "id": "count", "text": "{{'Count: ' + state.count}}", "fitText": true}
	]}])");
}

/// The state parts() needs.
/// @return It.
json partsState() {
	return {{"title", "Hello"}, {"count", 0},    {"name", ""}, {"sent", ""},
	        {"secret", "abc"},  {"done", false}, {"level", 2}};
}

} // namespace

TEST_CASE("html view: each part is the element made for it") {
	const Shown shown(parts(), partsState());
	CHECK(textOf(shown.tagged(Tag::Heading)) == "Hello");
	CHECK(textOf(shown.tagged(Tag::Button)) == "Add");
	const auto input = [&shown](std::string_view type) -> const Element& {
		return shown.find([type](const Element& element) {
			const std::string* own = element.attributes.find(Attribute::Type);
			return element.tag == Tag::Input && own && *own == type;
		});
	};
	CHECK(*input("text").attributes.find(Attribute::Placeholder) == "Your name");
	CHECK(*input("password").attributes.find(Attribute::Value) == "***"); // as many as it has characters
	CHECK(*input("checkbox").attributes.find(Attribute::Checked) == "false");
	CHECK(*input("range").attributes.find(Attribute::Value) == "2");
	CHECK_FALSE(encode(shown.page.root).contains("abc"));
}

TEST_CASE("html view: what is in a field is beside it, over it") {
	const Shown shown(json::parse(R"([{"type": "column", "id": "all", "fill": true, "children": [
		{"type": "textarea", "id": "find", "width": 200, "height": 24, "children": [
			{"type": "label", "id": "mark", "text": "mark", "fitText": true, "role": "note", "anchors": {"right": 8, "top": 6}}]},
		{"type": "label", "id": "next", "text": "next", "fitText": true, "role": "heading"}]}])"),
	                  json::object());
	const auto isMark = [](const Element& element) { return element.text == "mark"; };
	const Element& mark = shown.find(isMark);
	CHECK(*mark.styles.find(Style::Position) == "absolute");
	CHECK(*mark.styles.find(Style::Top) == "6px");
	const Element& all =
	    shown.find([&](const Element& element) { return std::ranges::any_of(element.children, isMark); });
	REQUIRE(all.children.size() == 3);
	CHECK(all.children[0].tag == Tag::Input);
	CHECK(all.children[2].styles.find(Style::MarginTop) == nullptr); // what follows is where it was
}

TEST_CASE("html view: a bold text is as thick as the window draws it, and a drawing has what goes over its parts") {
	const Shown shown(json::parse(R"([{"type": "column", "id": "all", "fill": true, "children": [
		{"type": "label", "id": "mixed", "runs": ["plain", {"text": "strong", "bold": true}], "fitText": true, "letterSpacing": 2},
		{"type": "timeline", "id": "line", "width": 300, "height": 100, "duration": 10, "time": 0}]}])"),
	                  json::object());
	const Element& strong = shown.find([](const Element& element) { return element.text == "strong"; });
	CHECK(strong.styles.find(Style::Stroke) != nullptr);
	CHECK(strong.styles.find(Style::LetterSpacing)->starts_with("calc(2px + "));
	const Element& line = shown.find([](const Element& element) {
		const std::string* role = element.attributes.find(Attribute::Role);
		return role && *role == "application";
	});
	CHECK(line.children.size() >= 2); // what is under its parts, and the playhead over them
}

TEST_CASE("html view: a changed text is one change") {
	Shown shown(parts(), partsState());
	CHECK(shown.update().empty());
	static_cast<void>(shown.act({.kind = Input::Kind::Activate, .id = shown.tagged(Tag::Button).id}));
	std::vector<Patch> patches = shown.update();
	std::erase_if(patches, [](const Patch& patch) { return patch.kind != Patch::Kind::Text; }); // the focus moved too
	REQUIRE(patches.size() == 1);
	CHECK(patches.front().kind == Patch::Kind::Text);
	CHECK(patches.front().value == "Count: 1");
}

TEST_CASE("html view: presses, typing, ticks and slides reach the app") {
	Shown shown(parts(), partsState());
	const std::uint64_t button = shown.tagged(Tag::Button).id;
	CHECK(shown.send({.kind = Input::Kind::Press, .id = button, .x = 4, .y = 4}));
	CHECK(shown.send({.kind = Input::Kind::Release, .id = button, .x = 4, .y = 4}));
	CHECK(shown.state("count") == 1);
	CHECK(shown.send({.kind = Input::Kind::Activate, .id = button}));
	CHECK(shown.state("count") == 2);

	const auto input = [&shown](std::string_view type) {
		return shown
		    .find([type](const Element& element) {
			    const std::string* own = element.attributes.find(Attribute::Type);
			    return element.tag == Tag::Input && own && *own == type;
		    })
		    .id;
	};
	const std::uint64_t name = input("text");
	for(const char* text : {"A", "Ad", "Ada", "Ad", "Zoë Ada", ""}) {
		CHECK(shown.send({.kind = Input::Kind::Text, .id = name, .text = text}));
		CHECK(shown.state("name") == text);
	}
	CHECK(shown.act({.kind = Input::Kind::Text, .id = name, .text = "Zoë"}));
	CHECK(shown.act({.kind = Input::Kind::Key, .id = name, .key = "Enter"}));
	const std::vector<Patch> echoed = shown.update();
	CHECK(std::ranges::none_of(echoed, [](const Patch& patch) { return patch.attribute == Attribute::Value; }));
	CHECK(shown.state("sent") == "Zoë");

	CHECK(shown.send({.kind = Input::Kind::Text, .id = input("password"), .text = "new word"}));
	CHECK(shown.state("secret") == "new word");
	CHECK(shown.send({.kind = Input::Kind::Check, .id = input("checkbox"), .number = 1}));
	CHECK(shown.state("done") == true);
	CHECK(shown.send({.kind = Input::Kind::Check, .id = input("checkbox"), .number = 1})); // it is already
	CHECK(shown.state("done") == true);
	CHECK(shown.send({.kind = Input::Kind::Slide, .id = input("range"), .number = 9}));
	CHECK(shown.state("level") == 9);

	CHECK_FALSE(shown.send({.kind = Input::Kind::Press, .id = 999999, .x = 4, .y = 4}));
	CHECK_FALSE(shown.send({.kind = Input::Kind::Check, .id = name, .number = 1}));
}

TEST_CASE("html view: the focus goes both ways, and Tab is the app's") {
	Shown shown(parts(), partsState());
	const std::uint64_t name =
	    shown.find([](const Element& element) { return element.attributes.find(Attribute::Placeholder) != nullptr; })
	        .id;
	CHECK(shown.send({.kind = Input::Kind::Focus, .id = name}));
	CHECK(shown.page.focus == name);
	CHECK(shown.send({.kind = Input::Kind::Key, .key = "Tab"}));
	CHECK(shown.page.focus != name);
	CHECK(shown.page.focus != 0);
}

TEST_CASE("html view: a long list scrolls in the page, and the app is told") {
	json rows = json::array();
	for(int i = 0; i < 300; ++i) rows.push_back("Row " + std::to_string(i));
	Shown shown(
	    json::parse(R"([{"type": "column", "id": "list", "width": 300, "height": 200, "scroll": true, "children": [
		{"type": "label", "repeat": {"for": "item", "in": "state.rows"}, "text": "{{item}}", "width": 200, "height": 20}]}])"),
	    {{"rows", rows}});
	const Element& list =
	    shown.find([](const Element& element) { return element.attributes.find(Attribute::ScrollTop) != nullptr; });
	CHECK(textOf(list).contains("Row 299")); // the browser finds it, though it isn't in view
	const std::uint64_t id = list.id;
	CHECK(shown.act({.kind = Input::Kind::Scroll, .id = id, .y = 500}));
	// The page is there already: what scrolls isn't sent back
	for(const Patch& patch : shown.update()) CHECK(patch.attribute != Attribute::ScrollTop);
	const Target target = PageReader(shown.window).target(id);
	CHECK(target.panel == nullptr); // another reader's ids are its own
}

TEST_CASE("html view: what an app writes is never markup, an address or a style") {
	const std::string hostile = "<img src=x onerror=alert(1)>\"'</style>;background:url(//evil.example)";
	json state = partsState();
	state["title"] = hostile;
	state["name"] = hostile;
	json children = parts();
	children[0]["children"].push_back(
	    {{"type", "label"},
		 {"id", "links"},
		 {"runs", json::array({{{"text", hostile}, {"link", "javascript:alert(1)"}},
		                       {{"text", "ok"}, {"link", "https://example.org/?a=\"b"}}})}});
	Shown shown(children, state);
	affresco::html::PageReader reader(shown.window);
	const std::string written = document(reader.read(true), {.title = hostile});
	CHECK_FALSE(written.contains("<img src=x"));
	CHECK_FALSE(written.contains("href=\"javascript"));
	const std::function<void(const Element&)> look = [&look](const Element& element) {
		CHECK_FALSE(element.attributes.find(Attribute::Address)); // none while it is live
		for(const auto& [style, value] : element.styles.entries()) CHECK_FALSE(value.contains("url("));
		for(const Element& child : element.children) look(child);
	};
	look(shown.page.root);
}

TEST_CASE("html view: input is read strictly") {
	const auto read = [](std::string_view text) {
		const std::optional<Input> input = decodeInput(text);
		REQUIRE(input);
		return input.value_or(Input{});
	};
	const Input press = read(R"({"kind":"press","id":12,"x":3.5,"y":-8,"button":1,"mods":1})");
	CHECK(press.kind == Input::Kind::Press);
	CHECK(press.id == 12);
	CHECK(press.x == 3.5f);
	CHECK(press.button == 1);
	CHECK(read(R"({"kind":"move","id":1,"x":1e30})").x == 1.0e6f);
	const int command = read(R"({"kind":"key","key":"KeyB","mods":16})").mods;
	CHECK((command == 8 || command == 2)); // this machine's command key
	for(const char* bad :
	    {"", "[]", "null", "{}", R"({"kind":"erase"})", R"({"kind":3})", R"({"kind":"press","id":-1})",
	     R"({"kind":"press","id":"1"})", R"({"kind":"press","x":"1"})", R"({"kind":"press","button":9})",
	     R"({"kind":"key","mods":64})", R"({"kind":"text","text":["a"]})", R"({"kind":"press","x":1e999})",
	     "{\"kind\":\"text\",\"text\":\"\xFF\"}", R"({"kind":"press")"})
		CHECK_MESSAGE(!decodeInput(bad), bad);
	CHECK_FALSE(decodeInput(std::string(inputBytesAtMost + 1, ' ')));
}
