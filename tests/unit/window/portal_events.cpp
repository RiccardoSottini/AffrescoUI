/// @file
/// A portal's input (Runtime::openPortal()): a click in it runs the part's handler, a key reaches its focus, then its
/// ancestors' "keys" and the document's, a step only the person's own press may run runs from a press there and is
/// refused from a timer or from another window's press, and hover and the dismissal of overlays stay in the window
/// they happen in.

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using affresco::Action;
using affresco::Key;
using affresco::Mods;
using affresco::MouseButton;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// A screen with a part that counts clicks, takes keys and pastes, an element that notes hover, and a menu that
/// closes on a click outside it.
constexpr const char* screenText = R"json({
	"format": "affrescoui-screen",
	"version": 2,
	"state": { "clicks": 0, "keyed": "", "hovered": false, "menu": true, "pasted": null },
	"actions": { "paste": [{ "paste": "text", "into": "state.pasted" }] },
	"keys": { "f2": [{ "set": "state.keyed", "to": "document" }] },
	"root": { "type": "column", "id": "root", "children": [
		{ "type": "label", "id": "shown", "text": "{{state.clicks}} {{state.keyed}} {{state.hovered}} {{state.menu}}",
		  "width": 300, "height": 20 },
		{ "type": "column", "id": "part", "width": 200, "height": 120,
		  "keys": { "f3": [{ "set": "state.keyed", "to": "ancestor" }] }, "children": [
			{ "type": "label", "id": "button", "text": "Click", "width": 100, "height": 24,
			  "onClick": [{ "set": "state.clicks", "to": "{{state.clicks + 1}}" }] },
			{ "type": "panel", "id": "box", "focusable": true, "width": 100, "height": 24,
			  "keys": { "f4": [{ "set": "state.keyed", "to": "focus" }] } },
			{ "type": "label", "id": "hover", "text": "Hover", "width": 100, "height": 24,
			  "onHover": [{ "set": "state.hovered", "to": true }] },
			{ "type": "label", "id": "paste", "text": "Paste", "width": 100, "height": 24,
			  "onClick": [{ "run": "paste" }] },
			{ "type": "label", "id": "pasteLater", "text": "Later", "width": 100, "height": 24,
			  "onClick": [{ "after": 10, "do": [{ "run": "paste" }] }] }
		] },
		{ "type": "label", "id": "anchor", "text": "Menu", "width": 80, "height": 20, "children": [
			{ "type": "panel", "id": "menu", "width": 60, "height": 40,
			  "overlay": { "placement": "below", "open": "state.menu", "dismiss": "outside" } }
		] }
	] }
})json";

/// The screen in a headless window, its part open as a portal in a second one.
struct Portal {
	ManualClock clock;                                                                ///< The windows' time.
	std::unique_ptr<affresco::Window> window = createHeadlessWindow(400, 300, clock); ///< The screen's.
	std::unique_ptr<affresco::Window> other = createHeadlessWindow(300, 200, clock);  ///< The portal's.
	affresco::Screen screen = affresco::Screen::fromString(screenText);               ///< The screen.
	std::vector<std::string> errors;                                                  ///< What onError reported.
	std::optional<affresco::format::PortalId> id;                                     ///< The portal.

	Portal() {
		static_cast<void>(screen.onError([this](const std::string& message) { errors.push_back(message); }));
		screen.build(*window);
		id = screen.openPortal({"#part", nullptr, {200.0f, 120.0f}}, *other);
		INFO(screen.portalError());
		REQUIRE(id);
		settle();
	}
	Portal(const Portal&) = delete;
	Portal& operator=(const Portal&) = delete;
	Portal(Portal&&) = delete;
	Portal& operator=(Portal&&) = delete;
	/// Closes the portal before the windows go.
	~Portal() {
		if(id) screen.closePortal(*id);
	}

	/// Lets what was deferred happen, timers included, and draws both windows.
	void settle() {
		for(int i = 0; i < 3; ++i) {
			clock.advance(20.0);
			window->runDeferredTasks();
			window->render();
			other->runDeferredTasks();
			other->render();
		}
	}

	/// A panel of the portal, by id.
	/// @param panelId The id.
	/// @return It.
	[[nodiscard]] affresco::Panel& inPortal(std::string_view panelId) const {
		affresco::Panel* panel = other->root().findById(panelId);
		REQUIRE(panel != nullptr);
		return *panel;
	}

	/// The middle of a panel, in its window.
	/// @param panel The panel.
	/// @return The point.
	[[nodiscard]] static affresco::Vec2 middleOf(const affresco::Panel& panel) {
		const affresco::Rect frame = panel.screenBounds();
		return {(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	}

	/// Clicks a point of a window, the person's own press.
	/// @param target The window.
	/// @param at The point.
	void click(affresco::Window& target, affresco::Vec2 at) {
		target.routeMouseButton({MouseButton::Left, Action::Press, Mods{}, at});
		target.routeMouseButton({MouseButton::Left, Action::Release, Mods{}, at});
		settle();
	}

	/// Presses and releases a key in a window.
	/// @param target The window.
	/// @param key The key.
	void press(affresco::Window& target, Key key) {
		target.routeKey({key, 0, Action::Press, Mods{}});
		target.routeKey({key, 0, Action::Release, Mods{}});
		settle();
	}

	/// What the main window's summary label shows: the clicks, the key's source, whether hovered, whether the menu
	/// is open.
	/// @return Its text.
	[[nodiscard]] std::string shown() { return dynamic_cast<affresco::Label&>(*screen.find("shown")).text(); }

	/// Whether the last error reported says something.
	/// @param text What it should contain.
	/// @return true if there is one and it does.
	[[nodiscard]] bool lastSays(std::string_view text) const { return !errors.empty() && errors.back().contains(text); }
};

} // namespace

TEST_CASE("portal events: a click in the portal runs the part's handler") {
	Portal portal;
	portal.click(*portal.other, Portal::middleOf(portal.inPortal("button")));
	CHECK(portal.shown() == "1  false true");
	portal.click(*portal.other, Portal::middleOf(portal.inPortal("button")));
	CHECK(portal.shown() == "2  false true");
	CHECK(portal.errors.empty());
}

TEST_CASE("portal events: a key reaches the portal's focus, its ancestors' keys, then the document's") {
	Portal portal;
	portal.other->setFocus(&portal.inPortal("box"));
	portal.press(*portal.other, Key::F4);
	CHECK(portal.shown() == "0 focus false true");
	portal.press(*portal.other, Key::F3);
	CHECK(portal.shown() == "0 ancestor false true");
	portal.press(*portal.other, Key::F2);
	CHECK(portal.shown() == "0 document false true");
	CHECK(portal.window->focusedPanel() == nullptr); // the main window's focus didn't move
	CHECK(portal.errors.empty());
}

TEST_CASE("portal events: a step only the person's press runs runs from a press in the portal, not from a timer") {
	Portal portal;
	portal.click(*portal.other, Portal::middleOf(portal.inPortal("paste")));
	CHECK(portal.errors.empty());
	portal.click(*portal.other, Portal::middleOf(portal.inPortal("pasteLater")));
	CHECK(portal.lastSays("only on the person's own input"));
}

TEST_CASE("portal events: hover and the dismissal of overlays stay in their window") {
	Portal portal;
	portal.other->routeMouseMove(Portal::middleOf(portal.inPortal("hover")));
	portal.settle();
	CHECK(portal.shown() == "0  true true");
	CHECK(portal.window->hoveredPanel() == nullptr); // the main window's hover didn't move

	// The main window's menu stays open on a click or Escape in the portal, and closes on a click outside it there
	portal.click(*portal.other, {290.0f, 190.0f});
	CHECK(portal.shown() == "0  true true");
	portal.other->setFocus(&portal.inPortal("box"));
	portal.press(*portal.other, Key::Escape);
	CHECK(portal.shown() == "0  true true");
	portal.click(*portal.window, {390.0f, 290.0f});
	CHECK(portal.shown() == "0  true false");
	CHECK(portal.errors.empty());
}

// Engine::portalWindows holds the app's own portal windows only: a press in any other window (another app's, or a
// portal's once it is closed) never counts as the person's for the app, even when the host's code runs its handlers
TEST_CASE("portal events: a press counts as the person's only in the app's own windows, never another's") {
	Portal portal;
	const auto pasteFromHost = [&portal](const affresco::MouseButtonEvent& event) {
		if(event.action == Action::Press) portal.screen.runAction("paste", portal.screen.get("paste"));
	};

	// Another window's press: the app's handler runs, but not as the person's
	const std::unique_ptr<affresco::Window> stranger = createHeadlessWindow(100, 100, portal.clock);
	const affresco::Connection strangerHeard = stranger->onMouseButton.connect(pasteFromHost);
	portal.click(*stranger, {50.0f, 50.0f});
	CHECK(portal.lastSays("only on the person's own input"));
	stranger->onMouseButton.disconnect(strangerHeard);

	// The portal's window counts while its portal is open, and no longer once it is closed
	portal.errors.clear();
	const affresco::Connection portalHeard = portal.other->onMouseButton.connect(pasteFromHost);
	portal.click(*portal.other, {290.0f, 190.0f});
	CHECK(portal.errors.empty());
	REQUIRE(portal.id);
	if(portal.id) portal.screen.closePortal(*portal.id);
	portal.id.reset();
	portal.click(*portal.other, {290.0f, 190.0f});
	CHECK(portal.lastSays("only on the person's own input"));
	portal.other->onMouseButton.disconnect(portalHeard);
}
