/// @file
/// A closed window's timers: they wait while it is closed, without keeping the event loop awake, and run once it
/// opens again (the host's changes window has a timer every half second, and stays open but hidden once closed); and a
/// closed window announced once, then destroyed by its owner with the windows that share its context.

#include <affresco/affresco.hpp>

#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace {

/// A panel that says when it is destroyed, with its window.
class Watched final : public affresco::Panel {
public:
	/// A panel that sets a flag when it goes.
	/// @param gone The flag.
	explicit Watched(bool& gone) : gone_(gone) {}
	~Watched() override { gone_ = true; }

	Watched(const Watched&) = delete;            ///< It holds a flag.
	Watched& operator=(const Watched&) = delete; ///< It holds a flag.
	Watched(Watched&&) = delete;                 ///< It holds a flag.
	Watched& operator=(Watched&&) = delete;      ///< It holds a flag.

private:
	bool& gone_; ///< Set when it goes.
};

} // namespace

TEST_CASE("window: a closed window's repeating timer neither spins the event loop nor stops for good") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Window& main = app.createWindow("main", 120, 80);
	affresco::Window& closed = app.createWindow("closed", 120, 80);
	int runs = 0;
	std::function<void()> every = [&] { // as a document's "every": each run sets the next
		++runs;
		closed.setTimer(20, every);
	};
	closed.setTimer(0, every);
	closed.setShouldClose(true);

	// Half a second of sleep, counted in the event loop's turns: spinning on the due timer turned it thousands of
	// times. (Before, the CPU time was checked against 0.25 s, which a loaded or instrumented machine could spend
	// anyway)
	main.setTimer(500, [&app] { app.quit(); });
	const std::uint64_t turns = app.turns();
	app.run();
	CHECK(app.turns() - turns < 20); // the quit's timer, and what the system sends two new windows
	CHECK(runs <= 1);                // at most once, as the window was hidden

	const int before = runs;
	closed.setShouldClose(false);
	main.setTimer(100, [&app] { app.quit(); });
	app.run();
	CHECK(runs > before);
}

TEST_CASE("window: a closed window is announced once, and its owner destroys it with those sharing its context") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Window& main = app.createWindow("main", 120, 80);
	affresco::Window& document = app.createWindow("document", 120, 80);
	affresco::Window& shared = app.createWindow("shared", 120, 80, document); // a changes window, say
	bool documentGone = false, sharedGone = false, mainGone = false;
	document.root().addChild(std::make_unique<Watched>(documentGone));
	shared.root().addChild(std::make_unique<Watched>(sharedGone));
	main.root().addChild(std::make_unique<Watched>(mainGone));
	int announced = 0;
	app.onWindowClosed.connect([&](affresco::Window& closed) {
		++announced;
		CHECK(&closed == &document); // the shared window closes with it, unannounced
		app.destroyWindow(closed);
		CHECK_FALSE(documentGone); // inside run(), at the end of the loop's step
	});
	document.setTimer(1000, [] {}); // a timer of a window that goes never runs, nor keeps the loop awake
	document.setShouldClose(true);
	main.setTimer(200, [&app] { app.quit(); });
	app.run();
	CHECK(announced == 1);
	CHECK(documentGone);
	CHECK(sharedGone);
	CHECK_FALSE(mainGone);

	app.destroyWindow(main); // outside run(), at once
	CHECK(mainGone);
	app.destroyWindow(main); // a window it no longer has is ignored
}

TEST_CASE("window: a window closed, opened again and closed again is announced each time, and the loop ends with "
          "the last") {
	affresco::Application app({nullptr, true}); // hidden windows
	affresco::Window& window = app.createWindow("window", 120, 80);
	int announced = 0;
	app.onWindowClosed.connect([&](affresco::Window& closed) {
		if(++announced == 1) closed.focus(); // opened again: the loop goes on
	});
	window.setTimer(50, [&window] { window.setShouldClose(true); });
	window.setTimer(150, [&window] { window.setShouldClose(true); });
	app.run(); // returns once nothing reopens it
	CHECK(announced == 2);
}
