/// @file
/// The desktop kit (modules/ui/themes/components: bars, overlays, controls): a toolbar's buttons, toggles and
/// separators, the "more" menu its items that don't fit move into, a status bar whose items with a "run" are buttons,
/// overlays that flip, a popover's arrow facing its anchor, a context menu, a dialog's buttons and focus trap, a stack
/// of toasts, a segmented control, breadcrumbs, a search field, and a tab strip that closes, reorders and lists what
/// doesn't fit.

#include "Checker.hpp"
#include "Headless.hpp"

#include <affresco/affresco.hpp>
#include <affresco/render/Tabs.hpp>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using affresco::json;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// Presses and releases a key.
/// @param window The window.
/// @param key The key.
/// @param mods The modifiers held (1 Shift, 0x4 Alt).
void press(affresco::Window& window, affresco::Key key, int mods = 0) {
	window.routeKey({key, 0, affresco::Action::Press, {mods}});
	window.routeKey({key, 0, affresco::Action::Release, {mods}});
}

/// Clicks the middle of a panel, as the user would.
/// @param window The window.
/// @param panel The panel.
void clickOn(affresco::Window& window, const affresco::Panel& panel) {
	const affresco::Rect& frame = panel.frame();
	const affresco::Vec2 middle{(frame.left + frame.right) / 2.0f, (frame.top + frame.bottom) / 2.0f};
	for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
		window.routeMouseButton({affresco::MouseButton::Left, action, {}, middle});
}

/// The first panel under another, depth first, with a role and an accessible name.
/// @param panel Where to look.
/// @param role The role.
/// @param label The name.
/// @return It, or nullptr.
const affresco::Panel* findAccessible(const affresco::Panel& panel, std::string_view role, std::string_view label) {
	if(panel.accessibleRole() == role && panel.accessibleLabel() == label) return &panel;
	for(const auto& child : panel.children())
		if(const affresco::Panel* found = findAccessible(*child, role, label)) return found;
	return nullptr;
}

/// How many panels under another, itself included, have a role.
/// @param panel Where to count.
/// @param role The role.
/// @return Their number.
int countRole(const affresco::Panel& panel, std::string_view role) {
	int count = panel.accessibleRole() == role ? 1 : 0;
	for(const auto& child : panel.children()) count += countRole(*child, role);
	return count;
}

/// The accessible name of the focused panel.
/// @param window The window.
/// @return It, or "" if none has the focus.
std::string focusedLabel(const affresco::Window& window) {
	return window.focusedPanel() ? window.focusedPanel()->accessibleLabel() : "";
}

/// The screen's state.
/// @param screen The screen.
/// @return It.
json state(const affresco::Screen& screen) { return json::parse(screen.stateJson()); }

/// Lays a built screen out twice, running what waits for the next turn.
/// @param window The window.
/// @param clock Its clock.
void settle(affresco::Window& window, ManualClock& clock) {
	window.render();
	clock.advance(1.0);
	window.render();
}

/// A toolbar of icon buttons, a toggle and separators, as wide as the window, over a status bar.
/// @param width The toolbar's width.
/// @return The document.
std::string barsScreen(int width) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "n": 0, "last": null, "bold": true, "tb": {} },
		"actions": {
			"add": [{ "increment": "state.n", "by": 1 }, { "set": "state.last", "to": "{{what ?? 'add'}}" }]
		},
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "children": [
			{ "id": "tb", "use": "toolbar", "with": { "open": "state.tb", "width": )json" +
	       std::to_string(width) + R"json(, "items": [
				{ "title": "Cut", "icon": "scissors", "keyLabel": "Ctrl+X", "run": "add", "with": { "what": "cut" } },
				{ "title": "Copy", "icon": "copy", "run": "add", "with": { "what": "copy" } },
				{ "separator": true },
				{ "title": "Bold", "icon": "bold", "checked": "{{state.bold}}", "run": "add", "with": { "what": "bold" } },
				{ "title": "Italic", "icon": "italic", "enabled": false, "run": "add" },
				{ "separator": true },
				{ "title": "Paste", "icon": "clipboard", "run": "add", "with": { "what": "paste" } }
			] } },
			{ "grow": 1 },
			{ "id": "status", "use": "statusBar", "width": "100%", "with": { "items": [
				{ "text": "Ready" },
				{ "text": "UTF-8", "side": "end", "tooltip": "Encoding", "run": "add", "with": { "what": "encoding" } }
			] } }
		] }] }
	})json";
}

/// The first panel under another, depth first, with an id.
/// @param panel Where to look.
/// @param id The id.
/// @return It, or nullptr.
const affresco::Panel* findId(const affresco::Panel& panel, std::string_view id) {
	if(panel.id() == id) return &panel;
	for(const auto& child : panel.children())
		if(const affresco::Panel* found = findId(*child, id)) return found;
	return nullptr;
}

/// A button at the top or the bottom of the window with an open, flipping overlay below it: a tip at the
/// overlay's top over a body.
/// @param atBottom Whether the button is at the bottom.
/// @return The document.
std::string flipScreen(bool atBottom) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "children": [)json" +
	       std::string(atBottom ? R"json({ "grow": 1 },)json" : "") + R"json(
			{ "id": "anchor", "width": 80, "height": 30, "children": [
				{ "id": "pop", "width": 100, "height": 60,
				  "overlay": { "placement": "below", "flip": true, "open": true }, "children": [
					{ "id": "tip", "x": 10, "width": 10, "height": 10 },
					{ "id": "body", "y": 5, "width": 100, "height": 55 }
				] }
			] }
		] }] }
	})json";
}

/// A button near the start of the top or the bottom of a 400 by 200 window with an open popover, in either
/// writing direction.
/// @param atBottom Whether the button is at the bottom.
/// @param rightToLeft Whether the screen is right to left.
/// @return The document.
std::string popoverScreen(bool atBottom, bool rightToLeft) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "pop": true },
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "dir": ")json" +
	       std::string(rightToLeft ? "rtl" : "ltr") + R"json(", "children": [)json" +
	       std::string(atBottom ? R"json({ "grow": 1 },)json" : "") + R"json(
			{ "type": "row", "width": 400, "height": 30, "children": [{ "width": 60 },
				{ "id": "anchor", "width": 80, "height": 30, "focusable": true, "label": "Share", "children": [
					{ "use": "popover", "with": { "open": "state.pop", "title": "Share", "text": "Anyone with the link." } }
				] }
			] }
		] }] }
	})json";
}

/// A focusable area that opens a context menu where the pointer is: a checked item, one with an icon, a
/// disabled one, a separator and a submenu.
/// @param icons Whether the menu shows its items' icons.
/// @return The document.
std::string contextMenuScreen(bool icons) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "ctx": { "open": false, "x": 0, "y": 0 }, "wrap": true, "n": 0 },
		"actions": { "add": [{ "increment": "state.n", "by": 1 }] },
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "children": [{ "height": 40 },
			{ "id": "doc", "x": 50, "width": 300, "height": 200, "focusable": true, "label": "Document",
			  "onContextMenu": { "set": "state.ctx", "to": { "open": true, "x": "{{event.x}}", "y": "{{event.y}}" } },
			  "children": [{ "use": "contextMenu", "with": { "open": "state.ctx.open", "x": "{{state.ctx.x}}",
				"y": "{{state.ctx.y}}", "icons": )json" +
	       std::string(icons ? "true" : "false") + R"json(, "items": [
					{ "title": "Word wrap", "checked": "{{state.wrap}}", "run": "add" },
					{ "title": "Copy", "icon": "copy", "keyLabel": "Ctrl+C", "run": "add" },
					{ "title": "Paste", "enabled": false, "run": "add" },
					{ "separator": true },
					{ "title": "Zoom", "submenu": [{ "title": "In", "run": "add" }, { "title": "Out", "run": "add" }] }
				] } }] }
		] }] }
	})json";
}

} // namespace

TEST_CASE("format: a flipping overlay goes above its anchor when only that side has room, mirrored") {
	for(const bool atBottom : {false, true}) {
		CAPTURE(atBottom);
		ManualClock clock;
		const auto window = createHeadlessWindow(300, 200, clock);
		affresco::Screen screen = affresco::Screen::fromString(flipScreen(atBottom));
		screen.build(*window);
		settle(*window, clock);
		const affresco::Panel* anchor = findId(window->root(), "anchor");
		const affresco::Panel* pop = findId(window->root(), "pop");
		const affresco::Panel* tip = findId(window->root(), "tip");
		const affresco::Panel* body = findId(window->root(), "body");
		REQUIRE(anchor);
		REQUIRE(pop);
		REQUIRE(tip);
		REQUIRE(body);
		CHECK(pop->isFlipped() == atBottom);
		if(atBottom) {
			CHECK(pop->frame().bottom == doctest::Approx(anchor->frame().top));
			CHECK(tip->frame().bottom == doctest::Approx(pop->frame().bottom)); // still facing the anchor
			CHECK(body->frame().top == doctest::Approx(pop->frame().top));
		} else {
			CHECK(pop->frame().top == doctest::Approx(anchor->frame().bottom));
			CHECK(tip->frame().top == doctest::Approx(pop->frame().top));
			CHECK(body->frame().bottom == doctest::Approx(pop->frame().bottom));
		}
		CHECK(tip->frame().left == doctest::Approx(pop->frame().left + 10.0f)); // the other axis stays
	}
}

TEST_CASE("format: a toolbar wide enough shows every item, with toggles selected and separators out of reach") {
	ManualClock clock;
	const auto window = createHeadlessWindow(560, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(barsScreen(560));
	screen.build(*window);
	settle(*window, clock);
	affresco::Panel& root = window->root();

	CHECK(findAccessible(root, "toolbar", "Toolbar") != nullptr);
	CHECK(findAccessible(root, "button", "Paste") != nullptr);
	CHECK(findAccessible(root, "button", "More") == nullptr);
	CHECK(countRole(root, "separator") == 2);

	const affresco::Panel* bold = findAccessible(root, "button", "Bold");
	REQUIRE(bold);
	CHECK(bold->accessibleState().selected == true);
	CHECK(bold->tooltip() == "Bold");
	const affresco::Panel* cut = findAccessible(root, "button", "Cut");
	REQUIRE(cut);
	CHECK(cut->accessibleState().selected == false);
	CHECK(cut->tooltip() == "Cut (Ctrl+X)");
	const affresco::Panel* italic = findAccessible(root, "button", "Italic");
	REQUIRE(italic);
	CHECK(italic->accessibleState().disabled);

	clickOn(*window, *cut);
	CHECK(state(screen)["n"] == 1);
	CHECK(state(screen)["last"] == "cut");
	clickOn(*window, *italic); // disabled: nothing runs
	CHECK(state(screen)["n"] == 1);
}

TEST_CASE("format: a toolbar's arrows move between its buttons, past separators") {
	ManualClock clock;
	const auto window = createHeadlessWindow(560, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(barsScreen(560));
	screen.build(*window);
	settle(*window, clock);

	press(*window, affresco::Key::Tab);
	CHECK(focusedLabel(*window) == "Cut");
	press(*window, affresco::Key::Right);
	CHECK(focusedLabel(*window) == "Copy");
	press(*window, affresco::Key::Right);
	CHECK(focusedLabel(*window) == "Bold");
	press(*window, affresco::Key::Enter);
	CHECK(state(screen)["last"] == "bold");
}

TEST_CASE("format: a narrow toolbar moves what doesn't fit into its \"more\" menu, without a trailing separator") {
	ManualClock clock;
	const auto window = createHeadlessWindow(560, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(barsScreen(130));
	screen.build(*window);
	settle(*window, clock);
	affresco::Panel& root = window->root();

	// 30 + 30 + 11 fit in 130 - 10 - 32; the separator would then end the row, so it moves too
	CHECK(findAccessible(root, "button", "Copy") != nullptr);
	CHECK(findAccessible(root, "button", "Bold") == nullptr);
	CHECK(findAccessible(root, "button", "Paste") == nullptr);
	CHECK(countRole(root, "separator") == 0);
	const affresco::Panel* more = findAccessible(root, "button", "More");
	REQUIRE(more);

	clickOn(*window, *more);
	settle(*window, clock);
	CHECK(state(screen)["tb"]["more"] == true);
	REQUIRE(window->focusedPanel()); // the modal menu gave the focus to its first item, Bold
	press(*window, affresco::Key::Enter);
	settle(*window, clock);
	CHECK(state(screen)["last"] == "bold");
	CHECK(state(screen)["tb"]["more"] == false);
}

TEST_CASE("format: a status bar's items with a run are buttons, the others text") {
	ManualClock clock;
	const auto window = createHeadlessWindow(560, 300, clock);
	affresco::Screen screen = affresco::Screen::fromString(barsScreen(560));
	screen.build(*window);
	settle(*window, clock);
	affresco::Panel& root = window->root();

	CHECK(findAccessible(root, "status", "Status") != nullptr);
	const affresco::Panel* ready = findAccessible(root, "text", "Ready");
	REQUIRE(ready);
	const affresco::Panel* encoding = findAccessible(root, "button", "Encoding");
	REQUIRE(encoding);
	for(int tab = 0; tab < 6 && focusedLabel(*window) != "Encoding"; ++tab) {
		press(*window, affresco::Key::Tab);
		CHECK(focusedLabel(*window) != "Ready");
	}
	CHECK(focusedLabel(*window) == "Encoding");
	CHECK(encoding->frame().right > 500); // at the end
	clickOn(*window, *encoding);
	CHECK(state(screen)["last"] == "encoding");
}

TEST_CASE("format: a popover's arrow faces its anchor, above or below it and at its start in either direction") {
	for(const bool atBottom : {false, true})
		for(const bool rightToLeft : {false, true}) {
			CAPTURE(atBottom);
			CAPTURE(rightToLeft);
			ManualClock clock;
			const auto window = createHeadlessWindow(400, 200, clock);
			affresco::Screen screen = affresco::Screen::fromString(popoverScreen(atBottom, rightToLeft));
			screen.build(*window);
			settle(*window, clock);
			const affresco::Panel* anchor = findId(window->root(), "anchor");
			const affresco::Panel* pop = findAccessible(window->root(), "dialog", "Share");
			REQUIRE(anchor);
			REQUIRE(pop);
			REQUIRE(pop->children().size() == 3);
			const affresco::Rect& arrow = pop->children()[0]->frame();
			const affresco::Rect& body = pop->children()[1]->frame();
			CHECK(pop->isFlipped() == atBottom);
			if(atBottom) {
				CHECK(pop->frame().bottom == doctest::Approx(anchor->frame().top));
				CHECK(arrow.bottom == doctest::Approx(pop->frame().bottom - 2.0f));
				CHECK(body.top == doctest::Approx(pop->frame().top));
			} else {
				CHECK(pop->frame().top == doctest::Approx(anchor->frame().bottom));
				CHECK(arrow.top == doctest::Approx(pop->frame().top + 2.0f));
				CHECK(body.bottom == doctest::Approx(pop->frame().bottom));
			}
			CHECK(anchor->frame().left == doctest::Approx(rightToLeft ? 260.0f : 60.0f));
			if(rightToLeft) {
				CHECK(pop->frame().right == doctest::Approx(anchor->frame().right));
				CHECK(arrow.right == doctest::Approx(pop->frame().right - 16.0f));
			} else {
				CHECK(pop->frame().left == doctest::Approx(anchor->frame().left));
				CHECK(arrow.left == doctest::Approx(pop->frame().left + 16.0f));
			}
		}
}

TEST_CASE("format: a popover closes on Escape and on a click outside it") {
	for(const bool escape : {true, false}) {
		CAPTURE(escape);
		ManualClock clock;
		const auto window = createHeadlessWindow(400, 200, clock);
		affresco::Screen screen = affresco::Screen::fromString(popoverScreen(false, false));
		screen.build(*window);
		settle(*window, clock);
		REQUIRE(findAccessible(window->root(), "dialog", "Share"));
		if(escape) press(*window, affresco::Key::Escape);
		else
			for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
				window->routeMouseButton({affresco::MouseButton::Left, action, {}, affresco::Vec2{390.0f, 190.0f}});
		settle(*window, clock);
		CHECK(state(screen)["pop"] == false);
	}
}

TEST_CASE("format: a context menu opens where the pointer is on a right click") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(contextMenuScreen(false));
	screen.build(*window);
	settle(*window, clock);
	CHECK(state(screen)["ctx"]["open"] == false);
	for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
		window->routeMouseButton({affresco::MouseButton::Right, action, {}, affresco::Vec2{120.0f, 90.0f}});
	settle(*window, clock);
	CHECK(state(screen)["ctx"]["open"] == true);
	const affresco::Panel* wrap = findAccessible(window->root(), "menuitem", "Word wrap");
	REQUIRE(wrap);
	CHECK(wrap->parent()->frame().left == doctest::Approx(120.0f));
	CHECK(wrap->parent()->frame().top == doctest::Approx(90.0f));
	CHECK(countRole(window->root(), "separator") == 1);
}

TEST_CASE("format: Shift+F10 and the Menu key open a context menu at the focused node") {
	for(const bool menuKey : {false, true}) {
		CAPTURE(menuKey);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(contextMenuScreen(false));
		screen.build(*window);
		settle(*window, clock);
		const affresco::Panel* doc = findId(window->root(), "doc");
		REQUIRE(doc);
		clickOn(*window, *doc);
		REQUIRE(focusedLabel(*window) == "Document");
		const affresco::Key key = menuKey ? affresco::Key::Menu : affresco::Key::F10;
		const affresco::Mods mods{menuKey ? 0 : 1};
		window->routeKey({key, 0, affresco::Action::Press, mods});
		window->routeKey({key, 0, affresco::Action::Release, mods});
		settle(*window, clock);
		CHECK(state(screen)["ctx"]["open"] == true);
		CHECK(state(screen)["ctx"]["x"] == doctest::Approx(doc->frame().left));
		CHECK(state(screen)["ctx"]["y"] == doctest::Approx(doc->frame().bottom));
		CHECK(findAccessible(window->root(), "menuitem", "Word wrap"));
	}
}

TEST_CASE("format: a context menu's checked item is selected, its icons opt in, and Enter runs an item") {
	for(const bool icons : {false, true}) {
		CAPTURE(icons);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(contextMenuScreen(icons));
		screen.build(*window);
		settle(*window, clock);
		for(const affresco::Action action : {affresco::Action::Press, affresco::Action::Release})
			window->routeMouseButton({affresco::MouseButton::Right, action, {}, affresco::Vec2{120.0f, 90.0f}});
		settle(*window, clock);
		const affresco::Panel* wrap = findAccessible(window->root(), "menuitem", "Word wrap");
		const affresco::Panel* copy = findAccessible(window->root(), "menuitem", "Copy");
		const affresco::Panel* paste = findAccessible(window->root(), "menuitem", "Paste");
		REQUIRE(wrap);
		REQUIRE(copy);
		REQUIRE(paste);
		CHECK(wrap->accessibleState().selected == true);
		CHECK_FALSE(copy->accessibleState().selected.has_value());
		CHECK(paste->accessibleState().disabled);
		CHECK(wrap->children().size() == 3); // the check, the title and the key label
		CHECK(copy->children().size() == (icons ? 3u : 2u));
		// the titles line up after the check, with or without icons
		const affresco::Rect& title = copy->children()[icons ? 1 : 0]->frame();
		CHECK(title.left == doctest::Approx(copy->frame().left + 34.0f));
		window->render();
		press(*window, affresco::Key::Down);
		press(*window, affresco::Key::Enter);
		settle(*window, clock);
		CHECK(state(screen)["n"] == 1);
		CHECK(state(screen)["ctx"]["open"] == false);
	}
}

/// A dialog of three buttons over a button outside it, and a toast with an action.
/// @return The document.
std::string dialogScreen() {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "dlg": true, "toast": true, "answer": null },
		"actions": { "answer": [{ "set": "state.answer", "to": "{{what}}" }] },
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "children": [
			{ "width": 80, "height": 24, "focusable": true, "label": "Outside",
			  "onClick": { "set": "state.answer", "to": "outside" } },
			{ "use": "dialog", "with": { "open": "state.dlg", "title": "Save changes?", "message": "The file has changes.",
			  "buttons": [{ "title": "Save", "run": "answer", "with": { "what": "save" } },
			              { "title": "Discard", "run": "answer", "with": { "what": "discard" } },
			              { "title": "Cancel" }] } },
			{ "use": "toast", "with": { "open": "state.toast", "message": "Saved",
			  "actions": [{ "title": "Undo", "run": "answer", "with": { "what": "undo" } }] } }
		] }] }
	})json";
}

TEST_CASE("format: a dialog's buttons are named buttons, and Tab and Shift+Tab stay in it") {
	for(const int mods : {0, 1}) {
		CAPTURE(mods);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(dialogScreen());
		screen.build(*window);
		settle(*window, clock);
		const affresco::Panel* dialog = findAccessible(window->root(), "dialog", "Save changes?");
		REQUIRE(dialog);
		CHECK(countRole(*dialog, "button") == 3);
		CHECK(findAccessible(*dialog, "button", "Discard"));
		for(int i = 0; i < 5; ++i) {
			press(*window, affresco::Key::Tab, mods);
			const std::string label = focusedLabel(*window);
			CAPTURE(label);
			CHECK((label == "Save" || label == "Discard" || label == "Cancel"));
		}
		CHECK(state(screen)["answer"].is_null());
	}
}

TEST_CASE("format: Escape cancels a dialog, and the arrows and Enter choose a button") {
	for(const bool escape : {true, false}) {
		CAPTURE(escape);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(dialogScreen());
		screen.build(*window);
		settle(*window, clock);
		if(escape) {
			press(*window, affresco::Key::Escape);
			settle(*window, clock);
			CHECK(state(screen)["answer"].is_null());
		} else {
			for(int i = 0; i < 3 && focusedLabel(*window) != "Save"; ++i) press(*window, affresco::Key::Tab);
			REQUIRE(focusedLabel(*window) == "Save");
			press(*window, affresco::Key::Right);
			CHECK(focusedLabel(*window) == "Discard");
			press(*window, affresco::Key::Enter);
			settle(*window, clock);
			CHECK(state(screen)["answer"] == "discard");
		}
		CHECK(state(screen)["dlg"] == false);
	}
}

TEST_CASE("format: a dialog button that keeps it open runs its action and leaves it shown") {
	std::string document = dialogScreen();
	const std::string discard = R"("title": "Discard", )";
	document.replace(document.find(discard), discard.size(), discard + R"("keepOpen": true, )");
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(document);
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* button = findAccessible(window->root(), "button", "Discard");
	REQUIRE(button);
	clickOn(*window, *button);
	settle(*window, clock);
	CHECK(state(screen)["answer"] == "discard");
	CHECK(state(screen)["dlg"] == true);
	REQUIRE(findAccessible(window->root(), "dialog", "Save changes?"));

	button = findAccessible(window->root(), "button", "Save"); // the others still close it
	REQUIRE(button);
	clickOn(*window, *button);
	settle(*window, clock);
	CHECK(state(screen)["answer"] == "save");
	CHECK(state(screen)["dlg"] == false);
}

TEST_CASE("format: a dialog's default button takes the focus, so Enter chooses it, whatever its place") {
	std::string document = dialogScreen();
	const std::string discard = R"("title": "Discard", )";
	document.replace(document.find(discard), discard.size(), discard + R"("default": true, )");
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(document);
	screen.build(*window);
	settle(*window, clock);
	CHECK(focusedLabel(*window) == "Discard");
	press(*window, affresco::Key::Enter);
	settle(*window, clock);
	CHECK(state(screen)["answer"] == "discard");
	CHECK(state(screen)["dlg"] == false);
}

namespace {

/// A dialog whose buttons have long names and a toast with an action.
/// @param width The dialog's "width", as JSON.
/// @return The document.
std::string wideDialogScreen(const std::string& width) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "dlg": true, "toast": true },
		"actions": { "answer": [{ "set": "state.dlg", "to": false }] },
		"root": { "id": "root", "children": [
			{ "use": "dialog", "with": { "open": "state.dlg", "title": "Enregistrer ?", "width": )json" +
	       width + R"json(,
			  "message": "Les modifications apportées à ce document seront perdues si elles ne sont pas enregistrées avant la fermeture.",
			  "buttons": [{ "title": "Enregistrer les modifications", "run": "answer" },
			              { "title": "Ne pas enregistrer", "run": "answer" }, { "title": "Annuler" }] } },
			{ "use": "toast", "with": { "open": "state.toast", "message": "Le document est enregistré",
			  "actions": [{ "title": "Annuler", "run": "answer" }] } }
		] }
	})json";
}

/// Whether a frame is inside another, up to a hundredth of a pixel.
/// @param inner The frame.
/// @param outer The one it should be in.
/// @return Whether it is.
bool within(const affresco::Rect& inner, const affresco::Rect& outer) {
	return inner.left >= outer.left - 0.01f && inner.top >= outer.top - 0.01f && inner.right <= outer.right + 0.01f &&
	       inner.bottom <= outer.bottom + 0.01f;
}

} // namespace

TEST_CASE("format: a dialog and a toast keep their sizes for a mouse in a window with room") {
	ManualClock clock;
	const auto window = createHeadlessWindow(1280, 800, clock);
	affresco::Screen screen = affresco::Screen::fromString(dialogScreen());
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* dialog = findAccessible(window->root(), "dialog", "Save changes?");
	REQUIRE(dialog);
	CHECK(dialog->frame() == affresco::Rect{430.0f, 320.0f, 850.0f, 480.0f});
	const affresco::Panel* save = findAccessible(*dialog, "button", "Save");
	REQUIRE(save);
	CHECK(save->frame().right - save->frame().left == 88.0f);
	CHECK(save->frame().bottom - save->frame().top == 28.0f);
	const affresco::Panel* toast = findAccessible(window->root(), "status", "");
	REQUIRE(toast);
	CHECK(toast->frame() == affresco::Rect{904.0f, 720.0f, 1264.0f, 784.0f});
}

TEST_CASE("format: with a finger a dialog's and a toast's buttons are large, over a phone's keyboard too") {
	for(const std::string width : {"420", "\"80%\""})
		for(const int windowWidth : {390, 360})
			for(const float covered : {34.0f, 336.0f}) { // the home bar, then the keyboard
				CAPTURE(width);
				CAPTURE(windowWidth);
				CAPTURE(covered);
				ManualClock clock;
				const auto window = createHeadlessWindow(windowWidth, 844, clock);
				window->setDevice(affresco::DeviceKind::Phone);
				window->setPointerDevice(affresco::InputDevice::Touch);
				window->setSafeArea({47.0f, 0.0f, covered, 0.0f});
				affresco::Screen screen = affresco::Screen::fromString(wideDialogScreen(width));
				screen.build(*window);
				settle(*window, clock);
				const affresco::Rect free{12.0f, 47.0f, static_cast<float>(windowWidth) - 12.0f, 844.0f - covered};
				const affresco::Panel* dialog = findAccessible(window->root(), "dialog", "Enregistrer ?");
				REQUIRE(dialog);
				CHECK(within(dialog->screenBounds(), free));
				float above = dialog->screenBounds().top;
				for(const std::string name : {"Enregistrer les modifications", "Ne pas enregistrer", "Annuler"}) {
					CAPTURE(name);
					const affresco::Panel* button = findAccessible(*dialog, "button", name);
					REQUIRE(button);
					CHECK(button->screenBounds().bottom - button->screenBounds().top == 44.0f);
					CHECK(within(button->screenBounds(), dialog->screenBounds()));
					CHECK(button->screenBounds().top >= above); // names this long are one under another
					above = button->screenBounds().bottom;
				}
				const affresco::Panel* toast = findAccessible(window->root(), "status", "");
				REQUIRE(toast);
				CHECK(within(toast->screenBounds(), free));
				for(const std::string name : {"Annuler", "Close"}) {
					CAPTURE(name);
					const affresco::Panel* button = findAccessible(*toast, "button", name);
					REQUIRE(button);
					CHECK(within(button->screenBounds(), toast->screenBounds()));
					CHECK(button->screenBounds().bottom - button->screenBounds().top >= 32.0f);
				}
			}
}

namespace {

/// An open quick pick of thirty items over nothing else.
/// @return The document.
std::string_view quickPickScreen() {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "quickPick": { "open": true, "query": "" } },
		"root": { "id": "root", "children": [
			{ "id": "pick", "use": "quickPick", "with": { "providers": [{
			  "items": "{{map(range(30), { title: 'Item ' + it })}}", "placeholder": "Item" }] } }
		] }
	})json";
}

} // namespace

TEST_CASE("format: a quick pick keeps its size for a mouse in a window with room") {
	ManualClock clock;
	const auto window = createHeadlessWindow(1280, 800, clock);
	affresco::Screen screen = affresco::Screen::fromString(quickPickScreen());
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* pick = findId(window->root(), "pick");
	REQUIRE(pick);
	CHECK(pick->frame() == affresco::Rect{340.0f, 48.0f, 940.0f, 358.0f});
}

TEST_CASE("format: with a finger a quick pick fits the window over the keyboard, with rows to touch") {
	/// A phone's size, its covered edges (top, right, bottom, left) and the fewest rows that show.
	struct Held {
		int width = 0;
		int height = 0;
		affresco::SafeArea covered;
		float rows = 0.0f;
	};
	for(const Held& held :
	    {Held{390, 844, {47.0f, 0.0f, 34.0f, 0.0f}, 10.0f}, Held{390, 844, {47.0f, 0.0f, 336.0f, 0.0f}, 6.0f},
	     Held{844, 390, {0.0f, 47.0f, 200.0f, 47.0f}, 1.0f}, Held{640, 360, {0.0f, 0.0f, 220.0f, 0.0f}, 1.0f}}) {
		CAPTURE(held.width);
		CAPTURE(held.covered.bottom);
		ManualClock clock;
		const auto window = createHeadlessWindow(held.width, held.height, clock);
		window->setDevice(affresco::DeviceKind::Phone);
		window->setPointerDevice(affresco::InputDevice::Touch);
		window->setSafeArea(held.covered);
		affresco::Screen screen = affresco::Screen::fromString(quickPickScreen());
		screen.build(*window);
		settle(*window, clock);
		const affresco::Panel* pick = findId(window->root(), "pick");
		REQUIRE(pick);
		CHECK(within(pick->screenBounds(), affresco::Rect{held.covered.left + 8.0f, held.covered.top,
		                                                  static_cast<float>(held.width) - held.covered.right - 8.0f,
		                                                  static_cast<float>(held.height) - held.covered.bottom}));
		CHECK(pick->screenBounds().bottom - pick->screenBounds().top >= 66.0f + 48.0f * held.rows);
	}
}

TEST_CASE("format: a toast's close button and actions are named buttons") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(dialogScreen());
	screen.build(*window);
	settle(*window, clock);
	press(*window, affresco::Key::Escape); // the dialog
	settle(*window, clock);
	const affresco::Panel* toast = findAccessible(window->root(), "status", "");
	REQUIRE(toast);
	CHECK(findAccessible(*toast, "button", "Undo"));
	const affresco::Panel* close = findAccessible(*toast, "button", "Close");
	REQUIRE(close);
	bool reached = false;
	for(int i = 0; i < 4 && !reached; ++i) {
		press(*window, affresco::Key::Tab);
		reached = focusedLabel(*window) == "Close";
	}
	CHECK(reached);
	clickOn(*window, *close);
	settle(*window, clock);
	CHECK(state(screen)["toast"] == false);
	CHECK(state(screen)["answer"].is_null());
}

/// A stack of toasts showing the last three of four, one with a progress bar and one with an action.
/// @return The document.
std::string toastsScreen() {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "answer": null, "notes": [
			{ "message": "One" },
			{ "message": "Two", "progress": 0.5 },
			{ "message": "Three", "actions": [{ "title": "Undo", "run": "answer", "with": { "what": "three" } }] },
			{ "message": "Four" }
		] },
		"actions": { "answer": [{ "set": "state.answer", "to": "{{what}}" }] },
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "children": [
			{ "use": "toasts", "with": { "name": "notes", "limit": 3 } }
		] }] }
	})json";
}

/// The messages of the toasts in a state.
/// @param state The state.
/// @return They, joined by spaces.
std::string messages(const json& state) {
	std::string joined;
	for(const json& note : state["notes"]) joined += (joined.empty() ? "" : " ") + note["message"].get<std::string>();
	return joined;
}

TEST_CASE("format: a stack of toasts shows the last ones, newest at the bottom") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(toastsScreen());
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* stack = findAccessible(window->root(), "region", "Notifications");
	REQUIRE(stack);
	CHECK(countRole(*stack, "status") == 3);
	CHECK_FALSE(findAccessible(*stack, "status", "One"));
	const affresco::Panel* two = findAccessible(*stack, "status", "Two");
	const affresco::Panel* four = findAccessible(*stack, "status", "Four");
	REQUIRE(two);
	REQUIRE(four);
	CHECK(stack->frame().bottom == doctest::Approx(384.0f));
	CHECK(stack->frame().right == doctest::Approx(584.0f));
	CHECK(stack->frame().bottom - stack->frame().top == doctest::Approx(72.0f + 64.0f + 64.0f + 2 * 8.0f));
	CHECK(two->frame().top == doctest::Approx(stack->frame().top));
	CHECK(four->frame().bottom == doctest::Approx(stack->frame().bottom));
}

TEST_CASE("format: a toast's close button removes it, and an action removes it and runs") {
	for(const bool action : {false, true}) {
		CAPTURE(action);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(toastsScreen());
		screen.build(*window);
		settle(*window, clock);
		const affresco::Panel* three = findAccessible(window->root(), "status", "Three");
		REQUIRE(three);
		const affresco::Panel* button = findAccessible(*three, "button", action ? "Undo" : "Close");
		REQUIRE(button);
		clickOn(*window, *button);
		settle(*window, clock);
		CHECK(messages(state(screen)) == "One Two Four");
		CHECK(state(screen)["answer"] == (action ? json("three") : json(nullptr)));
		CHECK(findAccessible(window->root(), "status", "One"));
	}
}

TEST_CASE("format: a stack of toasts closes when its last one goes") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(toastsScreen());
	screen.build(*window);
	settle(*window, clock);
	for(int i = 0; i < 4; ++i) {
		const affresco::Panel* close = findAccessible(window->root(), "button", "Close");
		REQUIRE(close);
		clickOn(*window, *close);
		settle(*window, clock);
	}
	CHECK(state(screen)["notes"].empty());
	CHECK(countRole(window->root(), "status") == 0);
	CHECK_FALSE(findAccessible(window->root(), "button", "Close"));
}

namespace {

/// A tab strip of three tabs, or of six that don't fit, breadcrumbs, a segmented control and a search field.
/// @param onClose The tab strip's close action, or "" for the default.
/// @param many Whether the strip has six tabs.
/// @return The document.
std::string controlsScreen(std::string_view onClose = "", bool many = false) {
	return R"json({
		"format": "affrescoui-screen", "version": 2,
		"state": { "view": "list", "find": "", "n": 0, "last": null, "files": { "active": "b", "tabs": [
			{ "id": "a", "label": "a.cpp", "closable": true }, { "id": "b", "label": "b.cpp", "closable": true },
			{ "id": "c", "label": "c.cpp", "closable": true })json" +
	       std::string(many ? R"json(, { "id": "d", "label": "d.cpp", "closable": true },
			{ "id": "e", "label": "e.cpp", "closable": true }, { "id": "f", "label": "f.cpp", "closable": true })json"
	                        : "") +
	       R"json(] } },
		"actions": {
			"pick": [{ "increment": "state.n", "by": 1 }, { "set": "state.last", "to": "{{what}}" }],
			"search": [{ "set": "state.last", "to": "{{query}}" }],
			"close": [{ "set": "state.last", "to": "{{id}}" }]
		},
		"root": { "id": "root", "children": [{ "type": "column", "fill": true, "gap": 8, "children": [
			{ "use": "tabStrip", "with": { "name": "files", "width": )json" +
	       std::string(many ? "200" : "560") + R"json(, "onClose": ")json" + std::string(onClose) + R"json(" } },
			{ "use": "breadcrumbs", "with": { "items": [
				{ "title": "Projects", "run": "pick", "with": { "what": "projects" } }, { "title": "main.cpp" }
			] } },
			{ "use": "segmentedControl", "with": { "name": "view", "label": "View", "items": [
				{ "id": "list", "title": "List" }, { "id": "grid", "title": "Grid", "run": "pick", "with": { "what": "grid" } },
				{ "id": "board", "title": "Board", "enabled": false }
			] } },
			{ "id": "find", "use": "searchField", "with": { "name": "find", "run": "search" } }
		] }] }
	})json";
}

/// The ids of the tabs in the strip at state.files, joined by spaces.
/// @param state The state.
/// @return Them.
std::string tabIds(const json& state) {
	std::string joined;
	for(const json& tab : state["files"]["tabs"]) joined += (joined.empty() ? "" : " ") + tab["id"].get<std::string>();
	return joined;
}

/// Whether a panel is there and shown, as a closed overlay stays in the tree hidden.
/// @param panel The panel, or nullptr.
/// @return Whether it shows.
bool shown(const affresco::Panel* panel) { return panel && panel->isShown(); }

/// The native tab strip under a panel.
/// @param panel Where to look.
/// @return It, or nullptr.
affresco::Tabs* findTabs(affresco::Panel& panel) {
	if(auto* tabs = dynamic_cast<affresco::Tabs*>(&panel)) return tabs;
	for(const auto& child : panel.children())
		if(affresco::Tabs* found = findTabs(*child)) return found;
	return nullptr;
}

} // namespace

TEST_CASE("format: the kit's controls tell screen readers what they are") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(controlsScreen());
	screen.build(*window);
	settle(*window, clock);
	affresco::Panel& root = window->root();

	CHECK(findAccessible(root, "group", "Tabs"));
	CHECK_FALSE(findAccessible(root, "button", "All tabs")); // three tabs fit
	CHECK(findAccessible(root, "navigation", "Breadcrumbs"));
	CHECK(findAccessible(root, "link", "Projects"));
	CHECK_FALSE(findAccessible(root, "link", "main.cpp")); // where you are
	CHECK(findAccessible(root, "group", "View"));
	CHECK(countRole(root, "radio") == 3);
	const affresco::Panel* list = findAccessible(root, "radio", "List");
	const affresco::Panel* grid = findAccessible(root, "radio", "Grid");
	REQUIRE(list);
	REQUIRE(grid);
	CHECK(list->accessibleState().selected == true);
	CHECK(grid->accessibleState().selected == false);
	CHECK(findAccessible(root, "search", "Search"));
	CHECK(findAccessible(root, "searchbox", "Search"));
	CHECK_FALSE(findAccessible(root, "button", "Clear")); // nothing to clear
}

TEST_CASE("format: a segmented control's choice sets its state and runs, and a breadcrumb runs") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(controlsScreen());
	screen.build(*window);
	settle(*window, clock);

	const affresco::Panel* grid = findAccessible(window->root(), "radio", "Grid");
	REQUIRE(grid);
	clickOn(*window, *grid);
	settle(*window, clock);
	CHECK(state(screen)["view"] == "grid");
	CHECK(state(screen)["last"] == "grid");
	grid = findAccessible(window->root(), "radio", "Grid");
	REQUIRE(grid);
	CHECK(grid->accessibleState().selected == true);

	const affresco::Panel* board = findAccessible(window->root(), "radio", "Board");
	REQUIRE(board);
	clickOn(*window, *board);
	settle(*window, clock);
	CHECK(state(screen)["view"] == "grid"); // disabled

	const affresco::Panel* projects = findAccessible(window->root(), "link", "Projects");
	REQUIRE(projects);
	clickOn(*window, *projects);
	settle(*window, clock);
	CHECK(state(screen)["last"] == "projects");
	CHECK(state(screen)["n"] == 2);
}

TEST_CASE("format: a search field runs on Enter, clears with Escape or its button, and lights up while focused") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(controlsScreen());
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* field = findAccessible(window->root(), "search", "Search");
	const affresco::Panel* box = findAccessible(window->root(), "searchbox", "Search");
	REQUIRE(field);
	REQUIRE(box);
	const affresco::Color idle = box->borderColor();

	clickOn(*window, *box);
	settle(*window, clock);
	CHECK(window->focusedPanel() == box);
	CHECK(box->borderColor() != idle);
	for(const char c : std::string_view("kit")) window->routeChar({static_cast<char32_t>(c)});
	settle(*window, clock);
	CHECK(state(screen)["find"] == "kit");
	press(*window, affresco::Key::Enter);
	settle(*window, clock);
	CHECK(state(screen)["last"] == "kit");

	press(*window, affresco::Key::Escape);
	settle(*window, clock);
	CHECK(state(screen)["find"] == "");

	for(const char c : std::string_view("ui")) window->routeChar({static_cast<char32_t>(c)});
	settle(*window, clock);
	const affresco::Panel* clear = findAccessible(window->root(), "button", "Clear");
	REQUIRE(clear);
	clickOn(*window, *clear);
	settle(*window, clock);
	CHECK(state(screen)["find"] == "");
	CHECK_FALSE(findAccessible(window->root(), "button", "Clear"));
}

TEST_CASE("format: closing a tab in a tab strip makes its neighbour active, or runs the strip's action") {
	for(const bool action : {false, true}) {
		CAPTURE(action);
		ManualClock clock;
		const auto window = createHeadlessWindow(600, 400, clock);
		affresco::Screen screen = affresco::Screen::fromString(controlsScreen(action ? "close" : ""));
		screen.build(*window);
		settle(*window, clock);
		affresco::Tabs* tabs = findTabs(window->root());
		REQUIRE(tabs);
		window->setFocus(tabs);
		press(*window, affresco::Key::Delete); // the active tab, b
		settle(*window, clock);
		if(action) {
			CHECK(tabIds(state(screen)) == "a b c");
			CHECK(state(screen)["last"] == "b");
		} else {
			CHECK(tabIds(state(screen)) == "a c");
			CHECK(state(screen)["files"]["active"] == "c");
			tabs = findTabs(window->root());
			REQUIRE(tabs);
			window->setFocus(tabs);
			press(*window, affresco::Key::Delete);
			settle(*window, clock);
			CHECK(tabIds(state(screen)) == "a");
			CHECK(state(screen)["files"]["active"] == "a"); // the last one has no next
		}
	}
}

TEST_CASE("format: a tab strip's tabs move by dragging or with Ctrl+Shift+Page Up and Down") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(controlsScreen());
	screen.build(*window);
	settle(*window, clock);
	affresco::Tabs* tabs = findTabs(window->root());
	REQUIRE(tabs);
	tabs->onMoved.emit(affresco::TabMove{"a", 0, 2}); // as a drag does
	settle(*window, clock);
	CHECK(tabIds(state(screen)) == "b c a");

	constexpr int ctrlShift = 0x0002 | 0x0001;
	tabs = findTabs(window->root());
	REQUIRE(tabs);
	window->setFocus(tabs);
	press(*window, affresco::Key::PageUp, ctrlShift); // b is first already
	settle(*window, clock);
	CHECK(tabIds(state(screen)) == "b c a");
	press(*window, affresco::Key::PageDown, ctrlShift);
	settle(*window, clock);
	CHECK(tabIds(state(screen)) == "c b a");
	press(*window, affresco::Key::PageDown, ctrlShift);
	press(*window, affresco::Key::PageDown, ctrlShift);
	settle(*window, clock);
	CHECK(tabIds(state(screen)) == "c a b");
	press(*window, affresco::Key::PageUp, ctrlShift);
	settle(*window, clock);
	CHECK(tabIds(state(screen)) == "c b a");
	CHECK(state(screen)["files"]["active"] == "b");
}

TEST_CASE("format: a tab strip too narrow lists every tab under its button, and picking one closes the list") {
	ManualClock clock;
	const auto window = createHeadlessWindow(600, 400, clock);
	affresco::Screen screen = affresco::Screen::fromString(controlsScreen("", true));
	screen.build(*window);
	settle(*window, clock);
	const affresco::Panel* more = findAccessible(window->root(), "button", "All tabs");
	REQUIRE(more);
	CHECK_FALSE(shown(findAccessible(window->root(), "menu", "All tabs")));
	clickOn(*window, *more);
	settle(*window, clock);
	const affresco::Panel* menu = findAccessible(window->root(), "menu", "All tabs");
	REQUIRE(menu);
	CHECK(countRole(*menu, "menuitem") == 6);
	const affresco::Panel* b = findAccessible(*menu, "menuitem", "b.cpp");
	const affresco::Panel* e = findAccessible(*menu, "menuitem", "e.cpp");
	REQUIRE(b);
	REQUIRE(e);
	CHECK(b->accessibleState().selected == true);
	clickOn(*window, *e);
	settle(*window, clock);
	CHECK(state(screen)["files"]["active"] == "e");
	CHECK(state(screen)["files"]["more"] == false);
	CHECK_FALSE(shown(findAccessible(window->root(), "menu", "All tabs")));
}
