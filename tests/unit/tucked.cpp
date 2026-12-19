/// @file
/// Tucked parts and the drawer (plan M6, 2.4): a child with "tucked" isn't laid out; its row, column, grid or stack
/// ends with a More button whose menu offers it by name and runs its click; with the tool Sculpt the drawer is open,
/// its parts placed after it and ghosted. In JSON and in a program, as written, bound and changed by a revision.

#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/render/Drawer.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using affresco::Drawer;
using affresco::json;
using affresco::Panel;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a container of three buttons (labels with the role "button"), One, Two and Three, each setting
/// state.pressed to its name.
/// @param type The container's type: "row", "column", "grid" or "stack".
/// @param two Keys for the second button, as JSON members ending in a comma, or "".
/// @return The document.
json partsScreen(const std::string& type, const std::string& two) {
	const auto button = [](const std::string& id, const std::string& name, const std::string& keys) {
		return R"({ "id": ")" + id + R"(", "type": "label", "role": "button", "text": ")" + name + R"(", )" + keys +
		       R"("width": 60, "height": 24, "onClick": [ { "set": "state.pressed", "to": ")" + name + R"(" } ] })";
	};
	const std::string font = (std::filesystem::path(AFFRESCOUI_FONTS_DIR) / "Roboto-Regular.ttf").generic_string();
	return json::parse(R"({
		"format": "affrescoui-screen", "version": 2,
		"fonts": { "default": { "file": ")" +
	                   font + R"(", "size": 14 } },
		"state": { "pressed": "", "hide": false },
		"root": { "id": "root", "type": "column", "children": [
			{ "id": "parts", "type": ")" +
	                   type + R"(", "width": 400, "height": 120, )" +
	                   (type == "grid" ? R"("columns": [80, 80], )" : "") + R"("children": [ )" +
	                   button("one", "One", "") + ", " + button("two", "Two", two) + ", " +
	                   button("three", "Three", "") + R"( ] }
		] }
	})");
}

/// A document built on a headless window.
struct Built {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.

	/// Builds a document and draws its first frame.
	/// @param document It.
	explicit Built(const json& document) : repository(rules, document), runtime(repository, ".") {
		runtime.build(*window);
		window->render();
	}

	/// A panel by id, which must exist.
	/// @param id The id.
	/// @return It.
	[[nodiscard]] Panel& at(std::string_view id) {
		Panel* panel = runtime.find(id);
		REQUIRE(panel);
		return *panel; // NOLINT(clang-analyzer-core.uninitialized.Assign): REQUIRE has stopped the test otherwise
	}

	/// The drawer of the container "parts", if it has one.
	/// @return It, or nullptr.
	[[nodiscard]] Drawer* drawer() {
		for(const auto& child : at("parts").children())
			if(auto* found = dynamic_cast<Drawer*>(child.get())) return found;
		return nullptr;
	}

	/// Commits a revision and draws the next frame.
	/// @param revision It, without an author.
	void commit(json revision) {
		revision["author"] = "agent";
		revision["message"] = "m";
		REQUIRE_FALSE(repository.commit(revision).has_value());
		window->render();
	}

	/// Presses and lets go of the left button at a point.
	/// @param at The point.
	void click(affresco::Vec2 at) const {
		using affresco::Action, affresco::Mods, affresco::MouseButton;
		window->routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		window->routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
	}

	/// The centre of a panel's frame.
	/// @param panel It.
	/// @return The point.
	[[nodiscard]] static affresco::Vec2 centre(const Panel& panel) {
		const affresco::Rect frame = panel.frame();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}
};

/// The parts of a document's container "parts", in the order they are placed, by id ("more" for the drawer).
/// @param built The built document.
/// @return The ids of the shown ones, by position: left to right, then top to bottom.
std::vector<std::string> placedOrder(Built& built) {
	std::vector<const Panel*> shown;
	for(const auto& child : built.at("parts").children())
		if(child->isShown()) shown.push_back(child.get());
	std::ranges::sort(shown, [](const Panel* a, const Panel* b) {
		return a->frame().top != b->frame().top ? a->frame().top < b->frame().top : a->frame().left < b->frame().left;
	});
	std::vector<std::string> ids;
	ids.reserve(shown.size());
	for(const Panel* panel : shown)
		ids.emplace_back(dynamic_cast<const Drawer*>(panel) ? "more"
		                 : panel == &built.at("one")        ? "one"
		                 : panel == &built.at("two")        ? "two"
		                                                    : "three");
	return ids;
}

} // namespace

TEST_CASE("tucked: a tucked part isn't laid out, and its container ends with More") {
	for(const char* type : {"row", "column", "grid", "stack"}) {
		CAPTURE(type);
		Built built(partsScreen(type, R"("tucked": true,)"));
		CHECK_FALSE(built.at("two").isShown());
		Drawer* drawer = built.drawer();
		REQUIRE(drawer);
		CHECK(drawer->isShown());
		CHECK(drawer->text() == "More");
		CHECK(drawer->icon() == "ellipsis");
		CHECK(placedOrder(built) == std::vector<std::string>{"one", "three", "more"});
		CHECK(drawer->items() == std::vector<Panel*>{&built.at("two")});
		CHECK(built.window->panelAt(Built::centre(built.at("two"))) != &built.at("two"));
	}
}

TEST_CASE("tucked: nothing tucked draws as without the key, and a part without it gets no drawer") {
	for(const char* type : {"row", "column", "grid", "stack"}) {
		CAPTURE(type);
		Built plain(partsScreen(type, ""));
		Built kept(partsScreen(type, R"("tucked": false,)"));
		CHECK(plain.drawer() == nullptr);
		REQUIRE(kept.drawer());
		CHECK_FALSE(kept.drawer()->isShown());
		for(const char* id : {"one", "two", "three"}) {
			CHECK(kept.at(id).frame() == plain.at(id).frame());
			CHECK(kept.at(id).isShown());
		}
	}
}

TEST_CASE("tucked: the menu offers the parts by name, and choosing one runs its click") {
	Built built(partsScreen("row", R"("tucked": true,)"));
	Drawer* drawer = built.drawer();
	REQUIRE(drawer);
	built.click(Built::centre(*drawer));
	CHECK(drawer->menuOpen());
	REQUIRE(built.window->chooser());
	built.window->render();
	const std::vector<Panel*> options = affresco::findByRole(*built.window->chooser(), "option", "Two");
	REQUIRE(options.size() == 1);
	built.click(Built::centre(*options.front()));
	CHECK_FALSE(drawer->menuOpen());
	CHECK(built.repository.state()["pressed"] == "Two");
}

TEST_CASE("tucked: a part's name: its accessible label, its text, its tooltip, then what it holds") {
	affresco::Label text;
	text.setText("Text");
	CHECK(Drawer::itemName(text) == "Text");
	text.setTooltip("Tip");
	CHECK(Drawer::itemName(text) == "Text");
	text.setAccessibleLabel("Label");
	CHECK(Drawer::itemName(text) == "Label");
	affresco::Panel box;
	box.setTooltip("Tip");
	CHECK(Drawer::itemName(box) == "Tip");
	affresco::Panel holder;
	auto icon = std::make_unique<affresco::Label>();
	icon->setIcon("star");
	holder.addChild(std::move(icon));
	CHECK(Drawer::itemName(holder) == "star");
}

TEST_CASE("tucked: with Sculpt the drawer is open, its parts placed after it and ghosted") {
	for(const char* type : {"row", "column", "grid", "stack"}) {
		CAPTURE(type);
		Built built(partsScreen(type, R"("tucked": true,)"));
		Drawer* drawer = built.drawer();
		REQUIRE(drawer);
		const affresco::Rect one = built.at("one").frame();
		affresco::openDrawers(built.window->root(), true);
		built.window->render();
		CHECK(drawer->isOpen());
		Panel& two = built.at("two");
		CHECK(two.isShown());
		CHECK(two.isGhosted());
		CHECK(two.drawnOpacity() < 1.0f);
		CHECK_FALSE(built.at("one").isGhosted());
		CHECK(built.at("one").frame() == one);
		CHECK(placedOrder(built) == std::vector<std::string>{"one", "three", "more", "two"});
		CHECK(drawer->items() == std::vector<Panel*>{&two});

		affresco::openDrawers(built.window->root(), false);
		built.window->render();
		CHECK_FALSE(two.isShown());
		CHECK_FALSE(two.isGhosted());
		CHECK(placedOrder(built) == std::vector<std::string>{"one", "three", "more"});
	}
}

TEST_CASE("tucked: a bound flag tucks and brings back as the state changes") {
	Built built(partsScreen("row", R"("tucked": "{{state.hide}}",)"));
	REQUIRE(built.drawer());
	CHECK(built.at("two").isShown());
	CHECK_FALSE(built.drawer()->isShown());
	built.commit({{"set", {{"/state/hide", true}}}});
	CHECK_FALSE(built.at("two").isShown());
	CHECK(built.drawer()->isShown());
	built.commit({{"set", {{"/state/hide", false}}}});
	CHECK(built.at("two").isShown());
	CHECK_FALSE(built.drawer()->isShown());
}

TEST_CASE("tucked: a revision tucks a part, and taking the key away brings it back") {
	Built built(partsScreen("column", ""));
	CHECK(built.drawer() == nullptr);
	built.commit({{"set", {{"#two/tucked", true}}}});
	REQUIRE(built.drawer());
	CHECK_FALSE(built.at("two").isShown());
	CHECK(built.drawer()->isShown());
	built.commit({{"remove", json::array({"#two/tucked"})}});
	CHECK(built.at("two").isShown());
	REQUIRE(built.drawer());
	CHECK_FALSE(built.drawer()->isShown());
}

TEST_CASE("tucked: a program's :tucked tucks the same way") {
	constexpr std::string_view program = R"((ns parts.index)

(defstate pressed "")

(defscreen main "A row of three buttons, the second tucked away."
  (column
    (row#parts :width 400 :height 120
      (label#one :role "button" :text "One" :width 60 :height 24)
      (label#two :role "button" :text "Two" :width 60 :height 24 :tucked true)
      (label#three :role "button" :text "Three" :width 60 :height 24))))
)";
	Built built(affresco::lisp::buildDocument(affresco::lisp::readDocument(program, "index.screen.lisp")));
	CHECK_FALSE(built.at("two").isShown());
	REQUIRE(built.drawer());
	CHECK(placedOrder(built) == std::vector<std::string>{"one", "three", "more"});
}
