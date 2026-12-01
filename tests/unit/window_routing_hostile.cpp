/// @file
/// @brief Hostile handlers during the window's input routing: a panel that, while it hears a hover, a focus change, a
/// press, a key or a scroll, destroys itself or its parent (and so panels the window still holds pointers to for the
/// rest of that delivery). Nothing may be called on a destroyed panel (run under AddressSanitizer).

#include "Headless.hpp"

#include <affresco/render/Panel.hpp>
#include <affresco/render/Window.hpp>

#include <doctest/doctest.h>

#include <functional>
#include <memory>

using affresco::Action;
using affresco::KeyEvent;
using affresco::MouseButton;
using affresco::MouseButtonEvent;
using affresco::Panel;
using affresco::px;
using affresco::ScrollEvent;
using affresco::Vec2;
using affresco::detail::createHeadlessWindow;
using affresco::detail::ManualClock;

namespace {

/// @brief A panel that runs a callback when it hears an event of one kind, and touches nothing of its own after it,
/// since the callback may destroy it. Every event it hears is counted in a counter that outlives it.
class Doomed : public Panel {
public:
	/// @brief The kind of event that runs the callback.
	enum class On { HoverIn, HoverOut, FocusOut, Press, Key, Scroll };

	/// @brief A panel that calls @p run on @p on.
	/// @param on The kind of event.
	/// @param heard The counter of events it hears; outlives it.
	/// @param run The callback.
	Doomed(On on, int& heard, std::function<void()> run) : on_(on), heard_(heard), run_(std::move(run)) {}

protected:
	/// @brief Runs the callback on HoverIn or HoverOut.
	/// @param hovered Whether the pointer entered.
	void hoverEvent(bool hovered) override { hear(hovered ? On::HoverIn : On::HoverOut); }
	/// @brief Runs the callback on FocusOut.
	/// @param focused Whether it gained the focus.
	void focusEvent(bool focused) override {
		if(!focused) hear(On::FocusOut);
		else ++heard_;
	}
	/// @brief Runs the callback on Press.
	/// @param event The button.
	void mouseButtonEvent(const MouseButtonEvent& event) override {
		if(event.action == Action::Press) hear(On::Press);
		else ++heard_;
	}
	/// @brief Runs the callback on Key.
	void keyEvent(const KeyEvent& /*event*/) override { hear(On::Key); }
	/// @brief Runs the callback on Scroll.
	void scrollEvent(const ScrollEvent& /*event*/) override { hear(On::Scroll); }

private:
	/// @brief Counts an event, then runs the callback if it is of the kind: the last thing this panel does.
	/// @param kind The event's kind.
	void hear(On kind) {
		++heard_;
		if(kind == on_ && run_) std::exchange(run_, {})(); // moved out first: it may destroy this panel
	}

	On on_;                     ///< See Doomed().
	int& heard_;                ///< See Doomed().
	std::function<void()> run_; ///< See Doomed(); runs once.
};

/// @brief A window holding, at its top-left, a holder with an outer panel of 400 by 400 holding an inner one of 200 by
/// 200; either may be Doomed.
struct Nested {
	ManualClock clock;                        ///< The window's clock.
	std::unique_ptr<affresco::Window> window; ///< 600 by 600.
	Panel* holder = nullptr;                  ///< Holds the outer panel.
	Panel* outer = nullptr;                   ///< The outer panel.
	Panel* inner = nullptr;                   ///< The inner panel.
	int heard = 0;                            ///< Events the Doomed panels heard.

	/// @brief Builds it.
	/// @param doomOuter Whether the outer panel is the Doomed one, else the inner one.
	/// @param on What runs the callback.
	/// @param run The callback: given this.
	Nested(bool doomOuter, Doomed::On on, const std::function<void(Nested&)>& run)
	    : window(createHeadlessWindow(600, 600, clock)) {
		holder = &window->root().add<Panel>();
		holder->setSize(px(600), px(600));
		const auto callback = [this, run] { run(*this); };
		outer = doomOuter ? &holder->add<Doomed>(on, heard, callback) : &holder->add<Panel>();
		outer->setSize(px(400), px(400));
		inner = doomOuter ? &outer->add<Panel>() : &outer->add<Doomed>(on, heard, callback);
		inner->setSize(px(200), px(200));
		window->render();
	}

	/// @brief Destroys the outer panel, and the inner one with it.
	void removeOuter() const { holder->removeChildren(0); }
	/// @brief Destroys the inner panel.
	void removeInner() const { outer->removeChildren(0); }
	/// @brief Presses or releases the left button.
	/// @param at Where.
	/// @param action Press or Release.
	void button(Vec2 at, Action action) const { window->routeMouseButton({MouseButton::Left, action, {}, at}); }
};

} // namespace

TEST_CASE("window routing: a panel that destroys itself as the pointer enters it leaves no dangling hover") {
	// The outer panel hears the enter first and destroys itself and the inner panel, which was to hear it next
	const Nested nested(true, Doomed::On::HoverIn, [](Nested& n) { n.removeOuter(); });
	nested.window->routeMouseMove({50.0f, 50.0f});
	CHECK(nested.heard == 1);
	CHECK(nested.window->panelAt({50.0f, 50.0f}) == nested.holder);
	nested.window->routeMouseMove({60.0f, 60.0f});
	nested.window->render();
}

TEST_CASE("window routing: a panel that destroys its parent as the pointer leaves it leaves no dangling hover") {
	// The inner panel hears the leave first and destroys the outer one, which was to hear it next
	const Nested nested(false, Doomed::On::HoverOut, [](Nested& n) { n.removeOuter(); });
	nested.window->routeMouseMove({50.0f, 50.0f});
	nested.window->routeMouseMove({500.0f, 500.0f});
	CHECK(nested.heard == 2);
	nested.window->routeMouseMove({50.0f, 50.0f});
	nested.window->render();
}

TEST_CASE("window routing: a press on a panel that destroys itself as the pointer enters it goes to no panel") {
	const Nested nested(false, Doomed::On::HoverIn, [](Nested& n) { n.removeInner(); });
	nested.button({50.0f, 50.0f}, Action::Press); // the pointer arrives with the press
	CHECK(nested.heard == 1);                     // the enter; never the press
	CHECK(nested.window->focusedPanel() != nested.outer);
	nested.button({50.0f, 50.0f}, Action::Release);
	nested.window->render();
}

TEST_CASE("window routing: a press whose focus change destroys the pressed panel neither focuses nor grabs it") {
	// The outer panel has the focus; losing it to the inner panel, it destroys itself and the inner panel
	const Nested nested(true, Doomed::On::FocusOut, [](Nested& n) { n.removeOuter(); });
	nested.window->setFocus(nested.outer);
	nested.button({50.0f, 50.0f}, Action::Press);
	CHECK(nested.window->focusedPanel() == nullptr);
	nested.window->routeMouseMove({70.0f, 70.0f}); // a drag: nothing holds the mouse
	nested.button({70.0f, 70.0f}, Action::Release);
	nested.window->render();
}

TEST_CASE("window routing: a pressed panel that destroys itself and its parent leaves no dangling capture") {
	const Nested nested(false, Doomed::On::Press, [](Nested& n) { n.removeOuter(); });
	nested.button({50.0f, 50.0f}, Action::Press);
	nested.window->routeMouseMove({70.0f, 70.0f});
	nested.button({70.0f, 70.0f}, Action::Release);
	CHECK(nested.heard == 3); // the enter, the focus and the press
	nested.window->render();
}

TEST_CASE("window routing: a focused panel that destroys itself and its parent on a key leaves no dangling focus") {
	const Nested nested(false, Doomed::On::Key, [](Nested& n) { n.removeOuter(); });
	nested.window->setFocus(nested.inner);
	nested.window->routeKey({affresco::Key::A, 0, Action::Press, {}});
	CHECK(nested.window->focusedPanel() == nullptr);
	nested.window->routeKey({affresco::Key::A, 0, Action::Release, {}});
	nested.window->routeChar({U'a'});
	nested.window->render();
}

TEST_CASE("window routing: a panel that destroys itself and its parent on a scroll stops the scroll there") {
	const Nested nested(false, Doomed::On::Scroll, [](Nested& n) { n.removeOuter(); });
	nested.window->routeScroll({{0.0f, -3.0f}, {50.0f, 50.0f}});
	CHECK(nested.heard == 1);
	nested.window->routeScroll({{0.0f, -3.0f}, {50.0f, 50.0f}}); // now on the holder
	CHECK(nested.heard == 1);
	nested.window->render();
}

TEST_CASE("window routing: a panel a screen presses a key on may destroy itself and its parent") {
	const Nested nested(false, Doomed::On::Key, [](Nested& n) { n.removeOuter(); });
	nested.window->pressKey(*nested.inner, {affresco::Key::A, 0, Action::Press, {}}, U'a');
	CHECK(nested.heard == 1); // the press; not the character nor the release
	nested.window->render();
}
