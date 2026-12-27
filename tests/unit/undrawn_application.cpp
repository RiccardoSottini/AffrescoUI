/// @file
/// Unit tests for an Application that draws nothing (ApplicationOptions::drawn): its windows are headless, it says
/// which it opened, and its loop still runs what is posted. No windowing system starts.

#include <affresco/render/Application.hpp>

#include <doctest/doctest.h>

#include <vector>

TEST_CASE("an application that isn't drawn opens headless windows and runs its loop") {
	affresco::ApplicationOptions options;
	options.drawn = false;
	affresco::Application application(options);
	std::vector<affresco::Window*> opened;
	application.onWindowOpened.connect([&](affresco::Window& window) { opened.push_back(&window); });

	affresco::Window& first = application.createWindow("First", 300, 200);
	affresco::Window& second = application.createWindow("Second", 100, 100, first);
	CHECK(opened == std::vector<affresco::Window*>{&first, &second});
	CHECK(first.nativeHandle() == nullptr);
	first.setClipboardText("copied");
	CHECK(first.clipboardText() == "copied");

	int run = 0;
	application.post([&] {
		++run;
		application.quit();
	});
	CHECK(application.run() == 0);
	CHECK(run == 1);
}
