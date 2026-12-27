/// @file
/// One part shown alone in its window (Window::showAlone(), format::Runtime::showAlone()): laid out to fill it, live,
/// followed as the app changes, and the whole app again once it is gone.

#include "Headless.hpp"
#include "Mirror.hpp"
#include "panel/LayoutVerify.hpp"

#include <affresco/affresco.hpp>
#include <affresco/format/Portals.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/format/Runtime.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <string>

using affresco::json;
using affresco::Panel;
using affresco::px;
using affresco::Rect;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// The whole of the tests' window.
constexpr Rect whole{0.0f, 0.0f, 400.0f, 300.0f};

/// Checks every layout of a test against one from scratch.
class Verifying {
public:
	/// Turns the checks on.
	Verifying() noexcept { affresco::detail::setVerifyLayout(true); }
	/// Turns them off.
	~Verifying() { affresco::detail::setVerifyLayout(false); }
	Verifying(const Verifying&) = delete;
	Verifying& operator=(const Verifying&) = delete;
	Verifying(Verifying&&) = delete;
	Verifying& operator=(Verifying&&) = delete;
};

/// A screen with a side list of songs and a page with a player deep in it, on a headless window.
struct Songs {
	ManualClock clock;                                                                ///< The window's time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< Outlives the runtime.
	affresco::format::Rules rules;                                                    ///< The format's rules.
	affresco::vcs::Repository repository;                                             ///< The document.
	affresco::format::Runtime runtime;                                                ///< The panels.
	int gone = 0;                                                                     ///< Times the part went.

	/// Builds it.
	Songs()
	    : repository(rules, json::parse(R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "player": true, "title": "One", "songs": [
			{ "id": "a", "name": "A" }, { "id": "b", "name": "B" }, { "id": "c", "name": "C" } ] },
		"root": { "type": "row", "id": "root", "padding": 10, "children": [
			{ "type": "column", "id": "side", "width": 100, "scroll": true, "children": [
				{ "repeat": "state.songs", "as": "song", "node":
					{ "type": "row", "id": "song", "height": 200, "children": [
						{ "type": "label", "id": "name", "text": "${song.name}" } ] } } ] },
			{ "type": "column", "id": "page", "padding": 20, "grow": 1, "children": [
				{ "when": "state.player", "type": "column", "id": "player", "width": 80, "height": 40, "children": [
					{ "type": "label", "id": "title", "text": "${state.title}" } ] } ] } ] }
	})json")),
	      runtime(repository, ".") {
		runtime.onAloneGone.connect([this] { ++gone; });
		runtime.build(*window);
		window->render();
	}
	/// Writes the state, with frames.
	/// @param place The place.
	/// @param value Its value.
	void set(const char* place, const json& value) {
		REQUIRE(runtime.mirror().replace(place, &value));
		window->render();
		window->render();
		window->render();
	}
	/// A panel by its id.
	/// @param id The id.
	/// @return It.
	[[nodiscard]] Panel& at(const char* id) const {
		Panel* found = window->root().findById(id);
		REQUIRE(found != nullptr);
		return *found;
	}
};

} // namespace

TEST_CASE("alone: a panel fills the window wherever it is, and the tree comes back as it was") {
	const Verifying verifying;
	const ManualClock clock;
	const auto window = createHeadlessWindow(400, 300, clock);
	auto& scroller = window->root().add<affresco::Stack>();
	scroller.setSize(px(200), px(100));
	scroller.setPosition(px(30), px(40));
	scroller.setContentInset({8.0f, 8.0f, 8.0f, 8.0f});
	scroller.setScrollable(false, true);
	for(int i = 0; i < 40; ++i) scroller.add<Panel>().setSize(px(50), px(20));
	Panel& part = *scroller.children()[30];
	Panel& inside = part.add<Panel>();
	inside.setSize(affresco::pct(50), affresco::pct(50));
	Panel& sibling = *scroller.children()[2];
	window->render();
	scroller.scrollBy({0.0f, 60.0f});
	window->render();
	const Rect before = part.frame();
	const Rect siblingBefore = sibling.frame();
	window->setFocus(&sibling);

	window->showAlone(&part);
	window->render();
	CHECK(window->alone() == &part);
	CHECK(part.frame() == whole);
	CHECK(part.isShown());
	CHECK(inside.frame() == Rect{0.0f, 0.0f, 200.0f, 150.0f});
	CHECK_FALSE(sibling.isShown());
	CHECK(window->focusedPanel() == nullptr);
	CHECK(window->panelAt({399.0f, 299.0f}) == &part);
	CHECK(window->panelAt({10.0f, 10.0f}) == &inside);

	part.setVisible(false); // hidden in its place, it is still what the window shows
	window->render();
	CHECK(part.isShown());
	part.setVisible(true);

	window->showAlone(nullptr);
	window->render();
	CHECK(window->alone() == nullptr);
	CHECK(part.frame() == before);
	CHECK(sibling.frame() == siblingBefore);

	window->showAlone(&part);
	window->render();
	scroller.removeChildren(); // it goes, with those beside it
	window->render();
	CHECK(window->alone() == nullptr);
	CHECK(scroller.isShown());
}

TEST_CASE("alone: a part of a screen is live and followed, and the whole screen shows once it is gone") {
	const Verifying verifying;
	Songs songs;
	REQUIRE(songs.runtime.showAlone({"#player", nullptr, {}}));
	songs.window->render();
	CHECK(songs.at("player").frame() == whole);
	CHECK_FALSE(songs.at("side").isShown());

	songs.set("/title", "Two");
	CHECK(dynamic_cast<affresco::Label&>(songs.at("title")).text() == "Two");
	CHECK(songs.at("player").frame() == whole);

	// A revision that puts it elsewhere: it is found again there
	const auto refused =
	    songs.repository.commit({{"author", "user"}, {"message", "Move"}, {"move", {{"#player", "#root/children/0"}}}});
	CHECK_FALSE(refused.has_value());
	songs.window->render();
	songs.window->render();
	CHECK(songs.at("player").frame() == whole);
	CHECK(songs.gone == 0);

	songs.set("/player", false);
	CHECK(songs.gone == 1);
	CHECK_FALSE(songs.runtime.alone().has_value());
	CHECK(songs.at("side").isShown());
}

TEST_CASE("alone: a row is its item's, wherever it goes in the list") {
	Songs songs;
	REQUIRE(songs.runtime.showAlone({"#song", "b", {}}));
	songs.window->render();
	const auto shownName = [&songs] {
		const Panel* row = songs.window->alone();
		REQUIRE(row != nullptr);
		CHECK(row->frame() == whole);
		return dynamic_cast<const affresco::Label&>(*row->children()[0]).text();
	};
	CHECK(shownName() == "B");
	songs.set("/songs",
	          json::parse(R"([{"id": "c", "name": "C"}, {"id": "a", "name": "A"}, {"id": "b", "name": "B2"}])"));
	CHECK(shownName() == "B2");
	songs.set("/songs", json::parse(R"([{"id": "c", "name": "C"}, {"id": "a", "name": "A"}])"));
	CHECK(songs.window->alone() == nullptr);
	CHECK(songs.gone == 1);
}

TEST_CASE("alone: what isn't in the screen is refused, and what is shown stays") {
	Songs songs;
	REQUIRE(songs.runtime.showAlone({"#player", nullptr, {}}));
	for(const affresco::format::PortalSpec& spec :
	    {affresco::format::PortalSpec{"#nowhere", nullptr, {}}, affresco::format::PortalSpec{"", nullptr, {}},
	     affresco::format::PortalSpec{std::string(5000, '#'), nullptr, {}},
	     affresco::format::PortalSpec{"#song", "z", {}}, affresco::format::PortalSpec{"#song", json::object(), {}}}) {
		CHECK_FALSE(songs.runtime.showAlone(spec));
		CHECK_FALSE(songs.runtime.portalError().empty());
	}
	CHECK(songs.window->alone() == &songs.at("player"));
	songs.runtime.showWhole();
	songs.window->render();
	CHECK(songs.at("side").isShown());
}
